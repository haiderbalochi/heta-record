#include "audio/linux/PulsePipeWireAudioBackend.h"
#include "utilities/Logger.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <chrono>
#include <cstring>

#include <pipewire/node.h>
#include <pipewire/pipewire.h>
#include <pulse/pulseaudio.h>
#include <spa/param/audio/format-utils.h>
#include <spa/utils/dict.h>
#include <spa/utils/hook.h>

namespace {

qint64 nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool isDescendantOrSamePid(quint64 candidatePid, quint64 ancestorPid) {
    if (candidatePid == 0 || ancestorPid == 0) return false;
    if (candidatePid == ancestorPid) return true;

    quint64 cur = candidatePid;
    for (int depth = 0; depth < 8 && cur > 1; ++depth) {
        QFile statFile(QString("/proc/%1/stat").arg(cur));
        if (!statFile.open(QIODevice::ReadOnly)) break;
        const QByteArray data = statFile.readAll();
        const int rparen = data.lastIndexOf(')');
        if (rparen < 0) break;
        const QList<QByteArray> parts = data.mid(rparen + 2).split(' ');
        if (parts.size() < 2) break;
        bool ok = false;
        const quint64 ppid = parts.at(1).toULongLong(&ok);
        if (!ok || ppid <= 1) break;
        if (ppid == ancestorPid) return true;
        cur = ppid;
    }
    return false;
}

// PulseAudio trampolines
void paContextStateCb(pa_context* /*c*/, void* userdata) {
    auto* self = static_cast<PulsePipeWireAudioBackend*>(userdata);
    if (self) self->onPaContextState();
}

void paStreamReadCb(pa_stream* /*s*/, size_t /*length*/, void* userdata) {
    auto* self = static_cast<PulsePipeWireAudioBackend*>(userdata);
    if (self) self->onPaStreamRead();
}

// PipeWire trampolines
void pwRegGlobalCb(void* data, uint32_t id, uint32_t /*permissions*/,
                   const char* type, uint32_t /*version*/, const struct spa_dict* props) {
    auto* self = static_cast<PulsePipeWireAudioBackend*>(data);
    if (self) self->onPwGlobalAdded(id, type, props);
}

void pwRegGlobalRemoveCb(void* data, uint32_t id) {
    auto* self = static_cast<PulsePipeWireAudioBackend*>(data);
    if (self) self->onPwGlobalRemoved(id);
}

const struct pw_registry_events kPwRegEvents = {
    PW_VERSION_REGISTRY_EVENTS,
    pwRegGlobalCb,
    pwRegGlobalRemoveCb
};

struct PwNodeHookData {
    PulsePipeWireAudioBackend* self = nullptr;
    uint32_t id = 0;
};

void pwNodeInfoCb(void* data, const struct pw_node_info* info) {
    auto* ctx = static_cast<PwNodeHookData*>(data);
    if (ctx && ctx->self && info && info->props) {
        ctx->self->onPwNodeInfo(ctx->id, info->props);
    }
}

const struct pw_node_events kPwNodeEvents = {
    PW_VERSION_NODE_EVENTS,
    pwNodeInfoCb,
    nullptr
};

void pwStreamProcessCb(void* userdata) {
    auto* self = static_cast<PulsePipeWireAudioBackend*>(userdata);
    if (self) self->onPwStreamProcess();
}

void pwStreamStateChangedCb(void* userdata, enum pw_stream_state /*old*/, enum pw_stream_state state, const char* /*error*/) {
    auto* self = static_cast<PulsePipeWireAudioBackend*>(userdata);
    if (self) self->onPwStreamStateChanged(static_cast<int>(state));
}

void updateNodeEntryFromDict(PulsePipeWireAudioBackend* /*unused*/,
                             const struct spa_dict* props,
                             QString& serial,
                             quint64& pid,
                             QString& appName,
                             QString& nodeName,
                             QString& binary) {
    if (!props) return;
    if (const char* serStr = spa_dict_lookup(props, PW_KEY_OBJECT_SERIAL)) {
        serial = QString::fromUtf8(serStr);
    }
    if (const char* pidStr = spa_dict_lookup(props, PW_KEY_APP_PROCESS_ID)) {
        bool ok = false;
        const quint64 parsed = QString::fromUtf8(pidStr).toULongLong(&ok);
        if (ok && parsed > 0) pid = parsed;
    }
    if (const char* appStr = spa_dict_lookup(props, PW_KEY_APP_NAME)) {
        appName = QString::fromUtf8(appStr);
    }
    if (const char* nodeStr = spa_dict_lookup(props, PW_KEY_NODE_NAME)) {
        nodeName = QString::fromUtf8(nodeStr);
    }
    if (const char* binStr = spa_dict_lookup(props, PW_KEY_APP_PROCESS_BINARY)) {
        binary = QString::fromUtf8(binStr);
    }
}

const struct pw_stream_events kPwAudioStreamEvents = {
    PW_VERSION_STREAM_EVENTS,
    nullptr, // destroy
    pwStreamStateChangedCb,
    nullptr, // control_info
    nullptr, // io_changed
    nullptr, // param_changed
    nullptr, // add_buffer
    nullptr, // remove_buffer
    pwStreamProcessCb,
    nullptr, // drained
    nullptr, // command
    nullptr  // trigger_done
};

} // namespace

struct PulsePipeWireAudioBackend::PwNodeBinding {
    PwNodeHookData hookData{};
    pw_proxy* proxy = nullptr;
    spa_hook hook{};
};

PulsePipeWireAudioBackend::PulsePipeWireAudioBackend(QObject* parent) : IAudioBackend(parent) {
    pw_init(nullptr, nullptr);
}

PulsePipeWireAudioBackend::~PulsePipeWireAudioBackend() {
    stop();
}

bool PulsePipeWireAudioBackend::isPipeWireAvailable() {
    pw_main_loop* loop = pw_main_loop_new(nullptr);
    if (!loop) return false;
    pw_context* ctx = pw_context_new(pw_main_loop_get_loop(loop), nullptr, 0);
    if (!ctx) {
        pw_main_loop_destroy(loop);
        return false;
    }
    pw_core* core = pw_context_connect(ctx, nullptr, 0);
    const bool ok = (core != nullptr);
    if (core) pw_core_disconnect(core);
    pw_context_destroy(ctx);
    pw_main_loop_destroy(loop);
    return ok;
}

AudioCapabilities PulsePipeWireAudioBackend::queryCapabilities(quint64 targetProcessId, const QString& targetAppName) const {
    AudioCapabilities caps;
    const auto devs = enumerateDesktopDevices();
    caps.desktopAudioSupported = !devs.isEmpty();
    caps.desktopAudioNotice = caps.desktopAudioSupported
                                  ? tr("Desktop audio ready via PulseAudio/PipeWire monitor.")
                                  : tr("No desktop audio output monitor found.");

    const bool pwOk = isPipeWireAvailable();
    caps.windowAudioSupported = pwOk;
    if (!pwOk) {
        caps.windowAudioNotice = tr("Per-window audio capture requires PipeWire, which is not active in this session. Use Desktop Audio instead.");
    } else if (targetProcessId == 0 && targetAppName.trimmed().isEmpty()) {
        caps.windowAudioNotice = tr("PipeWire ready. Select a target window to isolate its application audio.");
    } else {
        caps.windowAudioNotice = tr("PipeWire per-application audio capture ready (matches active audio streams for this app).");
    }
    return caps;
}

QList<AudioDeviceInfo> PulsePipeWireAudioBackend::enumerateDesktopDevices() const {
    QList<AudioDeviceInfo> devices;

    pa_mainloop* ml = pa_mainloop_new();
    if (!ml) return devices;
    pa_mainloop_api* api = pa_mainloop_get_api(ml);
    pa_context* ctx = pa_context_new(api, "HetaRecord-Enum");
    if (!ctx) {
        pa_mainloop_free(ml);
        return devices;
    }

    struct EnumState {
        bool ready = false;
        bool failed = false;
        QString defaultSink;
        QList<AudioDeviceInfo> list;
    } state;

    pa_context_set_state_callback(ctx, [](pa_context* c, void* ud) {
        auto* st = static_cast<EnumState*>(ud);
        const pa_context_state_t s = pa_context_get_state(c);
        if (s == PA_CONTEXT_READY) st->ready = true;
        else if (s == PA_CONTEXT_FAILED || s == PA_CONTEXT_TERMINATED) st->failed = true;
    }, &state);

    if (pa_context_connect(ctx, nullptr, PA_CONTEXT_NOFLAGS, nullptr) < 0) {
        pa_context_unref(ctx);
        pa_mainloop_free(ml);
        return devices;
    }

    for (int i = 0; i < 200 && !state.ready && !state.failed; ++i) {
        pa_mainloop_iterate(ml, 0, nullptr);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    if (state.ready) {
        pa_operation* op1 = pa_context_get_server_info(ctx, [](pa_context* /*c*/, const pa_server_info* info, void* ud) {
            auto* st = static_cast<EnumState*>(ud);
            if (info && info->default_sink_name) {
                st->defaultSink = QString::fromUtf8(info->default_sink_name);
            }
        }, &state);
        if (op1) {
            while (pa_operation_get_state(op1) == PA_OPERATION_RUNNING) {
                pa_mainloop_iterate(ml, 1, nullptr);
            }
            pa_operation_unref(op1);
        }

        pa_operation* op2 = pa_context_get_sink_info_list(ctx, [](pa_context* /*c*/, const pa_sink_info* info, int eol, void* ud) {
            if (eol > 0 || !info) return;
            auto* st = static_cast<EnumState*>(ud);
            AudioDeviceInfo d;
            d.id = QString::fromUtf8(info->monitor_source_name ? info->monitor_source_name : "");
            d.name = QString::fromUtf8(info->description ? info->description : info->name);
            d.isMonitor = true;
            d.isDefault = (!st->defaultSink.isEmpty() && QString::fromUtf8(info->name) == st->defaultSink);
            if (!d.id.isEmpty()) {
                st->list.append(d);
            }
        }, &state);
        if (op2) {
            while (pa_operation_get_state(op2) == PA_OPERATION_RUNNING) {
                pa_mainloop_iterate(ml, 1, nullptr);
            }
            pa_operation_unref(op2);
        }
    }

    pa_context_disconnect(ctx);
    pa_context_unref(ctx);
    pa_mainloop_free(ml);

    devices = state.list;
    std::sort(devices.begin(), devices.end(), [](const AudioDeviceInfo& a, const AudioDeviceInfo& b) {
        return a.isDefault && !b.isDefault;
    });
    return devices;
}

bool PulsePipeWireAudioBackend::start(bool enableDesktop,
                                      bool enableWindow,
                                      const QString& desktopDeviceId,
                                      quint64 targetProcessId,
                                      const QString& targetAppName,
                                      QString* warningOut) {
    stop();

    m_mixer.reset();
    m_mixer.setDesktopEnabled(enableDesktop);
    m_mixer.setWindowEnabled(enableWindow);
    m_targetPid = targetProcessId;
    m_targetAppName = targetAppName;

    QStringList warnings;

    QString paErr;
    if (!startPulseDesktop(desktopDeviceId, &paErr)) {
        warnings << paErr;
        emit desktopStatusChanged(paErr, false);
    } else {
        emit desktopStatusChanged(enableDesktop ? tr("Desktop audio active") : tr("Desktop audio muted"), enableDesktop);
    }

    QString pwWarn;
    if (!startPipeWireWindowAudio(targetProcessId, targetAppName, &pwWarn)) {
        if (!pwWarn.isEmpty()) warnings << pwWarn;
        emit windowStatusChanged(pwWarn.isEmpty() ? tr("Window audio unavailable") : pwWarn, false);
    } else {
        emit windowStatusChanged(enableWindow ? tr("Listening for window audio...") : tr("Window audio muted"), enableWindow);
    }

    if (warningOut && !warnings.isEmpty()) {
        *warningOut = warnings.join(" ");
    }

    m_stopRequested = false;
    m_running = true;
    m_mixerThread = std::thread(&PulsePipeWireAudioBackend::mixerLoop, this);
    return true;
}

void PulsePipeWireAudioBackend::stop() {
    m_stopRequested = true;
    if (m_mixerThread.joinable()) {
        m_mixerThread.join();
    }
    m_running = false;
    stopPipeWireWindowAudio();
    stopPulseDesktop();
}

void PulsePipeWireAudioBackend::setDesktopEnabled(bool enabled) {
    m_mixer.setDesktopEnabled(enabled);
    emit desktopStatusChanged(enabled ? tr("Desktop audio active") : tr("Desktop audio muted"), enabled);
}

void PulsePipeWireAudioBackend::setWindowEnabled(bool enabled) {
    m_mixer.setWindowEnabled(enabled);
    if (!enabled) {
        emit windowStatusChanged(tr("Window audio muted"), false);
    } else {
        QMutexLocker locker(&m_pwMetaMutex);
        emit windowStatusChanged(m_windowStreamMatched ? tr("Window audio active") : tr("Waiting for app audio stream..."), true);
    }
}

void PulsePipeWireAudioBackend::setDesktopGain(float linearGain) {
    m_mixer.setDesktopGain(linearGain);
}

void PulsePipeWireAudioBackend::setWindowGain(float linearGain) {
    m_mixer.setWindowGain(linearGain);
}

void PulsePipeWireAudioBackend::updateTargetWindow(quint64 targetProcessId, const QString& targetAppName) {
    {
        QMutexLocker locker(&m_pwMetaMutex);
        m_targetPid = targetProcessId;
        m_targetAppName = targetAppName;
    }
    if (m_pwLoop) {
        pw_thread_loop_lock(m_pwLoop);
        attachPipeWireTargetIfMatched();
        pw_thread_loop_unlock(m_pwLoop);
    }
}

bool PulsePipeWireAudioBackend::startPulseDesktop(const QString& deviceId, QString* errOut) {
    QString sourceName = deviceId;
    if (sourceName.isEmpty() || sourceName == "default") {
        const auto devs = enumerateDesktopDevices();
        if (!devs.isEmpty()) {
            sourceName = devs.first().id;
        }
    }
    if (sourceName.isEmpty()) {
        if (errOut) *errOut = tr("No desktop audio monitor source found.");
        return false;
    }

    m_paTargetSource = sourceName;
    m_paReady = false;

    m_paLoop = pa_threaded_mainloop_new();
    if (!m_paLoop) {
        if (errOut) *errOut = tr("Failed to create PulseAudio mainloop.");
        return false;
    }

    pa_mainloop_api* api = pa_threaded_mainloop_get_api(m_paLoop);
    m_paCtx = pa_context_new(api, "HetaRecord-DesktopAudio");
    if (!m_paCtx) {
        stopPulseDesktop();
        if (errOut) *errOut = tr("Failed to create PulseAudio context.");
        return false;
    }

    pa_context_set_state_callback(m_paCtx, paContextStateCb, this);
    if (pa_context_connect(m_paCtx, nullptr, PA_CONTEXT_NOFLAGS, nullptr) < 0) {
        stopPulseDesktop();
        if (errOut) *errOut = tr("Failed to connect to PulseAudio server.");
        return false;
    }

    pa_threaded_mainloop_lock(m_paLoop);
    if (pa_threaded_mainloop_start(m_paLoop) < 0) {
        pa_threaded_mainloop_unlock(m_paLoop);
        stopPulseDesktop();
        if (errOut) *errOut = tr("Failed to start PulseAudio thread.");
        return false;
    }

    for (int i = 0; i < 100 && !m_paReady; ++i) {
        const pa_context_state_t st = pa_context_get_state(m_paCtx);
        if (st == PA_CONTEXT_FAILED || st == PA_CONTEXT_TERMINATED) break;
        pa_threaded_mainloop_wait(m_paLoop);
    }

    if (!m_paReady) {
        pa_threaded_mainloop_unlock(m_paLoop);
        stopPulseDesktop();
        if (errOut) *errOut = tr("PulseAudio connection timed out.");
        return false;
    }

    pa_sample_spec spec{};
    spec.format = PA_SAMPLE_FLOAT32LE;
    spec.rate = AudioMixer::kSampleRate;
    spec.channels = AudioMixer::kChannels;

    m_paStream = pa_stream_new(m_paCtx, "HetaRecord-DesktopMonitor", &spec, nullptr);
    if (!m_paStream) {
        pa_threaded_mainloop_unlock(m_paLoop);
        stopPulseDesktop();
        if (errOut) *errOut = tr("Failed to create PulseAudio capture stream.");
        return false;
    }

    pa_stream_set_read_callback(m_paStream, paStreamReadCb, this);

    pa_buffer_attr attr{};
    attr.maxlength = static_cast<uint32_t>(-1);
    attr.fragsize = 960 * AudioMixer::kChannels * sizeof(float); // ~20ms chunks

    if (pa_stream_connect_record(m_paStream, m_paTargetSource.toUtf8().constData(), &attr,
                                 static_cast<pa_stream_flags_t>(PA_STREAM_ADJUST_LATENCY)) < 0) {
        pa_threaded_mainloop_unlock(m_paLoop);
        stopPulseDesktop();
        if (errOut) *errOut = tr("Failed to attach desktop audio monitor: %1").arg(m_paTargetSource);
        return false;
    }

    pa_threaded_mainloop_unlock(m_paLoop);
    HETA_LOG_INFO("Audio", QString("Desktop monitor capture started on %1").arg(m_paTargetSource));
    return true;
}

void PulsePipeWireAudioBackend::stopPulseDesktop() {
    if (m_paLoop) {
        pa_threaded_mainloop_lock(m_paLoop);
        if (m_paStream) {
            pa_stream_disconnect(m_paStream);
            pa_stream_unref(m_paStream);
            m_paStream = nullptr;
        }
        if (m_paCtx) {
            pa_context_disconnect(m_paCtx);
            pa_context_unref(m_paCtx);
            m_paCtx = nullptr;
        }
        pa_threaded_mainloop_unlock(m_paLoop);
        pa_threaded_mainloop_stop(m_paLoop);
        pa_threaded_mainloop_free(m_paLoop);
        m_paLoop = nullptr;
    }
    m_paReady = false;
}

void PulsePipeWireAudioBackend::onPaContextState() {
    if (!m_paCtx || !m_paLoop) return;
    const pa_context_state_t st = pa_context_get_state(m_paCtx);
    if (st == PA_CONTEXT_READY) {
        m_paReady = true;
    }
    pa_threaded_mainloop_signal(m_paLoop, 0);
}

void PulsePipeWireAudioBackend::onPaStreamRead() {
    if (!m_paStream) return;
    const void* data = nullptr;
    size_t nbytes = 0;
    while (pa_stream_peek(m_paStream, &data, &nbytes) == 0 && nbytes > 0) {
        if (data) {
            const size_t frames = nbytes / (sizeof(float) * AudioMixer::kChannels);
            m_mixer.pushDesktopSamples(static_cast<const float*>(data), frames);
        }
        pa_stream_drop(m_paStream);
    }
}

bool PulsePipeWireAudioBackend::startPipeWireWindowAudio(quint64 pid, const QString& appName, QString* warnOut) {
    m_pwLoop = pw_thread_loop_new("heta-pw-audio", nullptr);
    if (!m_pwLoop) {
        if (warnOut) *warnOut = tr("Per-window audio disabled: PipeWire loop creation failed.");
        return false;
    }

    pw_thread_loop_lock(m_pwLoop);
    m_pwCtx = pw_context_new(pw_thread_loop_get_loop(m_pwLoop), nullptr, 0);
    if (!m_pwCtx) {
        pw_thread_loop_unlock(m_pwLoop);
        stopPipeWireWindowAudio();
        if (warnOut) *warnOut = tr("Per-window audio unavailable: PipeWire context failed.");
        return false;
    }

    m_pwCore = pw_context_connect(m_pwCtx, nullptr, 0);
    if (!m_pwCore) {
        pw_thread_loop_unlock(m_pwLoop);
        stopPipeWireWindowAudio();
        if (warnOut) *warnOut = tr("Per-window audio unavailable: PipeWire daemon is not running.");
        return false;
    }

    m_pwRegistry = pw_core_get_registry(m_pwCore, PW_VERSION_REGISTRY, 0);
    m_pwRegHook = new spa_hook{};
    pw_registry_add_listener(m_pwRegistry, m_pwRegHook, &kPwRegEvents, this);

    pw_thread_loop_unlock(m_pwLoop);

    if (pw_thread_loop_start(m_pwLoop) < 0) {
        stopPipeWireWindowAudio();
        if (warnOut) *warnOut = tr("Failed to start PipeWire audio capture thread.");
        return false;
    }

    Q_UNUSED(pid);
    Q_UNUSED(appName);
    return true;
}

void PulsePipeWireAudioBackend::disconnectPipeWireStream() {
    if (m_pwStream) {
        pw_stream_destroy(m_pwStream);
        m_pwStream = nullptr;
    }
    if (m_pwStreamHook) {
        delete m_pwStreamHook;
        m_pwStreamHook = nullptr;
    }
}

void PulsePipeWireAudioBackend::connectStreamToTargetSerial(const QString& targetSerial) {
    if (!m_pwCore || targetSerial.isEmpty()) return;
    disconnectPipeWireStream();

    const QByteArray serialUtf8 = targetSerial.toUtf8();
    m_pwStream = pw_stream_new(
        m_pwCore, "HetaRecord-AppAudio",
        pw_properties_new(
            PW_KEY_MEDIA_TYPE, "Audio",
            PW_KEY_MEDIA_CATEGORY, "Capture",
            PW_KEY_MEDIA_ROLE, "Screen",
            PW_KEY_NODE_NAME, "HetaRecord-AppAudio",
            PW_KEY_TARGET_OBJECT, serialUtf8.constData(),
            PW_KEY_STREAM_CAPTURE_SINK, "false",
            nullptr));

    if (!m_pwStream) {
        HETA_LOG_WARN("Audio", QStringLiteral("Failed to allocate PipeWire app capture stream."));
        return;
    }

    m_pwStreamHook = new spa_hook{};
    pw_stream_add_listener(m_pwStream, m_pwStreamHook, &kPwAudioStreamEvents, this);

    uint8_t buffer[512];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buffer, sizeof(buffer));
    struct spa_audio_info_raw audioInfo{};
    audioInfo.format = SPA_AUDIO_FORMAT_F32;
    audioInfo.rate = AudioMixer::kSampleRate;
    audioInfo.channels = AudioMixer::kChannels;
    audioInfo.position[0] = SPA_AUDIO_CHANNEL_FL;
    audioInfo.position[1] = SPA_AUDIO_CHANNEL_FR;
    const struct spa_pod* params[1];
    params[0] = spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &audioInfo);

    const int res = pw_stream_connect(
        m_pwStream,
        PW_DIRECTION_INPUT,
        PW_ID_ANY,
        static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS),
        params, 1);

    if (res < 0) {
        HETA_LOG_WARN("Audio", QString("Failed to connect PipeWire app stream to serial %1").arg(targetSerial));
        disconnectPipeWireStream();
    } else {
        m_connectedTargetSerial = targetSerial;
        HETA_LOG_INFO("Audio", QString("PipeWire window audio attached to node serial %1").arg(targetSerial));
    }
}

void PulsePipeWireAudioBackend::clearPwNodeBindings() {
    for (auto& kv : m_pwNodeBindings) {
        if (kv.second) {
            spa_hook_remove(&kv.second->hook);
            if (kv.second->proxy) {
                pw_proxy_destroy(kv.second->proxy);
            }
        }
    }
    m_pwNodeBindings.clear();
}

void PulsePipeWireAudioBackend::stopPipeWireWindowAudio() {
    if (m_pwLoop) {
        pw_thread_loop_stop(m_pwLoop);
    }
    clearPwNodeBindings();
    {
        QMutexLocker locker(&m_pwMetaMutex);
        m_pwNodes.clear();
        m_connectedTargetSerial.clear();
        m_windowStreamMatched = false;
    }
    disconnectPipeWireStream();
    if (m_pwRegistry) {
        pw_proxy_destroy(reinterpret_cast<pw_proxy*>(m_pwRegistry));
        m_pwRegistry = nullptr;
    }
    if (m_pwRegHook) {
        delete m_pwRegHook;
        m_pwRegHook = nullptr;
    }
    if (m_pwCore) {
        pw_core_disconnect(m_pwCore);
        m_pwCore = nullptr;
    }
    if (m_pwCtx) {
        pw_context_destroy(m_pwCtx);
        m_pwCtx = nullptr;
    }
    if (m_pwLoop) {
        pw_thread_loop_destroy(m_pwLoop);
        m_pwLoop = nullptr;
    }
}

void PulsePipeWireAudioBackend::onPwStreamStateChanged(int /*state*/) {
}

void PulsePipeWireAudioBackend::onPwGlobalAdded(uint32_t id, const char* type, const struct spa_dict* props) {
    if (!type || !props) return;
    if (std::strcmp(type, PW_TYPE_INTERFACE_Node) != 0) return;

    const char* mediaClass = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
    if (!mediaClass || std::strcmp(mediaClass, "Stream/Output/Audio") != 0) return;

    PwNodeEntry entry;
    entry.id = id;
    entry.serial = QString::number(id);
    entry.mediaClass = QString::fromUtf8(mediaClass);
    updateNodeEntryFromDict(this, props, entry.serial, entry.pid, entry.appName, entry.nodeName, entry.binary);

    {
        QMutexLocker locker(&m_pwMetaMutex);
        m_pwNodes[id] = entry;
    }

    // Bind the node proxy so we also receive full pw_node_info props
    // (application.process.id & application.process.binary are omitted from registry global props).
    if (m_pwRegistry && m_pwNodeBindings.find(id) == m_pwNodeBindings.end()) {
        void* bound = pw_registry_bind(m_pwRegistry, id, type, PW_VERSION_NODE, 0);
        if (bound) {
            auto binding = std::make_unique<PwNodeBinding>();
            binding->hookData.self = this;
            binding->hookData.id = id;
            binding->proxy = static_cast<pw_proxy*>(bound);
            pw_node_add_listener(static_cast<struct pw_node*>(bound),
                                 &binding->hook,
                                 &kPwNodeEvents,
                                 &binding->hookData);
            m_pwNodeBindings[id] = std::move(binding);
        }
    }

    attachPipeWireTargetIfMatched();
}

void PulsePipeWireAudioBackend::onPwNodeInfo(uint32_t id, const struct spa_dict* props) {
    if (!props) return;
    bool updated = false;
    {
        QMutexLocker locker(&m_pwMetaMutex);
        auto it = m_pwNodes.find(id);
        if (it != m_pwNodes.end()) {
            updateNodeEntryFromDict(this, props,
                                    it->second.serial,
                                    it->second.pid,
                                    it->second.appName,
                                    it->second.nodeName,
                                    it->second.binary);
            updated = true;
        }
    }
    if (updated) {
        attachPipeWireTargetIfMatched();
    }
}

void PulsePipeWireAudioBackend::onPwGlobalRemoved(uint32_t id) {
    auto bindIt = m_pwNodeBindings.find(id);
    if (bindIt != m_pwNodeBindings.end()) {
        if (bindIt->second) {
            spa_hook_remove(&bindIt->second->hook);
            if (bindIt->second->proxy) {
                pw_proxy_destroy(bindIt->second->proxy);
            }
        }
        m_pwNodeBindings.erase(bindIt);
    }

    bool removedActive = false;
    {
        QMutexLocker locker(&m_pwMetaMutex);
        auto it = m_pwNodes.find(id);
        if (it != m_pwNodes.end()) {
            if (!m_connectedTargetSerial.isEmpty() && it->second.serial == m_connectedTargetSerial) {
                removedActive = true;
                m_connectedTargetSerial.clear();
            }
            m_pwNodes.erase(it);
        }
    }
    if (removedActive) {
        disconnectPipeWireStream();
        attachPipeWireTargetIfMatched();
    }
}

void PulsePipeWireAudioBackend::attachPipeWireTargetIfMatched() {
    if (!m_pwCore) return;

    QString targetSerialToConnect;
    bool matchedNow = false;
    bool statusChanged = false;

    {
        QMutexLocker locker(&m_pwMetaMutex);
        const QString cleanTargetApp = m_targetAppName.trimmed();
        for (const auto& kv : m_pwNodes) {
            const auto& n = kv.second;
            bool match = false;
            if (m_targetPid > 0 && isDescendantOrSamePid(n.pid, m_targetPid)) {
                match = true;
            } else if (!cleanTargetApp.isEmpty()) {
                if (!n.appName.isEmpty() && cleanTargetApp.contains(n.appName, Qt::CaseInsensitive)) {
                    match = true;
                } else if (!n.nodeName.isEmpty() && cleanTargetApp.contains(n.nodeName, Qt::CaseInsensitive)) {
                    match = true;
                } else if (!n.binary.isEmpty() && cleanTargetApp.contains(QFileInfo(n.binary).baseName(), Qt::CaseInsensitive)) {
                    match = true;
                }
            }
            if (match) {
                matchedNow = true;
                if (m_connectedTargetSerial != n.serial) {
                    targetSerialToConnect = n.serial;
                }
                break;
            }
        }
        statusChanged = (matchedNow != m_windowStreamMatched);
        m_windowStreamMatched = matchedNow;
    }

    if (!targetSerialToConnect.isEmpty()) {
        connectStreamToTargetSerial(targetSerialToConnect);
    }

    if (m_mixer.windowEnabled() && (statusChanged || !targetSerialToConnect.isEmpty())) {
        emit windowStatusChanged(
            matchedNow ? tr("Window audio active (PipeWire)") : tr("Waiting for app audio stream..."),
            matchedNow);
    }
}

void PulsePipeWireAudioBackend::onPwStreamProcess() {
    if (!m_pwStream) return;
    struct pw_buffer* b = pw_stream_dequeue_buffer(m_pwStream);
    if (!b) return;

    struct spa_buffer* buf = b->buffer;
    if (buf && buf->n_datas > 0 && buf->datas[0].data && buf->datas[0].chunk && buf->datas[0].chunk->size > 0) {
        const uint8_t* raw = static_cast<const uint8_t*>(buf->datas[0].data) + buf->datas[0].chunk->offset;
        const float* samples = reinterpret_cast<const float*>(raw);
        const size_t frames = buf->datas[0].chunk->size / (sizeof(float) * AudioMixer::kChannels);
        if (frames > 0) {
            m_mixer.pushWindowSamples(samples, frames);
        }
    }

    pw_stream_queue_buffer(m_pwStream, b);
}

void PulsePipeWireAudioBackend::mixerLoop() {
    constexpr size_t kChunkFrames = 960; // 20 ms at 48kHz
    auto nextTick = std::chrono::steady_clock::now();
    int meterTick = 0;

    while (!m_stopRequested.load()) {
        nextTick += std::chrono::milliseconds(20);

        float dRms = 0.0f, dPeak = 0.0f, wRms = 0.0f, wPeak = 0.0f;
        AudioChunk chunk = m_mixer.mixFrames(kChunkFrames, nowNs(), dRms, dPeak, wRms, wPeak);
        emit mixedAudioReady(chunk);

        if (++meterTick % 3 == 0) { // ~60 ms UI meter updates (lightweight)
            emit desktopLevelChanged(dRms, dPeak);
            emit windowLevelChanged(wRms, wPeak);
        }

        const auto now = std::chrono::steady_clock::now();
        if (nextTick > now) {
            std::this_thread::sleep_until(nextTick);
        } else {
            nextTick = now;
        }
    }
}
