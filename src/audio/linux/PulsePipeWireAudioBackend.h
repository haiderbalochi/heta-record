#pragma once

#include "audio/AudioMixer.h"
#include "audio/IAudioBackend.h"

#include <QMutex>
#include <QSet>
#include <QVector>
#include <atomic>
#include <map>
#include <memory>
#include <thread>

struct pa_threaded_mainloop;
struct pa_context;
struct pa_stream;

struct pw_thread_loop;
struct pw_context;
struct pw_core;
struct pw_registry;
struct pw_stream;
struct pw_proxy;
struct spa_hook;

class PulsePipeWireAudioBackend : public IAudioBackend {
    Q_OBJECT
public:
    explicit PulsePipeWireAudioBackend(QObject* parent = nullptr);
    ~PulsePipeWireAudioBackend() override;

    QString backendName() const override { return QStringLiteral("Linux PulseAudio + PipeWire"); }
    AudioCapabilities queryCapabilities(quint64 targetProcessId, const QString& targetAppName) const override;
    QList<AudioDeviceInfo> enumerateDesktopDevices() const override;

    bool start(bool enableDesktop,
               bool enableWindow,
               const QString& desktopDeviceId,
               quint64 targetProcessId,
               const QString& targetAppName,
               QString* warningOut) override;
    void stop() override;
    bool isRunning() const override { return m_running.load(); }

    void setDesktopEnabled(bool enabled) override;
    void setWindowEnabled(bool enabled) override;
    void setDesktopGain(float linearGain) override;
    void setWindowGain(float linearGain) override;
    void updateTargetWindow(quint64 targetProcessId, const QString& targetAppName) override;

    // PipeWire callbacks (public for C trampolines)
    void onPwGlobalAdded(uint32_t id, const char* type, const struct spa_dict* props);
    void onPwNodeInfo(uint32_t id, const struct spa_dict* props);
    void onPwGlobalRemoved(uint32_t id);
    void onPwStreamProcess();
    void onPwStreamStateChanged(int state);

    struct PwNodeBinding;

    // PulseAudio callbacks
    void onPaContextState();
    void onPaStreamRead();

private:
    bool startPulseDesktop(const QString& deviceId, QString* errOut);
    void stopPulseDesktop();

    bool startPipeWireWindowAudio(quint64 pid, const QString& appName, QString* warnOut);
    void stopPipeWireWindowAudio();
    void clearPwNodeBindings();
    void attachPipeWireTargetIfMatched();
    void connectStreamToTargetSerial(const QString& targetSerial);
    void disconnectPipeWireStream();
    void mixerLoop();

    static bool isPipeWireAvailable();

    AudioMixer m_mixer;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_stopRequested{false};
    std::thread m_mixerThread;

    // PulseAudio desktop capture
    pa_threaded_mainloop* m_paLoop = nullptr;
    pa_context* m_paCtx = nullptr;
    pa_stream* m_paStream = nullptr;
    QString m_paTargetSource;
    bool m_paReady = false;

    // PipeWire per-window capture
    struct PwNodeEntry {
        uint32_t id = 0;
        QString serial;
        quint64 pid = 0;
        QString appName;
        QString nodeName;
        QString binary;
        QString mediaClass;
    };

    pw_thread_loop* m_pwLoop = nullptr;
    pw_context* m_pwCtx = nullptr;
    pw_core* m_pwCore = nullptr;
    pw_registry* m_pwRegistry = nullptr;
    spa_hook* m_pwRegHook = nullptr;
    pw_stream* m_pwStream = nullptr;
    spa_hook* m_pwStreamHook = nullptr;

    QMutex m_pwMetaMutex;
    quint64 m_targetPid = 0;
    QString m_targetAppName;
    QString m_connectedTargetSerial;
    std::map<uint32_t, PwNodeEntry> m_pwNodes;
    std::map<uint32_t, std::unique_ptr<PwNodeBinding>> m_pwNodeBindings;
    bool m_windowStreamMatched = false;
};
