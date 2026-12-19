#include "capture/CaptureFactory.h"

#include <QProcessEnvironment>

#ifdef HETA_PLATFORM_LINUX
#include "capture/linux/WaylandPortalBackend.h"
#include "capture/linux/X11CaptureBackend.h"
#elif defined(HETA_PLATFORM_WINDOWS)
#include "capture/windows/Win32CaptureBackend.h"
#endif

bool CaptureFactory::isWaylandSession() {
#ifdef HETA_PLATFORM_LINUX
    const auto env = QProcessEnvironment::systemEnvironment();
    const QString xdgType = env.value(QStringLiteral("XDG_SESSION_TYPE")).toLower();
    const QString waylandDisp = env.value(QStringLiteral("WAYLAND_DISPLAY"));
    return xdgType == "wayland" || (!waylandDisp.isEmpty() && xdgType != "x11");
#else
    return false;
#endif
}

QString CaptureFactory::platformDisplayServerName() {
#ifdef HETA_PLATFORM_LINUX
    return isWaylandSession() ? QStringLiteral("Wayland") : QStringLiteral("X11");
#elif defined(HETA_PLATFORM_WINDOWS)
    return QStringLiteral("Windows DWM / Win32");
#else
    return QStringLiteral("Unknown");
#endif
}

std::unique_ptr<ICaptureBackend> CaptureFactory::createBackend(QObject* parent) {
#ifdef HETA_PLATFORM_LINUX
    if (isWaylandSession()) {
        return std::make_unique<WaylandPortalBackend>(parent);
    }
    return std::make_unique<X11CaptureBackend>(parent);
#elif defined(HETA_PLATFORM_WINDOWS)
    return std::make_unique<Win32CaptureBackend>(parent);
#else
    Q_UNUSED(parent);
    return nullptr;
#endif
}
