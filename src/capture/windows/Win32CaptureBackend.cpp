#include "capture/windows/Win32CaptureBackend.h"
#include "utilities/Logger.h"

#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <psapi.h>
#include <wrl/client.h>

#include <QFileInfo>
#include <algorithm>
#include <chrono>
#include <cstring>

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

namespace {

qint64 nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

QIcon hiconToQIcon(HICON hIcon) {
    if (!hIcon) return {};
    ICONINFO ii{};
    if (!GetIconInfo(hIcon, &ii)) return {};

    BITMAP bm{};
    if (!GetObject(ii.hbmColor ? ii.hbmColor : ii.hbmMask, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) {
        if (ii.hbmColor) DeleteObject(ii.hbmColor);
        if (ii.hbmMask) DeleteObject(ii.hbmMask);
        return {};
    }

    const int w = bm.bmWidth;
    const int h = ii.hbmColor ? bm.bmHeight : (bm.bmHeight / 2);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    QImage img(w, h, QImage::Format_ARGB32);
    HDC hdc = GetDC(nullptr);
    if (ii.hbmColor) {
        GetDIBits(hdc, ii.hbmColor, 0, static_cast<UINT>(h), img.bits(), &bmi, DIB_RGB_COLORS);
    }
    ReleaseDC(nullptr, hdc);

    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    return QIcon(QPixmap::fromImage(img));
}

QImage captureWindowImageGdi(HWND hwnd, int w, int h) {
    if (w <= 1 || h <= 1) return {};
    HDC hdcWin = GetDC(hwnd);
    if (!hdcWin) return {};
    HDC hdcMem = CreateCompatibleDC(hdcWin);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(hdcWin, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hBmp || !bits) {
        if (hBmp) DeleteObject(hBmp);
        DeleteDC(hdcMem);
        ReleaseDC(hwnd, hdcWin);
        return {};
    }

    HGDIOBJ oldObj = SelectObject(hdcMem, hBmp);
    BOOL ok = PrintWindow(hwnd, hdcMem, PW_RENDERFULLCONTENT);
    if (!ok) {
        HDC wdc = GetWindowDC(hwnd);
        if (wdc) {
            ok = BitBlt(hdcMem, 0, 0, w, h, wdc, 0, 0, SRCCOPY);
            ReleaseDC(hwnd, wdc);
        }
    }

    QImage out;
    if (ok) {
        out = QImage(w, h, QImage::Format_RGB32);
        std::memcpy(out.bits(), bits, static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
        uint32_t* px = reinterpret_cast<uint32_t*>(out.bits());
        const size_t total = static_cast<size_t>(w) * static_cast<size_t>(h);
        for (size_t i = 0; i < total; ++i) {
            px[i] |= 0xFF000000U;
        }
    }

    SelectObject(hdcMem, oldObj);
    DeleteObject(hBmp);
    DeleteDC(hdcMem);
    ReleaseDC(hwnd, hdcWin);
    return out;
}

void drawCursorGdi(HDC hdcMem, const QRect& captureRect) {
    CURSORINFO ci{};
    ci.cbSize = sizeof(ci);
    if (GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING)) {
        ICONINFO ii{};
        if (GetIconInfo(ci.hCursor, &ii)) {
            const int cx = ci.ptScreenPos.x - static_cast<int>(ii.xHotspot) - captureRect.x();
            const int cy = ci.ptScreenPos.y - static_cast<int>(ii.yHotspot) - captureRect.y();
            DrawIconEx(hdcMem, cx, cy, ci.hCursor, 0, 0, 0, nullptr, DI_NORMAL);
            if (ii.hbmColor) DeleteObject(ii.hbmColor);
            if (ii.hbmMask) DeleteObject(ii.hbmMask);
        }
    }
}

void drawCursorOnQImage(QImage& img, const QRect& captureRect) {
    CURSORINFO ci{};
    ci.cbSize = sizeof(ci);
    if (!GetCursorInfo(&ci) || !(ci.flags & CURSOR_SHOWING)) return;
    ICONINFO ii{};
    if (!GetIconInfo(ci.hCursor, &ii)) return;

    const int cx = ci.ptScreenPos.x - static_cast<int>(ii.xHotspot) - captureRect.x();
    const int cy = ci.ptScreenPos.y - static_cast<int>(ii.yHotspot) - captureRect.y();
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);

    constexpr int kMaxCur = 64;
    const int px0 = std::max(0, cx);
    const int py0 = std::max(0, cy);
    const int px1 = std::min(img.width(), cx + kMaxCur);
    const int py1 = std::min(img.height(), cy + kMaxCur);
    const int pw = px1 - px0;
    const int ph = py1 - py0;
    if (pw <= 0 || ph <= 0) return;

    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) return;
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = pw;
    bmi.bmiHeader.biHeight = -ph;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (hBmp && bits) {
        uint8_t* dstBytes = static_cast<uint8_t*>(bits);
        for (int y = 0; y < ph; ++y) {
            std::memcpy(dstBytes + y * pw * 4,
                        img.constScanLine(py0 + y) + px0 * 4,
                        static_cast<size_t>(pw) * 4);
        }
        HGDIOBJ oldObj = SelectObject(hdcMem, hBmp);
        DrawIconEx(hdcMem, cx - px0, cy - py0, ci.hCursor, 0, 0, 0, nullptr, DI_NORMAL);
        SelectObject(hdcMem, oldObj);
        for (int y = 0; y < ph; ++y) {
            const uint32_t* sRow = reinterpret_cast<const uint32_t*>(dstBytes + y * pw * 4);
            uint32_t* dRow = reinterpret_cast<uint32_t*>(img.scanLine(py0 + y)) + px0;
            for (int x = 0; x < pw; ++x) {
                dRow[x] = sRow[x] | 0xFF000000U;
            }
        }
    }
    if (hBmp) DeleteObject(hBmp);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
}

class DxgiDisplayDuplicator {
public:
    bool init(HMONITOR targetMon, const QRect& targetRect) {
        reset();
        Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
        if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(factory.GetAddressOf())))) {
            return false;
        }
        for (UINT ai = 0; ; ++ai) {
            Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
            if (factory->EnumAdapters1(ai, adapter.GetAddressOf()) == DXGI_ERROR_NOT_FOUND) break;
            for (UINT oi = 0; ; ++oi) {
                Microsoft::WRL::ComPtr<IDXGIOutput> output;
                if (adapter->EnumOutputs(oi, output.GetAddressOf()) == DXGI_ERROR_NOT_FOUND) break;
                DXGI_OUTPUT_DESC desc{};
                if (FAILED(output->GetDesc(&desc))) continue;
                const QRect outRect(desc.DesktopCoordinates.left,
                                    desc.DesktopCoordinates.top,
                                    desc.DesktopCoordinates.right - desc.DesktopCoordinates.left,
                                    desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top);
                if ((targetMon && desc.Monitor == targetMon) || (!targetMon && outRect == targetRect)) {
                    Microsoft::WRL::ComPtr<IDXGIOutput1> output1;
                    if (FAILED(output.As(&output1))) continue;

                    D3D_FEATURE_LEVEL fl{};
                    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
                    if (FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags,
                                                 nullptr, 0, D3D11_SDK_VERSION,
                                                 m_device.GetAddressOf(), &fl, m_context.GetAddressOf()))) {
                        continue;
                    }
                    if (SUCCEEDED(output1->DuplicateOutput(m_device.Get(), m_dupl.GetAddressOf())) && m_dupl) {
                        m_width = outRect.width();
                        m_height = outRect.height();
                        m_rect = outRect;
                        return true;
                    }
                    reset();
                }
            }
        }
        return false;
    }

    // Returns true if DXGI call succeeded (frame may be empty on timeout, meaning reuse last valid frame).
    // Returns false if duplication is lost/unavailable and caller should re-init or fallback to GDI.
    bool acquireFrame(QImage& outImage) {
        if (!m_dupl || !m_device || !m_context) return false;

        DXGI_OUTDUPL_FRAME_INFO fi{};
        Microsoft::WRL::ComPtr<IDXGIResource> res;
        const HRESULT hr = m_dupl->AcquireNextFrame(16, &fi, res.GetAddressOf());
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
            return true;
        }
        if (FAILED(hr)) {
            reset();
            return false;
        }

        bool ok = false;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> srcTex;
        if (res && SUCCEEDED(res.As(&srcTex)) && srcTex) {
            D3D11_TEXTURE2D_DESC srcDesc{};
            srcTex->GetDesc(&srcDesc);
            if (!m_staging || m_stagingW != static_cast<int>(srcDesc.Width) || m_stagingH != static_cast<int>(srcDesc.Height)) {
                m_staging.Reset();
                D3D11_TEXTURE2D_DESC stDesc{};
                stDesc.Width = srcDesc.Width;
                stDesc.Height = srcDesc.Height;
                stDesc.MipLevels = 1;
                stDesc.ArraySize = 1;
                stDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                stDesc.SampleDesc.Count = 1;
                stDesc.Usage = D3D11_USAGE_STAGING;
                stDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                if (SUCCEEDED(m_device->CreateTexture2D(&stDesc, nullptr, m_staging.GetAddressOf()))) {
                    m_stagingW = static_cast<int>(srcDesc.Width);
                    m_stagingH = static_cast<int>(srcDesc.Height);
                }
            }
            if (m_staging) {
                m_context->CopyResource(m_staging.Get(), srcTex.Get());
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (SUCCEEDED(m_context->Map(m_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)) && mapped.pData) {
                    const int w = m_stagingW;
                    const int h = m_stagingH;
                    QImage img(w, h, QImage::Format_RGB32);
                    const uint8_t* srcBytes = static_cast<const uint8_t*>(mapped.pData);
                    for (int y = 0; y < h; ++y) {
                        const uint32_t* sRow = reinterpret_cast<const uint32_t*>(srcBytes + y * mapped.RowPitch);
                        uint32_t* dRow = reinterpret_cast<uint32_t*>(img.scanLine(y));
                        for (int x = 0; x < w; ++x) {
                            dRow[x] = sRow[x] | 0xFF000000U;
                        }
                    }
                    m_context->Unmap(m_staging.Get(), 0);
                    drawCursorOnQImage(img, m_rect);
                    outImage = std::move(img);
                    ok = true;
                }
            }
        }
        m_dupl->ReleaseFrame();
        return ok || fi.LastPresentTime.QuadPart == 0;
    }

    void reset() {
        m_staging.Reset();
        m_dupl.Reset();
        m_context.Reset();
        m_device.Reset();
        m_stagingW = 0;
        m_stagingH = 0;
    }

private:
    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
    Microsoft::WRL::ComPtr<IDXGIOutputDuplication> m_dupl;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_staging;
    int m_width = 0;
    int m_height = 0;
    int m_stagingW = 0;
    int m_stagingH = 0;
    QRect m_rect;
};

QImage captureRegionGdi(const QRect& rect) {
    const int w = std::max(2, rect.width());
    const int h = std::max(2, rect.height());
    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) return {};
    HDC hdcMem = CreateCompatibleDC(hdcScreen);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hBmp || !bits) {
        if (hBmp) DeleteObject(hBmp);
        DeleteDC(hdcMem);
        ReleaseDC(nullptr, hdcScreen);
        return {};
    }

    HGDIOBJ oldObj = SelectObject(hdcMem, hBmp);
    BitBlt(hdcMem, 0, 0, w, h, hdcScreen, rect.x(), rect.y(), SRCCOPY | CAPTUREBLT);
    drawCursorGdi(hdcMem, rect);

    QImage out(w, h, QImage::Format_RGB32);
    std::memcpy(out.bits(), bits, static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    uint32_t* px = reinterpret_cast<uint32_t*>(out.bits());
    const size_t total = static_cast<size_t>(w) * static_cast<size_t>(h);
    for (size_t i = 0; i < total; ++i) {
        px[i] |= 0xFF000000U;
    }

    SelectObject(hdcMem, oldObj);
    DeleteObject(hBmp);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
    return out;
}

QString processNameFromPid(DWORD pid) {
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return {};
    wchar_t buf[MAX_PATH] = {0};
    DWORD sz = MAX_PATH;
    QString out;
    if (QueryFullProcessImageNameW(hProc, 0, buf, &sz)) {
        out = QFileInfo(QString::fromWCharArray(buf)).baseName();
    }
    CloseHandle(hProc);
    return out;
}

struct WinEnumContext {
    DWORD selfPid = 0;
    bool includeThumbnails = true;
    QList<CaptureSourceInfo> list;
};

BOOL CALLBACK enumWindowsProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<WinEnumContext*>(lParam);
    if (!IsWindowVisible(hwnd)) return TRUE;

    // Skip cloaked UWP/background windows
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) {
        return TRUE;
    }

    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (exStyle & WS_EX_TOOLWINDOW) return TRUE;

    int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == ctx->selfPid) return TRUE;

    RECT r{};
    if (!GetWindowRect(hwnd, &r)) return TRUE;
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    if (w < 32 || h < 32) return TRUE;

    std::wstring titleBuf(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(hwnd, &titleBuf[0], len + 1);
    const QString title = QString::fromStdWString(titleBuf.c_str()).trimmed();
    if (title.isEmpty()) return TRUE;

    const QString procName = processNameFromPid(pid);

    CaptureSourceInfo info;
    info.type = CaptureSourceType::Window;
    info.id = QString("win32:hwnd:0x%1").arg(reinterpret_cast<quintptr>(hwnd), 0, 16);
    info.name = title;
    info.detail = procName.isEmpty()
                      ? QString("%1 x %2").arg(w).arg(h)
                      : QString("%1 • %2 x %3").arg(procName).arg(w).arg(h);
    info.nativeHandle = static_cast<quint64>(reinterpret_cast<quintptr>(hwnd));
    info.processId = static_cast<quint64>(pid);
    info.geometry = QRect(r.left, r.top, w, h);

    HICON hIcon = reinterpret_cast<HICON>(SendMessageW(hwnd, WM_GETICON, ICON_BIG, 0));
    if (!hIcon) hIcon = reinterpret_cast<HICON>(SendMessageW(hwnd, WM_GETICON, ICON_SMALL2, 0));
    if (!hIcon) hIcon = reinterpret_cast<HICON>(GetClassLongPtrW(hwnd, GCLP_HICON));
    info.icon = hiconToQIcon(hIcon);

    if (ctx->includeThumbnails && !IsIconic(hwnd)) {
        QImage snap = captureWindowImageGdi(hwnd, w, h);
        if (!snap.isNull()) {
            info.thumbnail = QPixmap::fromImage(snap.scaled(240, 140, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }

    ctx->list.append(info);
    return TRUE;
}

BOOL CALLBACK enumMonitorsProc(HMONITOR hMon, HDC /*hdc*/, LPRECT /*lprc*/, LPARAM lParam) {
    auto* list = reinterpret_cast<QList<CaptureSourceInfo>*>(lParam);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return TRUE;

    const int w = mi.rcMonitor.right - mi.rcMonitor.left;
    const int h = mi.rcMonitor.bottom - mi.rcMonitor.top;
    const QString devName = QString::fromWCharArray(mi.szDevice);
    const bool primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;

    CaptureSourceInfo info;
    info.type = CaptureSourceType::Display;
    info.id = QString("win32:disp:%1").arg(devName);
    info.name = primary ? QString("Display %1 (Primary)").arg(list->size() + 1)
                        : QString("Display %1 (%2)").arg(list->size() + 1).arg(devName);
    info.geometry = QRect(mi.rcMonitor.left, mi.rcMonitor.top, w, h);
    info.detail = QString("%1 x %2 (%3, %4)").arg(w).arg(h).arg(mi.rcMonitor.left).arg(mi.rcMonitor.top);
    info.nativeHandle = static_cast<quint64>(reinterpret_cast<quintptr>(hMon));
    list->append(info);
    return TRUE;
}

} // namespace

Win32CaptureBackend::Win32CaptureBackend(QObject* parent) : ICaptureBackend(parent) {}

Win32CaptureBackend::~Win32CaptureBackend() {
    stopCapture();
}

QList<CaptureSourceInfo> Win32CaptureBackend::enumerateDisplays() {
    QList<CaptureSourceInfo> list;
    EnumDisplayMonitors(nullptr, nullptr, enumMonitorsProc, reinterpret_cast<LPARAM>(&list));
    return list;
}

QList<CaptureSourceInfo> Win32CaptureBackend::enumerateWindows(bool includeThumbnails) {
    WinEnumContext ctx;
    ctx.selfPid = GetCurrentProcessId();
    ctx.includeThumbnails = includeThumbnails;
    EnumWindows(enumWindowsProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.list;
}

QPixmap Win32CaptureBackend::capturePreviewSnapshot(const CaptureSourceInfo& source) {
    if (!source.isValid()) return {};
    if (source.type == CaptureSourceType::Display) {
        const QImage img = captureRegionGdi(source.geometry);
        return img.isNull() ? QPixmap() : QPixmap::fromImage(img.scaled(480, 270, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    HWND hwnd = reinterpret_cast<HWND>(static_cast<quintptr>(source.nativeHandle));
    if (!IsWindow(hwnd) || IsIconic(hwnd)) return {};
    RECT r{};
    GetWindowRect(hwnd, &r);
    const QImage img = captureWindowImageGdi(hwnd, r.right - r.left, r.bottom - r.top);
    return img.isNull() ? QPixmap() : QPixmap::fromImage(img.scaled(480, 270, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

bool Win32CaptureBackend::startCapture(const CaptureSourceInfo& source, int targetFps, QString* errorOut) {
    if (m_capturing.load()) {
        if (errorOut) *errorOut = QStringLiteral("Capture already active.");
        return false;
    }
    if (!source.isValid()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid capture source.");
        return false;
    }
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_activeSource = source;
    m_stopRequested = false;
    m_capturing = true;
    m_thread = std::thread(&Win32CaptureBackend::captureLoop, this, source, std::max(1, targetFps));
    return true;
}

void Win32CaptureBackend::stopCapture() {
    m_stopRequested = true;
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_capturing = false;
}

void Win32CaptureBackend::captureLoop(CaptureSourceInfo source, int targetFps) {
    const auto framePeriod = std::chrono::microseconds(1000000 / std::max(1, targetFps));
    auto nextTick = std::chrono::steady_clock::now();
    auto fpsWinStart = nextTick;
    int fpsFrames = 0;
    bool wasMinimized = false;
    QImage lastValidImage;

    DxgiDisplayDuplicator dxgi;
    bool usingDxgi = false;
    if (source.type == CaptureSourceType::Display) {
        HMONITOR hMon = reinterpret_cast<HMONITOR>(static_cast<quintptr>(source.nativeHandle));
        usingDxgi = dxgi.init(hMon, source.geometry);
        emit captureMethodChanged(usingDxgi ? QStringLiteral("Windows DXGI Desktop Duplication")
                                            : QStringLiteral("Windows GDI BitBlt Display"));
    } else {
        emit captureMethodChanged(QStringLiteral("Windows PrintWindow (DWM/GDI)"));
    }

    while (!m_stopRequested.load()) {
        nextTick += framePeriod;
        const qint64 frameStartNs = nowNs();

        QImage captured;
        bool minimized = false;
        bool closed = false;

        if (source.type == CaptureSourceType::Display) {
            if (usingDxgi) {
                QImage dxImg;
                if (dxgi.acquireFrame(dxImg)) {
                    if (!dxImg.isNull()) {
                        captured = std::move(dxImg);
                    } else if (!lastValidImage.isNull()) {
                        captured = lastValidImage;
                    } else {
                        captured = captureRegionGdi(source.geometry);
                    }
                } else {
                    usingDxgi = false;
                    emit captureMethodChanged(QStringLiteral("Windows GDI BitBlt Display (Fallback)"));
                    captured = captureRegionGdi(source.geometry);
                }
            } else {
                captured = captureRegionGdi(source.geometry);
            }
        } else {
            HWND hwnd = reinterpret_cast<HWND>(static_cast<quintptr>(source.nativeHandle));
            if (!IsWindow(hwnd)) {
                closed = true;
            } else if (IsIconic(hwnd)) {
                minimized = true;
            } else {
                RECT r{};
                if (GetWindowRect(hwnd, &r)) {
                    const int w = r.right - r.left;
                    const int h = r.bottom - r.top;
                    if (w >= 2 && h >= 2) {
                        captured = captureWindowImageGdi(hwnd, w, h);
                    }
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
            vf.timestampNs = frameStartNs;
            vf.windowMinimized = true;
            emit frameCaptured(vf);
            ++fpsFrames;
        } else {
            if (wasMinimized) {
                wasMinimized = false;
                emit sourceStateChanged(tr("Target window restored."), false, false);
            }
            if (!captured.isNull()) {
                lastValidImage = captured;
                VideoFrame vf;
                vf.image = std::move(captured);
                vf.timestampNs = frameStartNs;
                emit frameCaptured(vf);
                ++fpsFrames;
            }
        }

        const auto now = std::chrono::steady_clock::now();
        const auto fpsElapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - fpsWinStart).count();
        if (fpsElapsedMs >= 500) {
            emit captureFpsUpdated(static_cast<double>(fpsFrames) * 1000.0 / static_cast<double>(fpsElapsedMs));
            fpsFrames = 0;
            fpsWinStart = now;
        }

        if (nextTick > now) {
            std::this_thread::sleep_until(nextTick);
        } else {
            nextTick = now;
        }
    }

    dxgi.reset();
    m_capturing = false;
}
