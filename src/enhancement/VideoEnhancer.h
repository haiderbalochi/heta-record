#pragma once

#include <QObject>
#include <QString>
#include <atomic>
#include <thread>

enum class EnhanceTargetResolution {
    KeepOriginal = 0,
    HD720p = 720,
    FullHD1080p = 1080
};

struct EnhanceOptions {
    QString inputPath;
    QString outputPath;
    EnhanceTargetResolution targetResolution = EnhanceTargetResolution::HD720p;
    bool mildSharpening = true;
    bool lightweightDenoise = false;
    QString preset = QStringLiteral("veryfast");
    int crf = 20;
};

class VideoEnhancer : public QObject {
    Q_OBJECT
public:
    explicit VideoEnhancer(QObject* parent = nullptr);
    ~VideoEnhancer() override;

    bool start(const EnhanceOptions& options);
    void cancel();
    bool isRunning() const { return m_running.load(); }

signals:
    void progressChanged(int percent, const QString& statusText);
    void finished(bool success, const QString& outputPath, const QString& errorMessage);

private:
    void workerLoop(EnhanceOptions opts);

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cancelRequested{false};
    std::thread m_thread;
};
