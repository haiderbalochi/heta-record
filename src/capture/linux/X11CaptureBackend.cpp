#include "capture/linux/X11CaptureBackend.h"
#include "utilities/Logger.h"

#include <QGuiApplication>
#include <QPainter>
#include <QSet>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <mutex>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <unistd.h>

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/Xrandr.h>

namespace {

std::recursive_mutex g_x11ErrMutex;
Display* g_guardedDisplay = nullptr;
std::atomic<bool> g_x11HadError{false};
int g_x11LastErrorCode = 0;
int (*g_prevGlobalHandler)(Display*, XErrorEvent*) = nullptr;

int x11SafeErrorHandler(Display* dpy, XErrorEvent* ev) {
    if (dpy == g_guardedDisplay) {
        if (ev) {
            g_x11LastErrorCode = ev->error_code;
        }
        g_x11HadError.store(true);
        return 0;
    }
    if (g_prevGlobalHandler) {
        return g_prevGlobalHandler(dpy, ev);
    }
    return 0;
}

class X11Display {
public:
    X11Display() : m_dpy(XOpenDisplay(nullptr)) {}
    ~X11Display() {
        if (m_dpy) {
            XCloseDisplay(m_dpy);
            m_dpy = nullptr;
        }
    }
    X11Display(const X11Display&) = delete;
    X11Display& operator=(const X11Display&) = delete;

    Display* get() const { return m_dpy; }
    explicit operator bool() const { return m_dpy != nullptr; }

private:
    Display* m_dpy = nullptr;
};

class X11ErrorGuard {
public:
    explicit X11ErrorGuard(Display* dpy) : m_dpy(dpy), m_lock(g_x11ErrMutex) {
        m_prevDisplay = g_guardedDisplay;
        m_prevHadError = g_x11HadError.load();
        m_prevErrorCode = g_x11LastErrorCode;

        g_guardedDisplay = m_dpy;
        g_x11HadError.store(false);
        g_x11LastErrorCode = 0;
        m_prevHandler = XSetErrorHandler(x11SafeErrorHandler);
        g_prevGlobalHandler = m_prevHandler;
    }

    ~X11ErrorGuard() {
        if (m_dpy) {
            XSync(m_dpy, False);
        }
        XSetErrorHandler(m_prevHandler);
        g_prevGlobalHandler = nullptr;
        g_guardedDisplay = m_prevDisplay;
        g_x11HadError.store(m_prevHadError);
        g_x11LastErrorCode = m_prevErrorCode;
    }

    X11ErrorGuard(const X11ErrorGuard&) = delete;
    X11ErrorGuard& operator=(const X11ErrorGuard&) = delete;

    void reset() {
        if (m_dpy) XSync(m_dpy, False);
        g_x11HadError.store(false);
        g_x11LastErrorCode = 0;
    }

    bool hasError() {
        if (m_dpy) XSync(m_dpy, False);
        return g_x11HadError.load();
    }

    int errorCode() const { return g_x11LastErrorCode; }

private:
    Display* m_dpy = nullptr;
    std::unique_lock<std::recursive_mutex> m_lock;
    int (*m_prevHandler)(Display*, XErrorEvent*) = nullptr;
    Display* m_prevDisplay = nullptr;
    bool m_prevHadError = false;
    int m_prevErrorCode = 0;
};

qint64 nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

int maskShift(unsigned long mask) {
    if (mask == 0) return 0;
    int shift = 0;
    while ((mask & 1UL) == 0UL && shift < 32) {
        mask >>= 1;
        ++shift;
    }
    return shift;
}

bool imageHasNonZeroPixels(const QImage& img) {
    if (img.isNull() || img.width() <= 0 || img.height() <= 0) return false;
    const int stepX = std::max(1, img.width() / 24);
    const int stepY = std::max(1, img.height() / 24);
    for (int y = 0; y < img.height(); y += stepY) {
        const uint32_t* row = reinterpret_cast<const uint32_t*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); x += stepX) {
            if ((row[x] & 0x00FFFFFFU) != 0U) {
                return true;
            }
        }
    }
    return false;
}

QString getWindowTitle(Display* dpy, Window win) {
    Atom netWmName = XInternAtom(dpy, "_NET_WM_NAME", False);
    Atom utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    Atom actualType = None;
    int actualFormat = 0;
    unsigned long nitems = 0;
    unsigned long bytesAfter = 0;
    unsigned char* prop = nullptr;

    if (XGetWindowProperty(dpy, win, netWmName, 0, 1024, False, utf8,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &prop) == Success && prop) {
        QString title = QString::fromUtf8(reinterpret_cast<const char*>(prop), static_cast<int>(nitems));
        XFree(prop);
        if (!title.trimmed().isEmpty()) return title;
    }

    char* wmName = nullptr;
    if (XFetchName(dpy, win, &wmName) && wmName) {
        QString title = QString::fromLocal8Bit(wmName);
        XFree(wmName);
        if (!title.trimmed().isEmpty()) return title;
    }
    return {};
}

QString getWindowClass(Display* dpy, Window win) {
    XClassHint ch{nullptr, nullptr};
    if (XGetClassHint(dpy, win, &ch)) {
        QString res = ch.res_class ? QString::fromUtf8(ch.res_class)
                                   : (ch.res_name ? QString::fromUtf8(ch.res_name) : QString());
        if (ch.res_name) XFree(ch.res_name);
        if (ch.res_class) XFree(ch.res_class);
        return res;
    }
    return {};
}

quint64 getWindowPid(Display* dpy, Window win) {
    Atom pidAtom = XInternAtom(dpy, "_NET_WM_PID", False);
    Atom actualType = None;
    int actualFormat = 0;
    unsigned long nitems = 0;
    unsigned long bytesAfter = 0;
    unsigned char* prop = nullptr;
    quint64 pid = 0;
    if (XGetWindowProperty(dpy, win, pidAtom, 0, 1, False, XA_CARDINAL,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &prop) == Success && prop) {
        if (nitems >= 1) {
            pid = *reinterpret_cast<unsigned long*>(prop);
        }
        XFree(prop);
    }
    return pid;
}

bool isSkipWindowType(Display* dpy, Window win) {
    Atom typeAtom = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
    Atom dockAtom = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", False);
    Atom desktopAtom = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DESKTOP", False);
    Atom actualType = None;
    int actualFormat = 0;
    unsigned long nitems = 0;
    unsigned long bytesAfter = 0;
    unsigned char* prop = nullptr;
    bool skip = false;
    if (XGetWindowProperty(dpy, win, typeAtom, 0, 16, False, XA_ATOM,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &prop) == Success && prop) {
        Atom* atoms = reinterpret_cast<Atom*>(prop);
        for (unsigned long i = 0; i < nitems; ++i) {
            if (atoms[i] == dockAtom || atoms[i] == desktopAtom) {
                skip = true;
                break;
            }
        }
        XFree(prop);
    }
    return skip;
}

QIcon getWindowIcon(Display* dpy, Window win) {
    Atom iconAtom = XInternAtom(dpy, "_NET_WM_ICON", False);
    Atom actualType = None;
    int actualFormat = 0;
    unsigned long nitems = 0;
    unsigned long bytesAfter = 0;
    unsigned char* prop = nullptr;

    if (XGetWindowProperty(dpy, win, iconAtom, 0, 65536, False, XA_CARDINAL,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &prop) != Success || !prop) {
        return {};
    }

    const unsigned long* data = reinterpret_cast<const unsigned long*>(prop);
    unsigned long idx = 0;
    QImage bestImg;
    int bestDiff = 9999;

    while (idx + 2 < nitems) {
        const unsigned long w = data[idx];
        const unsigned long h = data[idx + 1];
        idx += 2;
        if (w == 0 || h == 0 || w > 512 || h > 512 || idx + w * h > nitems) break;

        const int diff = std::abs(static_cast<int>(w) - 32);
        if (bestImg.isNull() || diff < bestDiff) {
            bestDiff = diff;
            bestImg = QImage(static_cast<int>(w), static_cast<int>(h), QImage::Format_ARGB32);
            for (unsigned long y = 0; y < h; ++y) {
                QRgb* dst = reinterpret_cast<QRgb*>(bestImg.scanLine(static_cast<int>(y)));
                for (unsigned long x = 0; x < w; ++x) {
                    dst[x] = static_cast<QRgb>(data[idx + y * w + x] & 0xFFFFFFFFUL);
                }
            }
        }
        idx += w * h;
    }

    XFree(prop);
    if (bestImg.isNull()) return {};
    return QIcon(QPixmap::fromImage(bestImg));
}

QImage xImageToQImage(XImage* ximg) {
    if (!ximg || ximg->width <= 0 || ximg->height <= 0 || !ximg->data) return {};
    QImage img(ximg->width, ximg->height, QImage::Format_RGB32);
    const int bpp = ximg->bits_per_pixel;

    // Pixmaps retrieved via XGetImage(pixmap) have no Visual, so Xlib leaves red/green/blue_mask == 0!
    // On little-endian TrueColor X11 servers (24/32 depth, 32 bpp), pixels are laid out as B, G, R, X/A.
    const bool standardBgrxMasks = (ximg->red_mask == 0xff0000UL && ximg->green_mask == 0x00ff00UL && ximg->blue_mask == 0x0000ffUL);
    const bool zeroPixmapMasks = (ximg->red_mask == 0UL && ximg->green_mask == 0UL && ximg->blue_mask == 0UL && (ximg->depth == 24 || ximg->depth == 32));

    if (bpp == 32 && ximg->byte_order == LSBFirst && (standardBgrxMasks || zeroPixmapMasks)) {
        for (int y = 0; y < ximg->height; ++y) {
            const uint32_t* src = reinterpret_cast<const uint32_t*>(ximg->data + y * ximg->bytes_per_line);
            uint32_t* dst = reinterpret_cast<uint32_t*>(img.scanLine(y));
            for (int x = 0; x < ximg->width; ++x) {
                dst[x] = src[x] | 0xFF000000U;
            }
        }
        return img;
    }

    if (bpp == 24 && ximg->byte_order == LSBFirst && (standardBgrxMasks || zeroPixmapMasks)) {
        for (int y = 0; y < ximg->height; ++y) {
            const uint8_t* src = reinterpret_cast<const uint8_t*>(ximg->data + y * ximg->bytes_per_line);
            uint32_t* dst = reinterpret_cast<uint32_t*>(img.scanLine(y));
            for (int x = 0; x < ximg->width; ++x) {
                const uint8_t b = src[x * 3 + 0];
                const uint8_t g = src[x * 3 + 1];
                const uint8_t r = src[x * 3 + 2];
                dst[x] = 0xFF000000U | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
            }
        }
        return img;
    }

    const unsigned long rMask = ximg->red_mask ? ximg->red_mask : 0xff0000UL;
    const unsigned long gMask = ximg->green_mask ? ximg->green_mask : 0x00ff00UL;
    const unsigned long bMask = ximg->blue_mask ? ximg->blue_mask : 0x0000ffUL;
    const int rShift = maskShift(rMask);
    const int gShift = maskShift(gMask);
    const int bShift = maskShift(bMask);

    for (int y = 0; y < ximg->height; ++y) {
        uint32_t* dst = reinterpret_cast<uint32_t*>(img.scanLine(y));
        for (int x = 0; x < ximg->width; ++x) {
            const unsigned long px = XGetPixel(ximg, x, y);
            const uint8_t r = static_cast<uint8_t>((px & rMask) >> rShift);
            const uint8_t g = static_cast<uint8_t>((px & gMask) >> gShift);
            const uint8_t b = static_cast<uint8_t>((px & bMask) >> bShift);
            dst[x] = 0xFF000000U | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
        }
    }
    return img;
}

// Resolve top-level WM frame (direct child of root) containing `clientWin` plus client offset inside it.
Window resolveTopLevelFrame(Display* dpy, Window clientWin, int& outOffX, int& outOffY) {
    outOffX = 0;
    outOffY = 0;
    Window root = DefaultRootWindow(dpy);
    Window cur = clientWin;
    for (int depth = 0; depth < 16 && cur != None && cur != root; ++depth) {
        Window rootRet = None;
        Window parentRet = None;
        Window* children = nullptr;
        unsigned int nch = 0;
        if (!XQueryTree(dpy, cur, &rootRet, &parentRet, &children, &nch)) break;
        if (children) XFree(children);
        if (parentRet == root || parentRet == None) break;
        cur = parentRet;
    }
    if (cur != None && cur != clientWin) {
        Window child = None;
        XTranslateCoordinates(dpy, clientWin, cur, 0, 0, &outOffX, &outOffY, &child);
    }
    return cur;
}

enum class WindowCaptureMethod {
    Auto = 0,
    CompositeFrame,
    DirectWindow,
    RootCropFallback
};

QString methodDisplayName(WindowCaptureMethod m) {
    switch (m) {
    case WindowCaptureMethod::CompositeFrame:   return QStringLiteral("X11 XComposite Frame (Isolated)");
    case WindowCaptureMethod::DirectWindow:     return QStringLiteral("X11 Direct Window");
    case WindowCaptureMethod::RootCropFallback: return QStringLiteral("X11 Root-Crop Fallback (Visible Window)");
    case WindowCaptureMethod::Auto:             return QStringLiteral("X11 Auto");
    }
    return QStringLiteral("X11");
}

QImage captureWindowImageWithFallback(Display* dpy,
                                      Window win,
                                      const XWindowAttributes& clientAttr,
                                      bool hasComposite,
                                      WindowCaptureMethod& preferredMethod,
                                      bool* outChangedMethod = nullptr) {
    if (!dpy || win == None || clientAttr.width < 2 || clientAttr.height < 2) return {};

    X11ErrorGuard guard(dpy);
    const WindowCaptureMethod initialMethod = preferredMethod;

    auto tryCompositeFrame = [&]() -> QImage {
        if (!hasComposite) return {};
        int offX = 0, offY = 0;
        guard.reset();
        Window frame = resolveTopLevelFrame(dpy, win, offX, offY);
        if (frame == None || guard.hasError()) return {};

        XWindowAttributes fattr{};
        if (!XGetWindowAttributes(dpy, frame, &fattr) || guard.hasError() || fattr.map_state != IsViewable) {
            return {};
        }

        // First try naming the WM-composited pixmap directly (works cleanly under xfwm4/Mutter/Cinnamon without blanking child!)
        Pixmap pix = XCompositeNameWindowPixmap(dpy, frame);
        if (guard.hasError() || pix == None) {
            // If no compositor is redirecting frame yet, try automatic redirection on the top-level frame
            guard.reset();
            XCompositeRedirectWindow(dpy, frame, CompositeRedirectAutomatic);
            guard.reset();
            pix = XCompositeNameWindowPixmap(dpy, frame);
            if (guard.hasError() || pix == None) {
                return {};
            }
        }

        const int cx = std::max(0, offX);
        const int cy = std::max(0, offY);
        const int cw = std::min(clientAttr.width, fattr.width - cx);
        const int ch = std::min(clientAttr.height, fattr.height - cy);
        QImage out;
        if (cw >= 2 && ch >= 2) {
            guard.reset();
            XImage* ximg = XGetImage(dpy, pix, cx, cy,
                                     static_cast<unsigned int>(cw),
                                     static_cast<unsigned int>(ch),
                                     AllPlanes, ZPixmap);
            if (ximg && !guard.hasError()) {
                out = xImageToQImage(ximg);
            }
            if (ximg) XDestroyImage(ximg);
        }
        guard.reset();
        XFreePixmap(dpy, pix);
        return out;
    };

    auto tryDirectWindow = [&]() -> QImage {
        guard.reset();
        XImage* ximg = XGetImage(dpy, win, 0, 0,
                                 static_cast<unsigned int>(clientAttr.width),
                                 static_cast<unsigned int>(clientAttr.height),
                                 AllPlanes, ZPixmap);
        QImage out;
        if (ximg && !guard.hasError()) {
            out = xImageToQImage(ximg);
        }
        if (ximg) XDestroyImage(ximg);
        return out;
    };

    auto tryRootCrop = [&]() -> QImage {
        guard.reset();
        Window root = DefaultRootWindow(dpy);
        const int screen = DefaultScreen(dpy);
        const int scrW = DisplayWidth(dpy, screen);
        const int scrH = DisplayHeight(dpy, screen);
        int rx = 0, ry = 0;
        Window child = None;
        if (!XTranslateCoordinates(dpy, win, root, 0, 0, &rx, &ry, &child) || guard.hasError()) {
            return {};
        }
        const int cx = std::max(0, rx);
        const int cy = std::max(0, ry);
        const int clipLeft = cx - rx;
        const int clipTop = cy - ry;
        const int cw = std::min(clientAttr.width - clipLeft, scrW - cx);
        const int ch = std::min(clientAttr.height - clipTop, scrH - cy);
        if (cw < 2 || ch < 2) return {};

        guard.reset();
        XImage* ximg = XGetImage(dpy, root, cx, cy,
                                 static_cast<unsigned int>(cw),
                                 static_cast<unsigned int>(ch),
                                 AllPlanes, ZPixmap);
        QImage out;
        if (ximg && !guard.hasError()) {
            out = xImageToQImage(ximg);
        }
        if (ximg) XDestroyImage(ximg);
        return out;
    };

    QImage result;
    if (preferredMethod == WindowCaptureMethod::Auto || preferredMethod == WindowCaptureMethod::CompositeFrame) {
        result = tryCompositeFrame();
        if (imageHasNonZeroPixels(result)) {
            preferredMethod = WindowCaptureMethod::CompositeFrame;
            if (outChangedMethod) *outChangedMethod = (preferredMethod != initialMethod);
            return result;
        }
    }

    if (preferredMethod == WindowCaptureMethod::Auto || preferredMethod == WindowCaptureMethod::DirectWindow ||
        preferredMethod == WindowCaptureMethod::CompositeFrame) {
        QImage direct = tryDirectWindow();
        if (imageHasNonZeroPixels(direct)) {
            preferredMethod = WindowCaptureMethod::DirectWindow;
            if (outChangedMethod) *outChangedMethod = (preferredMethod != initialMethod);
            return direct;
        }
        if (result.isNull() && !direct.isNull()) {
            result = std::move(direct);
        }
    }

    QImage rootCrop = tryRootCrop();
    if (imageHasNonZeroPixels(rootCrop)) {
        preferredMethod = WindowCaptureMethod::RootCropFallback;
        if (outChangedMethod) *outChangedMethod = (preferredMethod != initialMethod);
        return rootCrop;
    }

    if (outChangedMethod) *outChangedMethod = false;
    return !result.isNull() ? result : rootCrop;
}

struct CachedCursor {
    unsigned long serial = 0;
    QImage image;
    int xhot = 0;
    int yhot = 0;
};

void drawXFixesCursor(Display* dpy, QImage& frame, const QRect& captureRegion, CachedCursor& cache, bool hasXFixes) {
    if (!hasXFixes) return;
    XFixesCursorImage* cur = XFixesGetCursorImage(dpy);
    if (!cur) return;

    if (cur->cursor_serial != cache.serial || cache.image.isNull()) {
        cache.serial = cur->cursor_serial;
        cache.xhot = cur->xhot;
        cache.yhot = cur->yhot;
        cache.image = QImage(cur->width, cur->height, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < cur->height; ++y) {
            uint32_t* dst = reinterpret_cast<uint32_t*>(cache.image.scanLine(y));
            for (int x = 0; x < cur->width; ++x) {
                dst[x] = static_cast<uint32_t>(cur->pixels[y * cur->width + x] & 0xFFFFFFFFUL);
            }
        }
    }

    const int cx = cur->x - cache.xhot - captureRegion.x();
    const int cy = cur->y - cache.yhot - captureRegion.y();
    if (cx + cache.image.width() > 0 && cy + cache.image.height() > 0 &&
        cx < frame.width() && cy < frame.height()) {
        QPainter painter(&frame);
        painter.drawImage(cx, cy, cache.image);
    }
    XFree(cur);
}

struct ShmCaptureBuffer {
    XImage* ximg = nullptr;
    XShmSegmentInfo shmInfo{};
    int width = 0;
    int height = 0;
    int depth = 0;
    bool attached = false;

    void destroy(Display* dpy) {
        if (attached && dpy) {
            X11ErrorGuard guard(dpy);
            XShmDetach(dpy, &shmInfo);
            attached = false;
        }
        if (ximg) {
            XDestroyImage(ximg);
            ximg = nullptr;
        }
        if (shmInfo.shmaddr && shmInfo.shmaddr != reinterpret_cast<char*>(-1)) {
            shmdt(shmInfo.shmaddr);
            shmInfo.shmaddr = nullptr;
        }
        if (shmInfo.shmid >= 0) {
            shmctl(shmInfo.shmid, IPC_RMID, nullptr);
            shmInfo.shmid = -1;
        }
        width = 0;
        height = 0;
        depth = 0;
    }

    bool ensure(Display* dpy, Visual* visual, int w, int h, int d) {
        if (!dpy || !visual || w < 2 || h < 2 || d <= 0) return false;
        if (attached && width == w && height == h && depth == d && ximg) {
            return true;
        }
        destroy(dpy);
        shmInfo.shmid = -1;
        shmInfo.shmaddr = nullptr;

        ximg = XShmCreateImage(dpy, visual, static_cast<unsigned int>(d), ZPixmap, nullptr, &shmInfo,
                               static_cast<unsigned int>(w), static_cast<unsigned int>(h));
        if (!ximg) return false;

        const size_t size = static_cast<size_t>(ximg->bytes_per_line) * static_cast<size_t>(ximg->height);
        shmInfo.shmid = shmget(IPC_PRIVATE, size, IPC_CREAT | 0600);
        if (shmInfo.shmid < 0) {
            XDestroyImage(ximg);
            ximg = nullptr;
            return false;
        }
        shmInfo.shmaddr = static_cast<char*>(shmat(shmInfo.shmid, nullptr, 0));
        if (shmInfo.shmaddr == reinterpret_cast<char*>(-1)) {
            shmInfo.shmaddr = nullptr;
            destroy(dpy);
            return false;
        }
        ximg->data = shmInfo.shmaddr;
        shmInfo.readOnly = False;

        {
            X11ErrorGuard guard(dpy);
            if (!XShmAttach(dpy, &shmInfo) || guard.hasError()) {
                destroy(dpy);
                return false;
            }
        }
        attached = true;
        width = w;
        height = h;
        depth = d;
        shmctl(shmInfo.shmid, IPC_RMID, nullptr);
        shmInfo.shmid = -1;
        return true;
    }
};

} // namespace

X11CaptureBackend::X11CaptureBackend(QObject* parent) : ICaptureBackend(parent) {}

X11CaptureBackend::~X11CaptureBackend() {
    stopCapture();
}

QString X11CaptureBackend::sessionSummary() const {
    return QStringLiteral("X11 Display Server (XShm + XComposite Top-Level Frame + Root-Crop Fallback + XRandR)");
}

QList<CaptureSourceInfo> X11CaptureBackend::enumerateDisplays() {
    QList<CaptureSourceInfo> result;
    X11Display dpy;
    if (!dpy) {
        HETA_LOG_ERR("X11", QStringLiteral("Failed to open X11 display for monitor enumeration."));
        return result;
    }

    const int screen = DefaultScreen(dpy.get());
    Window root = RootWindow(dpy.get(), screen);

    int rrEv = 0, rrErr = 0;
    if (XRRQueryExtension(dpy.get(), &rrEv, &rrErr)) {
        XRRScreenResources* res = XRRGetScreenResourcesCurrent(dpy.get(), root);
        if (res) {
            RROutput primaryOut = XRRGetOutputPrimary(dpy.get(), root);
            for (int i = 0; i < res->noutput; ++i) {
                XRROutputInfo* outInfo = XRRGetOutputInfo(dpy.get(), res, res->outputs[i]);
                if (!outInfo) continue;
                if (outInfo->connection == RR_Connected && outInfo->crtc != None) {
                    XRRCrtcInfo* crtc = XRRGetCrtcInfo(dpy.get(), res, outInfo->crtc);
                    if (crtc && crtc->width > 0 && crtc->height > 0) {
                        CaptureSourceInfo src;
                        src.type = CaptureSourceType::Display;
                        const QString outName = QString::fromUtf8(outInfo->name);
                        const bool isPrimary = (res->outputs[i] == primaryOut);
                        src.id = QString("x11:disp:%1").arg(outName);
                        src.name = isPrimary ? QString("Display %1 (%2 - Primary)").arg(result.size() + 1).arg(outName)
                                             : QString("Display %1 (%2)").arg(result.size() + 1).arg(outName);
                        src.geometry = QRect(crtc->x, crtc->y, static_cast<int>(crtc->width), static_cast<int>(crtc->height));
                        src.detail = QString("%1 x %2 (%3, %4)")
                                         .arg(crtc->width)
                                         .arg(crtc->height)
                                         .arg(crtc->x)
                                         .arg(crtc->y);
                        src.nativeHandle = static_cast<quint64>(res->outputs[i]);
                        result.append(src);
                    }
                    if (crtc) XRRFreeCrtcInfo(crtc);
                }
                XRRFreeOutputInfo(outInfo);
            }
            XRRFreeScreenResources(res);
        }
    }

    if (result.isEmpty()) {
        CaptureSourceInfo src;
        src.type = CaptureSourceType::Display;
        src.id = QStringLiteral("x11:disp:root");
        src.name = QStringLiteral("Primary Display (Full Screen)");
        src.geometry = QRect(0, 0, DisplayWidth(dpy.get(), screen), DisplayHeight(dpy.get(), screen));
        src.detail = QString("%1 x %2").arg(src.geometry.width()).arg(src.geometry.height());
        result.append(src);
    }

    return result;
}

QList<CaptureSourceInfo> X11CaptureBackend::enumerateWindows(bool includeThumbnails) {
    QList<CaptureSourceInfo> result;
    X11Display dpy;
    if (!dpy) {
        HETA_LOG_ERR("X11", QStringLiteral("Failed to open X11 display for window enumeration."));
        return result;
    }

    const int screen = DefaultScreen(dpy.get());
    Window root = RootWindow(dpy.get(), screen);
    Atom clientListAtom = XInternAtom(dpy.get(), "_NET_CLIENT_LIST", False);
    Atom actualType = None;
    int actualFormat = 0;
    unsigned long nitems = 0;
    unsigned long bytesAfter = 0;
    unsigned char* prop = nullptr;

    if (XGetWindowProperty(dpy.get(), root, clientListAtom, 0, 4096, False, XA_WINDOW,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &prop) == Success && prop) {
        const Window* wins = reinterpret_cast<const Window*>(prop);
        const quint64 selfPid = static_cast<quint64>(getpid());

        int compEv = 0, compErr = 0;
        const bool hasComposite = XCompositeQueryExtension(dpy.get(), &compEv, &compErr);

        for (unsigned long i = 0; i < nitems; ++i) {
            Window w = wins[i];
            XWindowAttributes attr{};
            QString title;
            QString appClass;
            quint64 pid = 0;
            QIcon icon;

            {
                X11ErrorGuard guard(dpy.get());
                if (!XGetWindowAttributes(dpy.get(), w, &attr) || guard.hasError()) continue;
                if (attr.width < 32 || attr.height < 32) continue;
                if (isSkipWindowType(dpy.get(), w) || guard.hasError()) continue;

                pid = getWindowPid(dpy.get(), w);
                if (pid != 0 && pid == selfPid) continue;

                title = getWindowTitle(dpy.get(), w);
                appClass = getWindowClass(dpy.get(), w);
                if (guard.hasError()) continue;
                if (title.isEmpty() && appClass.isEmpty()) continue;
                if (title.isEmpty()) title = appClass;

                icon = getWindowIcon(dpy.get(), w);
            }

            CaptureSourceInfo info;
            info.type = CaptureSourceType::Window;
            info.id = QString("x11:win:0x%1").arg(static_cast<quint64>(w), 0, 16);
            info.name = title;
            info.detail = appClass.isEmpty()
                              ? QString("%1 x %2").arg(attr.width).arg(attr.height)
                              : QString("%1 • %2 x %3").arg(appClass).arg(attr.width).arg(attr.height);
            info.nativeHandle = static_cast<quint64>(w);
            info.processId = pid;
            info.geometry = QRect(attr.x, attr.y, attr.width, attr.height);
            info.icon = icon;

            if (includeThumbnails && attr.map_state == IsViewable) {
                WindowCaptureMethod method = WindowCaptureMethod::Auto;
                QImage img = captureWindowImageWithFallback(dpy.get(), w, attr, hasComposite, method);
                if (!img.isNull()) {
                    info.thumbnail = QPixmap::fromImage(
                        img.scaled(240, 140, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                }
            }

            result.append(info);
        }
        XFree(prop);
    }

    return result;
}

QPixmap X11CaptureBackend::capturePreviewSnapshot(const CaptureSourceInfo& source) {
    if (!source.isValid()) return {};
    X11Display dpy;
    if (!dpy) return {};

    QPixmap out;
    if (source.type == CaptureSourceType::Display) {
        Window root = DefaultRootWindow(dpy.get());
        const int scr = DefaultScreen(dpy.get());
        const QRect bounds(0, 0, DisplayWidth(dpy.get(), scr), DisplayHeight(dpy.get(), scr));
        const QRect g = source.geometry.intersected(bounds);
        if (g.width() >= 2 && g.height() >= 2) {
            X11ErrorGuard guard(dpy.get());
            XImage* ximg = XGetImage(dpy.get(), root, g.x(), g.y(),
                                     static_cast<unsigned int>(g.width()),
                                     static_cast<unsigned int>(g.height()),
                                     AllPlanes, ZPixmap);
            if (ximg && !guard.hasError()) {
                QImage img = xImageToQImage(ximg);
                if (!img.isNull()) {
                    out = QPixmap::fromImage(img.scaled(480, 270, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                }
            }
            if (ximg) XDestroyImage(ximg);
        }
    } else if (source.type == CaptureSourceType::Window) {
        Window w = static_cast<Window>(source.nativeHandle);
        if (w == None) return {};

        XWindowAttributes attr{};
        bool viewable = false;
        {
            X11ErrorGuard guard(dpy.get());
            if (XGetWindowAttributes(dpy.get(), w, &attr) && !guard.hasError() &&
                attr.map_state == IsViewable && attr.width >= 2 && attr.height >= 2) {
                viewable = true;
            }
        }
        if (viewable) {
            int compEv = 0, compErr = 0;
            const bool hasComposite = XCompositeQueryExtension(dpy.get(), &compEv, &compErr);
            WindowCaptureMethod method = WindowCaptureMethod::Auto;
            QImage img = captureWindowImageWithFallback(dpy.get(), w, attr, hasComposite, method);
            if (!img.isNull()) {
                out = QPixmap::fromImage(img.scaled(480, 270, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }
        }
    }
    return out;
}

bool X11CaptureBackend::startCapture(const CaptureSourceInfo& source, int targetFps, QString* errorOut) {
    if (m_capturing.load()) {
        if (errorOut) *errorOut = QStringLiteral("Capture already in progress.");
        return false;
    }
    if (!source.isValid()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid capture source.");
        return false;
    }

    if (source.type == CaptureSourceType::Window) {
        X11Display dpy;
        if (!dpy) {
            if (errorOut) *errorOut = tr("Unable to connect to the X11 display server.");
            return false;
        }
        XWindowAttributes attr{};
        X11ErrorGuard guard(dpy.get());
        const Status st = XGetWindowAttributes(dpy.get(), static_cast<Window>(source.nativeHandle), &attr);
        if (st == 0 || guard.hasError()) {
            if (errorOut) *errorOut = tr("The selected window is no longer open or accessible. Please choose another source.");
            return false;
        }
    }

    if (m_thread.joinable()) {
        m_thread.join();
    }

    m_activeSource = source;
    m_stopRequested = false;
    m_capturing = true;
    m_thread = std::thread(&X11CaptureBackend::captureLoop, this, source, std::max(1, targetFps));
    return true;
}

void X11CaptureBackend::stopCapture() {
    m_stopRequested = true;
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_capturing = false;
}

void X11CaptureBackend::captureLoop(CaptureSourceInfo source, int targetFps) {
    X11Display dpy;
    if (!dpy) {
        emit captureError(tr("Failed to open X11 display connection for recording."));
        m_capturing = false;
        return;
    }

    const int screen = DefaultScreen(dpy.get());
    Window root = RootWindow(dpy.get(), screen);
    const bool hasShm = XShmQueryExtension(dpy.get());
    int compEv = 0, compErr = 0;
    const bool hasComposite = XCompositeQueryExtension(dpy.get(), &compEv, &compErr);
    int fixEv = 0, fixErr = 0;
    const bool hasXFixes = XFixesQueryExtension(dpy.get(), &fixEv, &fixErr);

    ShmCaptureBuffer shmBuf;
    CachedCursor cursorCache;
    Pixmap namedFramePixmap = None;
    Window lastFrameWin = None;
    int lastFrameW = 0;
    int lastFrameH = 0;
    int lastOffX = 0;
    int lastOffY = 0;
    bool wasMinimized = false;
    bool displayUseShm = hasShm;
    bool checkedFirstDisplayFrame = false;
    QImage lastValidImage;

    WindowCaptureMethod winMethod = WindowCaptureMethod::Auto;
    QString currentMethodLabel;

    if (source.type == CaptureSourceType::Display) {
        currentMethodLabel = displayUseShm ? QStringLiteral("X11 Display XShm") : QStringLiteral("X11 Display XGetImage");
        emit captureMethodChanged(currentMethodLabel);
    }

    const auto framePeriod = std::chrono::microseconds(1000000 / std::max(1, targetFps));
    auto nextTick = std::chrono::steady_clock::now();
    auto fpsWindowStart = nextTick;
    int framesInWindow = 0;
    int consecutiveBlackFrames = 0;

    while (!m_stopRequested.load()) {
        const qint64 frameTimestampNs = nowNs();

        QImage capturedImg;
        bool minimized = false;
        bool closed = false;

        if (source.type == CaptureSourceType::Display) {
            const QRect scrBounds(0, 0, DisplayWidth(dpy.get(), screen), DisplayHeight(dpy.get(), screen));
            const QRect g = source.geometry.intersected(scrBounds);
            const int w = std::max(2, g.width());
            const int h = std::max(2, g.height());
            const int depth = DefaultDepth(dpy.get(), screen);
            Visual* vis = DefaultVisual(dpy.get(), screen);

            bool ok = false;
            if (displayUseShm && shmBuf.ensure(dpy.get(), vis, w, h, depth)) {
                X11ErrorGuard guard(dpy.get());
                if (XShmGetImage(dpy.get(), root, shmBuf.ximg, g.x(), g.y(), AllPlanes) && !guard.hasError()) {
                    capturedImg = xImageToQImage(shmBuf.ximg);
                    ok = !capturedImg.isNull();
                } else {
                    displayUseShm = false;
                    currentMethodLabel = QStringLiteral("X11 Display XGetImage Fallback");
                    emit captureMethodChanged(currentMethodLabel);
                    HETA_LOG_WARN("X11", QStringLiteral("XShmGetImage failed for display capture; switching to XGetImage fallback."));
                }
            }
            if (!ok) {
                X11ErrorGuard guard(dpy.get());
                XImage* ximg = XGetImage(dpy.get(), root, g.x(), g.y(),
                                         static_cast<unsigned int>(w), static_cast<unsigned int>(h),
                                         AllPlanes, ZPixmap);
                if (ximg && !guard.hasError()) {
                    capturedImg = xImageToQImage(ximg);
                }
                if (ximg) XDestroyImage(ximg);
            }

            if (!checkedFirstDisplayFrame && !capturedImg.isNull()) {
                checkedFirstDisplayFrame = true;
                if (!imageHasNonZeroPixels(capturedImg) && displayUseShm) {
                    X11ErrorGuard guard(dpy.get());
                    XImage* ximg = XGetImage(dpy.get(), root, g.x(), g.y(),
                                             static_cast<unsigned int>(w), static_cast<unsigned int>(h),
                                             AllPlanes, ZPixmap);
                    if (ximg && !guard.hasError()) {
                        QImage fallbackImg = xImageToQImage(ximg);
                        if (imageHasNonZeroPixels(fallbackImg)) {
                            capturedImg = std::move(fallbackImg);
                            displayUseShm = false;
                            currentMethodLabel = QStringLiteral("X11 Display XGetImage Fallback (XShm returned black)");
                            emit captureMethodChanged(currentMethodLabel);
                            HETA_LOG_WARN("X11", QStringLiteral("XShm returned black pixels on display capture; switched to XGetImage."));
                        }
                    }
                    if (ximg) XDestroyImage(ximg);
                }
            }

            if (!capturedImg.isNull()) {
                drawXFixesCursor(dpy.get(), capturedImg, g, cursorCache, hasXFixes);
            }
        } else {
            Window win = static_cast<Window>(source.nativeHandle);
            XWindowAttributes attr{};
            bool attrOk = false;
            {
                X11ErrorGuard attrGuard(dpy.get());
                const Status st = XGetWindowAttributes(dpy.get(), win, &attr);
                attrOk = (st != 0 && !attrGuard.hasError());
            }

            if (!attrOk) {
                closed = true;
            } else if (attr.map_state != IsViewable || attr.width < 2 || attr.height < 2) {
                minimized = true;
                if (namedFramePixmap != None) {
                    X11ErrorGuard guard(dpy.get());
                    XFreePixmap(dpy.get(), namedFramePixmap);
                    namedFramePixmap = None;
                }
            } else {
                // Fast steady-state path when CompositeFrame is already latched and dimensions match
                if (winMethod == WindowCaptureMethod::CompositeFrame && hasComposite) {
                    int offX = 0, offY = 0;
                    Window frame = None;
                    XWindowAttributes fattr{};
                    bool frameOk = false;
                    {
                        X11ErrorGuard guard(dpy.get());
                        frame = resolveTopLevelFrame(dpy.get(), win, offX, offY);
                        if (frame != None && !guard.hasError() &&
                            XGetWindowAttributes(dpy.get(), frame, &fattr) && !guard.hasError() &&
                            fattr.map_state == IsViewable) {
                            frameOk = true;
                        }
                    }

                    if (frameOk) {
                        if (namedFramePixmap == None || frame != lastFrameWin ||
                            fattr.width != lastFrameW || fattr.height != lastFrameH) {
                            if (namedFramePixmap != None) {
                                X11ErrorGuard guard(dpy.get());
                                XFreePixmap(dpy.get(), namedFramePixmap);
                                namedFramePixmap = None;
                            }
                            X11ErrorGuard compGuard(dpy.get());
                            namedFramePixmap = XCompositeNameWindowPixmap(dpy.get(), frame);
                            if (compGuard.hasError() || namedFramePixmap == None) {
                                namedFramePixmap = None;
                            } else {
                                lastFrameWin = frame;
                                lastFrameW = fattr.width;
                                lastFrameH = fattr.height;
                                lastOffX = offX;
                                lastOffY = offY;
                            }
                        }

                        if (namedFramePixmap != None) {
                            const int cx = std::max(0, lastOffX);
                            const int cy = std::max(0, lastOffY);
                            const int cw = std::min(attr.width, lastFrameW - cx);
                            const int ch = std::min(attr.height, lastFrameH - cy);
                            if (cw >= 2 && ch >= 2) {
                                bool gotShm = false;
                                if (hasShm && fattr.visual && shmBuf.ensure(dpy.get(), fattr.visual, lastFrameW, lastFrameH, fattr.depth)) {
                                    X11ErrorGuard shmGuard(dpy.get());
                                    if (XShmGetImage(dpy.get(), namedFramePixmap, shmBuf.ximg, 0, 0, AllPlanes) && !shmGuard.hasError()) {
                                        QImage fullFrame = xImageToQImage(shmBuf.ximg);
                                        if (!fullFrame.isNull()) {
                                            capturedImg = (cx == 0 && cy == 0 && cw == lastFrameW && ch == lastFrameH)
                                                              ? std::move(fullFrame)
                                                              : fullFrame.copy(cx, cy, cw, ch);
                                            gotShm = !capturedImg.isNull();
                                        }
                                    }
                                }
                                if (!gotShm) {
                                    X11ErrorGuard imgGuard(dpy.get());
                                    XImage* ximg = XGetImage(dpy.get(), namedFramePixmap, cx, cy,
                                                             static_cast<unsigned int>(cw),
                                                             static_cast<unsigned int>(ch),
                                                             AllPlanes, ZPixmap);
                                    if (ximg && !imgGuard.hasError()) {
                                        capturedImg = xImageToQImage(ximg);
                                    } else {
                                        imgGuard.reset();
                                        XFreePixmap(dpy.get(), namedFramePixmap);
                                        namedFramePixmap = None;
                                    }
                                    if (ximg) XDestroyImage(ximg);
                                }
                            }
                        }
                    }
                }

                // First-frame detection OR fallback if CompositeFrame returned black/null
                if (capturedImg.isNull() || (winMethod == WindowCaptureMethod::CompositeFrame && !imageHasNonZeroPixels(capturedImg))) {
                    if (capturedImg.isNull() || ++consecutiveBlackFrames >= 3 || winMethod == WindowCaptureMethod::Auto) {
                        consecutiveBlackFrames = 0;
                        WindowCaptureMethod prev = winMethod;
                        if (winMethod == WindowCaptureMethod::CompositeFrame) {
                            // Force re-probe including direct/root fallback
                            winMethod = WindowCaptureMethod::Auto;
                        }
                        bool changed = false;
                        capturedImg = captureWindowImageWithFallback(dpy.get(), win, attr, hasComposite, winMethod, &changed);
                        if (changed || currentMethodLabel.isEmpty() || prev != winMethod) {
                            currentMethodLabel = methodDisplayName(winMethod);
                            emit captureMethodChanged(currentMethodLabel);
                            HETA_LOG_INFO("X11", QString("Window capture method selected: %1").arg(currentMethodLabel));
                        }
                    }
                } else {
                    consecutiveBlackFrames = 0;
                }
            }
        }

        if (closed) {
            emit sourceStateChanged(tr("Target window closed."), false, true);
            break;
        }

        if (minimized) {
            if (!wasMinimized) {
                wasMinimized = true;
                emit sourceStateChanged(tr("Target window is minimized (holding last frame)."), true, false);
            }
            if (lastValidImage.isNull()) {
                lastValidImage = QImage(std::max(2, source.geometry.width()),
                                        std::max(2, source.geometry.height()),
                                        QImage::Format_RGB32);
                lastValidImage.fill(Qt::black);
            }
            VideoFrame vf;
            vf.image = lastValidImage;
            vf.timestampNs = frameTimestampNs;
            vf.windowMinimized = true;
            emit frameCaptured(vf);
        } else {
            if (wasMinimized) {
                wasMinimized = false;
                emit sourceStateChanged(tr("Target window restored."), false, false);
            }
            if (!capturedImg.isNull()) {
                lastValidImage = capturedImg;
                VideoFrame vf;
                vf.image = std::move(capturedImg);
                vf.timestampNs = frameTimestampNs;
                emit frameCaptured(vf);
                ++framesInWindow;
            }
        }

        const auto afterCap = std::chrono::steady_clock::now();
        const auto fpsElapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(afterCap - fpsWindowStart).count();
        if (fpsElapsedMs >= 500) {
            const double capFps = static_cast<double>(framesInWindow) * 1000.0 / static_cast<double>(fpsElapsedMs);
            emit captureFpsUpdated(capFps);
            framesInWindow = 0;
            fpsWindowStart = afterCap;
        }

        nextTick += framePeriod;
        if (nextTick < afterCap) {
            nextTick = afterCap;
        } else {
            std::this_thread::sleep_until(nextTick);
        }
    }

    if (namedFramePixmap != None) {
        X11ErrorGuard guard(dpy.get());
        XFreePixmap(dpy.get(), namedFramePixmap);
    }
    shmBuf.destroy(dpy.get());
    m_capturing = false;
}
