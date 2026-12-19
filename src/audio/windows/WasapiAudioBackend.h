#pragma once

#include "audio/AudioMixer.h"
#include "audio/IAudioBackend.h"
#include <atomic>
#include <thread>

class WasapiAudioBackend : public IAudioBackend {
    Q_OBJECT
public:
    explicit WasapiAudioBackend(QObject* parent = nullptr);
    ~WasapiAudioBackend() override;

    QString backendName() const override { return QStringLiteral("Windows WASAPI Loopback"); }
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

private:
    static bool supportsProcessLoopback();
    void desktopCaptureLoop(QString deviceId);
    void processCaptureLoop(quint64 targetPid);
    void mixerLoop();

    AudioMixer m_mixer;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_stopRequested{false};
    std::thread m_desktopThread;
    std::thread m_processThread;
    std::thread m_mixerThread;
    quint64 m_targetPid = 0;
};
