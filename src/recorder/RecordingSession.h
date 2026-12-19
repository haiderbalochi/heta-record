#pragma once

#include "audio/IAudioBackend.h"
#include "capture/ICaptureBackend.h"
#include "encoder/FFmpegEncoder.h"
#include "utilities/CaptureDiagnostics.h"
#include <QObject>
#include <QString>
#include <atomic>
#include <memory>

enum class RecordingState {
    Idle,
    Recording,
    Paused
};

struct RecordingSessionConfig {
    CaptureSourceInfo source;
    int resolutionHeight = 480;
    int fps = 30;
    QString format = QStringLiteral("mp4");
    bool desktopAudioEnabled = true;
    bool windowAudioEnabled = false;
    int desktopVolume = 100;
    int windowVolume = 100;
    QString desktopAudioDeviceId = QStringLiteral("default");
    QString encoderPreference = QStringLiteral("auto");
    QString encoderPreset = QStringLiteral("ultrafast");
    int crf = 21;
    int bitrateKbps = 0;
    bool allowHardwareEncoding = false;
    int frameBufferDepth = 4;
};

class RecordingSession : public QObject {
    Q_OBJECT
public:
    explicit RecordingSession(ICaptureBackend* capture, IAudioBackend* audio, QObject* parent = nullptr);
    ~RecordingSession() override;

    RecordingState state() const { return m_state.load(); }
    QString currentOutputPath() const { return m_outputPath; }
    QSize currentOutputSize() const { return m_outputSize; }
    QString lastDiagnosticReportPath() const { return m_lastDiagPath; }
    CaptureDiagnostics* diagnostics() const { return m_diagnostics.get(); }

    bool start(const RecordingSessionConfig& config, QString* warningOut, QString* errorOut);
    void pause();
    void resume();
    void stop(const QString& reason = QString());

    void setDesktopAudioEnabled(bool enabled);
    void setWindowAudioEnabled(bool enabled);
    void setDesktopVolume(int percent);
    void setWindowVolume(int percent);

signals:
    void stateChanged(RecordingState state);
    void statsUpdated(const EncodingStats& stats);
    void previewFrameReady(const QImage& image);
    void captureMethodChanged(const QString& method);
    void sessionStopped(const QString& outputPath, bool unexpected, const QString& message);
    void sessionError(const QString& error);

private:
    ICaptureBackend* m_capture = nullptr;
    IAudioBackend* m_audio = nullptr;
    std::unique_ptr<FFmpegEncoder> m_encoder;
    std::unique_ptr<CaptureDiagnostics> m_diagnostics;

    std::atomic<RecordingState> m_state{RecordingState::Idle};
    QString m_outputPath;
    QString m_lastDiagPath;
    QSize m_outputSize;
    std::atomic<qint64> m_lastPreviewEmitMs{0};
};
