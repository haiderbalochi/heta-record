#pragma once

#include "capture/ICaptureBackend.h"
#include <atomic>
#include <thread>

class X11CaptureBackend : public ICaptureBackend {
    Q_OBJECT
public:
    explicit X11CaptureBackend(QObject* parent = nullptr);
    ~X11CaptureBackend() override;

    QString backendName() const override { return QStringLiteral("Linux X11 (XShm + XComposite + XRandR)"); }
    QString sessionSummary() const override;

    QList<CaptureSourceInfo> enumerateWindows(bool includeThumbnails = true) override;
    QList<CaptureSourceInfo> enumerateDisplays() override;
    QPixmap capturePreviewSnapshot(const CaptureSourceInfo& source) override;

    bool startCapture(const CaptureSourceInfo& source, int targetFps, QString* errorOut) override;
    void stopCapture() override;
    bool isCapturing() const override { return m_capturing.load(); }
    CaptureSourceInfo activeSource() const override { return m_activeSource; }

private:
    void captureLoop(CaptureSourceInfo source, int targetFps);

    std::atomic<bool> m_capturing{false};
    std::atomic<bool> m_stopRequested{false};
    CaptureSourceInfo m_activeSource;
    std::thread m_thread;
};
