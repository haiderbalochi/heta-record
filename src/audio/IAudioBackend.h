#pragma once

#include "audio/AudioTypes.h"
#include <QList>
#include <QObject>
#include <QString>

class IAudioBackend : public QObject {
    Q_OBJECT
public:
    explicit IAudioBackend(QObject* parent = nullptr) : QObject(parent) {}
    ~IAudioBackend() override = default;

    virtual QString backendName() const = 0;
    virtual AudioCapabilities queryCapabilities(quint64 targetProcessId, const QString& targetAppName) const = 0;
    virtual QList<AudioDeviceInfo> enumerateDesktopDevices() const = 0;

    virtual bool start(bool enableDesktop,
                       bool enableWindow,
                       const QString& desktopDeviceId,
                       quint64 targetProcessId,
                       const QString& targetAppName,
                       QString* warningOut) = 0;
    virtual void stop() = 0;
    virtual bool isRunning() const = 0;

    virtual void setDesktopEnabled(bool enabled) = 0;
    virtual void setWindowEnabled(bool enabled) = 0;
    virtual void setDesktopGain(float linearGain) = 0;
    virtual void setWindowGain(float linearGain) = 0;

    // Optional live retargeting if window/app changes
    virtual void updateTargetWindow(quint64 targetProcessId, const QString& targetAppName) = 0;

signals:
    void mixedAudioReady(const AudioChunk& chunk);
    void desktopLevelChanged(float rmsNormalized, float peakNormalized);
    void windowLevelChanged(float rmsNormalized, float peakNormalized);
    void desktopStatusChanged(const QString& status, bool active);
    void windowStatusChanged(const QString& status, bool active);
    void audioError(const QString& message);
};
