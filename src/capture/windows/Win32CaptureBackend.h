#pragma once

#include "capture/ICaptureBackend.h"
#include <atomic>
#include <thread>

class Win32CaptureBackend : public ICaptureBackend {
    Q_OBJECT
public:
    explicit Win32CaptureBackend(QObject* parent = nullptr);
    ~Win32CaptureBackend() override;

    QString backendName() const override { return QStringLiteral("Windows Native (DXGI / GDI / PrintWindow)"); }
    QString sessionSummary() const override { return QStringLiteral("Windows Desktop Window Manager (Win32 + DXGI)"); }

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
