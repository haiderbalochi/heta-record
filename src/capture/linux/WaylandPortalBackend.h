#pragma once

#include "capture/ICaptureBackend.h"
#include <QDBusObjectPath>
#include <QVariantMap>
#include <atomic>

struct pw_thread_loop;
struct pw_context;
struct pw_core;
struct pw_stream;
struct spa_hook;

class WaylandPortalBackend : public ICaptureBackend {
    Q_OBJECT
public:
    explicit WaylandPortalBackend(QObject* parent = nullptr);
    ~WaylandPortalBackend() override;

    QString backendName() const override { return QStringLiteral("Linux Wayland (XDG Desktop Portal + PipeWire)"); }
    QString sessionSummary() const override;
    bool supportsInteractiveWindowSelection() const override { return false; }

    QList<CaptureSourceInfo> enumerateWindows(bool includeThumbnails = true) override;
    QList<CaptureSourceInfo> enumerateDisplays() override;
    QPixmap capturePreviewSnapshot(const CaptureSourceInfo& source) override;

    bool startCapture(const CaptureSourceInfo& source, int targetFps, QString* errorOut) override;
    void stopCapture() override;
    bool isCapturing() const override { return m_capturing.load(); }
    CaptureSourceInfo activeSource() const override { return m_activeSource; }

    // Interactive Wayland portal prompt (sourceTypes: 1 = Monitor, 2 = Window)
    CaptureSourceInfo promptPortalSource(quint32 sourceTypeMask, QString* errorOut);

    // Internal callbacks from PipeWire thread
    void handlePipeWireStreamParamChanged(uint32_t id, const struct spa_pod* param);
    void handlePipeWireProcess();

private slots:
    void onPortalResponse(uint code, const QVariantMap& results);

private:
    bool runPortalRequest(const QString& method, const QVariantList& args, QVariantMap& outResults, QString* errorOut);
    bool startPipeWireStream(int pipewireFd, uint32_t nodeId, int targetFps, QString* errorOut);

    bool m_portalGotResponse = false;
    uint m_portalResponseCode = 99;
    QVariantMap m_portalResults;
    QString m_activeRequestPath;

    std::atomic<bool> m_capturing{false};
    CaptureSourceInfo m_activeSource;

    QString m_sessionHandle;
    uint32_t m_portalNodeId = 0;
    int m_portalFd = -1;
    int m_videoWidth = 0;
    int m_videoHeight = 0;
    uint32_t m_videoFormat = 0;

    pw_thread_loop* m_pwLoop = nullptr;
    pw_context* m_pwContext = nullptr;
    pw_core* m_pwCore = nullptr;
    pw_stream* m_pwStream = nullptr;
    spa_hook* m_streamListener = nullptr;
};
