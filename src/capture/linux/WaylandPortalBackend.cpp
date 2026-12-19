#include "capture/linux/WaylandPortalBackend.h"
#include "utilities/Logger.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QEventLoop>
#include <QTimer>
#include <QUuid>
#include <chrono>
#include <cstring>
#include <unistd.h>

#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>

namespace {

qint64 steadyNowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

void onStreamParamChanged(void* userdata, uint32_t id, const struct spa_pod* param) {
    auto* self = static_cast<WaylandPortalBackend*>(userdata);
    if (self) self->handlePipeWireStreamParamChanged(id, param);
}

void onStreamProcess(void* userdata) {
    auto* self = static_cast<WaylandPortalBackend*>(userdata);
    if (self) self->handlePipeWireProcess();
}

const struct pw_stream_events kStreamEvents = {
    PW_VERSION_STREAM_EVENTS,
    nullptr, // destroy
    nullptr, // state_changed
    nullptr, // control_info
    nullptr, // io_changed
    onStreamParamChanged,
    nullptr, // add_buffer
    nullptr, // remove_buffer
    onStreamProcess,
    nullptr, // drained
    nullptr, // command
    nullptr  // trigger_done
};

} // namespace

WaylandPortalBackend::WaylandPortalBackend(QObject* parent) : ICaptureBackend(parent) {
    pw_init(nullptr, nullptr);
}

WaylandPortalBackend::~WaylandPortalBackend() {
    stopCapture();
}

QString WaylandPortalBackend::sessionSummary() const {
    return QStringLiteral("Wayland Session (XDG Desktop Portal ScreenCast + PipeWire)");
}

QList<CaptureSourceInfo> WaylandPortalBackend::enumerateDisplays() {
    CaptureSourceInfo portalDisplay;
    portalDisplay.type = CaptureSourceType::Display;
    portalDisplay.id = QStringLiteral("wayland:portal:display");
    portalDisplay.name = QStringLiteral("Wayland Display (Select via System Portal)");
    portalDisplay.detail = QStringLiteral("Wayland requires the system ScreenCast dialog to authorize display capture.");
    portalDisplay.geometry = QRect(0, 0, 1280, 720);
    return { portalDisplay };
}

QList<CaptureSourceInfo> WaylandPortalBackend::enumerateWindows(bool /*includeThumbnails*/) {
    // Wayland security model does not expose arbitrary window handles/pixels without the XDG Desktop Portal picker.
    return {};
}

QPixmap WaylandPortalBackend::capturePreviewSnapshot(const CaptureSourceInfo& /*source*/) {
    return {};
}

bool WaylandPortalBackend::runPortalRequest(const QString& method, const QVariantList& args, QVariantMap& outResults, QString* errorOut) {
    QDBusInterface iface(QStringLiteral("org.freedesktop.portal.Desktop"),
                         QStringLiteral("/org/freedesktop/portal/desktop"),
                         QStringLiteral("org.freedesktop.portal.ScreenCast"),
                         QDBusConnection::sessionBus());
    if (!iface.isValid()) {
        if (errorOut) *errorOut = tr("XDG Desktop Portal ScreenCast service is unavailable in this Wayland session.");
        return false;
    }

    QDBusMessage reply = iface.callWithArgumentList(QDBus::Block, method, args);
    if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty()) {
        if (errorOut) *errorOut = tr("Portal call '%1' failed: %2").arg(method, reply.errorMessage());
        return false;
    }

    const QDBusObjectPath reqPath = qvariant_cast<QDBusObjectPath>(reply.arguments().first());
    m_portalGotResponse = false;
    m_portalResponseCode = 99;
    m_portalResults.clear();
    m_activeRequestPath = reqPath.path();

    QEventLoop loop;
    QDBusConnection::sessionBus().connect(
        QStringLiteral("org.freedesktop.portal.Desktop"),
        m_activeRequestPath,
        QStringLiteral("org.freedesktop.portal.Request"),
        QStringLiteral("Response"),
        this,
        SLOT(onPortalResponse(uint,QVariantMap)));

    QTimer pollTimer;
    pollTimer.setInterval(30);
    connect(&pollTimer, &QTimer::timeout, &loop, [&]() {
        if (m_portalGotResponse) loop.quit();
    });
    pollTimer.start();

    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start(60000);
    loop.exec();

    QDBusConnection::sessionBus().disconnect(
        QStringLiteral("org.freedesktop.portal.Desktop"),
        m_activeRequestPath,
        QStringLiteral("org.freedesktop.portal.Request"),
        QStringLiteral("Response"),
        this,
        SLOT(onPortalResponse(uint,QVariantMap)));

    outResults = m_portalResults;
    if (!m_portalGotResponse) {
        if (errorOut) *errorOut = tr("Timed out waiting for Wayland ScreenCast portal response.");
        return false;
    }
    if (m_portalResponseCode != 0) {
        if (errorOut) *errorOut = tr("ScreenCast selection was cancelled or denied by the user.");
        return false;
    }
    return true;
}

void WaylandPortalBackend::onPortalResponse(uint code, const QVariantMap& results) {
    m_portalResponseCode = code;
    m_portalResults = results;
    m_portalGotResponse = true;
}

CaptureSourceInfo WaylandPortalBackend::promptPortalSource(quint32 sourceTypeMask, QString* errorOut) {
    m_sessionHandle.clear();
    m_portalNodeId = 0;

    const QString token = QUuid::createUuid().toString(QUuid::Id128);
    const QString sessToken = QUuid::createUuid().toString(QUuid::Id128);

    QVariantMap createOpts;
    createOpts.insert(QStringLiteral("handle_token"), token);
    createOpts.insert(QStringLiteral("session_handle_token"), sessToken);

    QVariantMap createRes;
    if (!runPortalRequest(QStringLiteral("CreateSession"), {createOpts}, createRes, errorOut)) {
        return {};
    }
    m_sessionHandle = createRes.value(QStringLiteral("session_handle")).toString();
    if (m_sessionHandle.isEmpty()) {
        if (errorOut) *errorOut = tr("Portal did not return a valid session handle.");
        return {};
    }

    QVariantMap selOpts;
    selOpts.insert(QStringLiteral("handle_token"), QUuid::createUuid().toString(QUuid::Id128));
    selOpts.insert(QStringLiteral("types"), sourceTypeMask); // 1=Monitor, 2=Window
    selOpts.insert(QStringLiteral("multiple"), false);
    selOpts.insert(QStringLiteral("cursor_mode"), static_cast<quint32>(2)); // Embedded cursor

    QVariantMap selRes;
    if (!runPortalRequest(QStringLiteral("SelectSources"),
                          {QVariant::fromValue(QDBusObjectPath(m_sessionHandle)), selOpts},
                          selRes, errorOut)) {
        return {};
    }

    QVariantMap startOpts;
    startOpts.insert(QStringLiteral("handle_token"), QUuid::createUuid().toString(QUuid::Id128));
    QVariantMap startRes;
    if (!runPortalRequest(QStringLiteral("Start"),
                          {QVariant::fromValue(QDBusObjectPath(m_sessionHandle)), QString(), startOpts},
                          startRes, errorOut)) {
        return {};
    }

    const QDBusArgument streamsArg = startRes.value(QStringLiteral("streams")).value<QDBusArgument>();
    streamsArg.beginArray();
    if (!streamsArg.atEnd()) {
        streamsArg.beginStructure();
        quint32 nodeId = 0;
        QVariantMap streamProps;
        streamsArg >> nodeId >> streamProps;
        streamsArg.endStructure();
        m_portalNodeId = nodeId;
    }
    streamsArg.endArray();

    if (m_portalNodeId == 0) {
        if (errorOut) *errorOut = tr("No PipeWire video stream was returned by the Wayland portal.");
        return {};
    }

    CaptureSourceInfo info;
    info.type = (sourceTypeMask == 2) ? CaptureSourceType::Window : CaptureSourceType::Display;
    info.id = QString("wayland:node:%1").arg(m_portalNodeId);
    info.name = (sourceTypeMask == 2) ? tr("Wayland Portal Window (Node %1)").arg(m_portalNodeId)
                                      : tr("Wayland Portal Display (Node %1)").arg(m_portalNodeId);
    info.detail = QStringLiteral("PipeWire ScreenCast Portal Stream");
    info.nativeHandle = m_portalNodeId;
    info.geometry = QRect(0, 0, 1280, 720);
    return info;
}

bool WaylandPortalBackend::startCapture(const CaptureSourceInfo& source, int targetFps, QString* errorOut) {
    if (m_capturing.load()) {
        if (errorOut) *errorOut = tr("Capture already active.");
        return false;
    }

    CaptureSourceInfo chosen = source;
    if (m_sessionHandle.isEmpty() || m_portalNodeId == 0) {
        const quint32 mask = (source.type == CaptureSourceType::Window) ? 2u : 1u;
        chosen = promptPortalSource(mask, errorOut);
        if (!chosen.isValid()) return false;
    }

    QDBusInterface iface(QStringLiteral("org.freedesktop.portal.Desktop"),
                         QStringLiteral("/org/freedesktop/portal/desktop"),
                         QStringLiteral("org.freedesktop.portal.ScreenCast"),
                         QDBusConnection::sessionBus());
    QDBusReply<QDBusUnixFileDescriptor> fdReply = iface.call(
        QStringLiteral("OpenPipeWireRemote"),
        QVariant::fromValue(QDBusObjectPath(m_sessionHandle)),
        QVariantMap());

    if (!fdReply.isValid() || !fdReply.value().isValid()) {
        if (errorOut) *errorOut = tr("Failed to open PipeWire remote FD: %1").arg(fdReply.error().message());
        return false;
    }

    m_portalFd = dup(fdReply.value().fileDescriptor());
    m_activeSource = chosen;
    return startPipeWireStream(m_portalFd, m_portalNodeId, targetFps, errorOut);
}

bool WaylandPortalBackend::startPipeWireStream(int pipewireFd, uint32_t nodeId, int targetFps, QString* errorOut) {
    m_pwLoop = pw_thread_loop_new("heta-wayland-pw", nullptr);
    if (!m_pwLoop) {
        if (errorOut) *errorOut = tr("Failed to create PipeWire thread loop.");
        return false;
    }

    pw_thread_loop_lock(m_pwLoop);
    m_pwContext = pw_context_new(pw_thread_loop_get_loop(m_pwLoop), nullptr, 0);
    if (!m_pwContext) {
        pw_thread_loop_unlock(m_pwLoop);
        stopCapture();
        if (errorOut) *errorOut = tr("Failed to create PipeWire context.");
        return false;
    }

    m_pwCore = pw_context_connect_fd(m_pwContext, pipewireFd, nullptr, 0);
    if (!m_pwCore) {
        pw_thread_loop_unlock(m_pwLoop);
        stopCapture();
        if (errorOut) *errorOut = tr("Failed to connect to PipeWire ScreenCast FD.");
        return false;
    }
    m_portalFd = -1; // owned by pw_core now

    m_pwStream = pw_stream_new(
        m_pwCore, "HetaRecord-ScreenCast",
        pw_properties_new(
            PW_KEY_MEDIA_TYPE, "Video",
            PW_KEY_MEDIA_CATEGORY, "Capture",
            PW_KEY_MEDIA_ROLE, "Screen",
            nullptr));
    if (!m_pwStream) {
        pw_thread_loop_unlock(m_pwLoop);
        stopCapture();
        if (errorOut) *errorOut = tr("Failed to create PipeWire video stream.");
        return false;
    }

    m_streamListener = new spa_hook{};
    pw_stream_add_listener(m_pwStream, m_streamListener, &kStreamEvents, this);

    uint8_t buffer[1024];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buffer, sizeof(buffer));
    const struct spa_pod* params[1];
    struct spa_rectangle defSize = SPA_RECTANGLE(1280, 720);
    struct spa_rectangle minSize = SPA_RECTANGLE(16, 16);
    struct spa_rectangle maxSize = SPA_RECTANGLE(7680, 4320);
    struct spa_fraction defFps = SPA_FRACTION(static_cast<uint32_t>(targetFps), 1);
    struct spa_fraction minFps = SPA_FRACTION(1, 1);
    struct spa_fraction maxFps = SPA_FRACTION(60, 1);

    params[0] = reinterpret_cast<const struct spa_pod*>(
        spa_pod_builder_add_object(
            &b,
            SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat,
            SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
            SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
            SPA_FORMAT_VIDEO_format, SPA_POD_CHOICE_ENUM_Id(4,
                SPA_VIDEO_FORMAT_BGRx,
                SPA_VIDEO_FORMAT_BGRA,
                SPA_VIDEO_FORMAT_RGBx,
                SPA_VIDEO_FORMAT_RGBA),
            SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&defSize, &minSize, &maxSize),
            SPA_FORMAT_VIDEO_framerate, SPA_POD_CHOICE_RANGE_Fraction(&defFps, &minFps, &maxFps)));

    const int res = pw_stream_connect(
        m_pwStream,
        PW_DIRECTION_INPUT,
        nodeId,
        static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS),
        params, 1);

    pw_thread_loop_unlock(m_pwLoop);

    if (res < 0 || pw_thread_loop_start(m_pwLoop) < 0) {
        stopCapture();
        if (errorOut) *errorOut = tr("Failed to connect PipeWire stream to portal node %1.").arg(nodeId);
        return false;
    }

    m_capturing = true;
    return true;
}

void WaylandPortalBackend::handlePipeWireStreamParamChanged(uint32_t id, const struct spa_pod* param) {
    if (!param || id != SPA_PARAM_Format) return;
    struct spa_video_info_raw info{};
    if (spa_format_video_raw_parse(param, &info) < 0) return;
    m_videoWidth = static_cast<int>(info.size.width);
    m_videoHeight = static_cast<int>(info.size.height);
    m_videoFormat = info.format;
    HETA_LOG_INFO("Wayland", QString("PipeWire stream format negotiated: %1x%2 fmt=%3")
                                 .arg(m_videoWidth)
                                 .arg(m_videoHeight)
                                 .arg(m_videoFormat));
}

void WaylandPortalBackend::handlePipeWireProcess() {
    if (!m_pwStream || !m_capturing.load()) return;
    struct pw_buffer* b = pw_stream_dequeue_buffer(m_pwStream);
    if (!b) return;

    struct spa_buffer* buf = b->buffer;
    if (buf->datas[0].data && m_videoWidth > 0 && m_videoHeight > 0) {
        const uint8_t* src = static_cast<const uint8_t*>(buf->datas[0].data);
        const int stride = static_cast<int>(buf->datas[0].chunk->stride);
        if (stride > 0 && buf->datas[0].chunk->size >= static_cast<uint32_t>(stride * m_videoHeight)) {
            QImage img(m_videoWidth, m_videoHeight, QImage::Format_RGB32);
            const bool isRgbOrder = (m_videoFormat == SPA_VIDEO_FORMAT_RGBx || m_videoFormat == SPA_VIDEO_FORMAT_RGBA);
            for (int y = 0; y < m_videoHeight; ++y) {
                const uint32_t* sRow = reinterpret_cast<const uint32_t*>(src + y * stride);
                uint32_t* dRow = reinterpret_cast<uint32_t*>(img.scanLine(y));
                if (!isRgbOrder) {
                    std::memcpy(dRow, sRow, static_cast<size_t>(m_videoWidth) * 4);
                } else {
                    for (int x = 0; x < m_videoWidth; ++x) {
                        const uint32_t px = sRow[x];
                        const uint8_t r = static_cast<uint8_t>(px & 0xFF);
                        const uint8_t g = static_cast<uint8_t>((px >> 8) & 0xFF);
                        const uint8_t bl = static_cast<uint8_t>((px >> 16) & 0xFF);
                        dRow[x] = 0xFF000000U | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | bl;
                    }
                }
            }
            VideoFrame vf;
            vf.image = std::move(img);
            vf.timestampNs = steadyNowNs();
            emit frameCaptured(vf);
        }
    }

    pw_stream_queue_buffer(m_pwStream, b);
}

void WaylandPortalBackend::stopCapture() {
    m_capturing = false;
    if (m_pwLoop) {
        pw_thread_loop_stop(m_pwLoop);
    }
    if (m_pwStream) {
        pw_stream_destroy(m_pwStream);
        m_pwStream = nullptr;
    }
    if (m_streamListener) {
        delete m_streamListener;
        m_streamListener = nullptr;
    }
    if (m_pwCore) {
        pw_core_disconnect(m_pwCore);
        m_pwCore = nullptr;
    }
    if (m_pwContext) {
        pw_context_destroy(m_pwContext);
        m_pwContext = nullptr;
    }
    if (m_pwLoop) {
        pw_thread_loop_destroy(m_pwLoop);
        m_pwLoop = nullptr;
    }
    if (m_portalFd >= 0) {
        close(m_portalFd);
        m_portalFd = -1;
    }
    m_portalNodeId = 0;
    m_sessionHandle.clear();
}
