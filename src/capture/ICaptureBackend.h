#pragma once

#include "capture/CaptureTypes.h"
#include <QList>
#include <QObject>
#include <QString>

class ICaptureBackend : public QObject {
    Q_OBJECT
public:
    explicit ICaptureBackend(QObject* parent = nullptr) : QObject(parent) {}
    ~ICaptureBackend() override = default;

    virtual QString backendName() const = 0;
    virtual QString sessionSummary() const = 0;
    virtual bool supportsInteractiveWindowSelection() const { return true; }

    virtual QList<CaptureSourceInfo> enumerateWindows(bool includeThumbnails = true) = 0;
    virtual QList<CaptureSourceInfo> enumerateDisplays() = 0;
    virtual QPixmap capturePreviewSnapshot(const CaptureSourceInfo& source) = 0;

    virtual bool startCapture(const CaptureSourceInfo& source, int targetFps, QString* errorOut) = 0;
    virtual void stopCapture() = 0;
    virtual bool isCapturing() const = 0;
    virtual CaptureSourceInfo activeSource() const = 0;

signals:
    void frameCaptured(const VideoFrame& frame);
    void sourceStateChanged(const QString& statusMessage, bool minimized, bool closed);
    void captureMethodChanged(const QString& methodName);
    void captureFpsUpdated(double actualCaptureFps);
    void captureError(const QString& error);
};
