#pragma once

#include <QImage>
#include <QMutex>
#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>

struct SessionDiagnosticReport {
    QString timestamp;
    QString selectedSourceId;
    QString selectedSourceName;
    QString sourceType;
    QString captureBackend;
    QString captureMethod;
    QSize sourceDimensions;
    QSize actualFrameDimensions;
    QString framePixelFormat;
    int requestedFps = 30;
    double actualCaptureFps = 0.0;
    double actualEncodedFps = 0.0;
    quint64 encodedFrames = 0;
    quint64 droppedFrames = 0;
    double encodingSpeed = 0.0;
    double cpuUsagePercent = 0.0;
    QString encoderStatus;
    QString audioStatus;
    bool firstFrameChecked = false;
    bool firstFrameNonBlack = false;
    QString diagnosticPngPath;
    QStringList errorsAndWarnings;
    QString outputPath;
};

class CaptureDiagnostics : public QObject {
    Q_OBJECT
public:
    explicit CaptureDiagnostics(QObject* parent = nullptr);

    void beginSession(const QString& sourceId,
                      const QString& sourceName,
                      const QString& sourceType,
                      const QString& backendName,
                      const QSize& sourceSize,
                      int requestedFps,
                      const QString& encoderStatus,
                      const QString& audioStatus,
                      const QString& outputPath,
                      bool saveRawDiagnosticPng);

    void setCaptureMethod(const QString& method);
    void recordCapturedFrame(const QImage& frame);
    void updatePerformance(double captureFps,
                           double encodedFps,
                           quint64 encodedFrames,
                           quint64 droppedFrames,
                           double encodingSpeed,
                           double cpuPercent,
                           const QString& encoderName);
    void updateAudioStatus(const QString& status);
    void addWarningOrError(const QString& msg);
    QString finalizeAndSave();

    SessionDiagnosticReport snapshot() const;
    static QString diagnosticsDirectory();

signals:
    void reportUpdated(const SessionDiagnosticReport& report);

private:
    mutable QMutex m_mutex;
    SessionDiagnosticReport m_report;
    bool m_savePng = false;
    bool m_active = false;
};
