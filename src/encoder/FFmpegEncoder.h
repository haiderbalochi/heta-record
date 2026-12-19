#pragma once

#include "audio/AudioTypes.h"
#include "capture/CaptureTypes.h"
#include <QMutex>
#include <QObject>
#include <QString>
#include <QWaitCondition>
#include <atomic>
#include <deque>
#include <thread>

struct AVAudioFifo;
struct AVCodecContext;
struct AVFormatContext;
struct AVFrame;
struct AVPacket;
struct AVStream;
struct SwrContext;
struct SwsContext;

struct EncoderConfig {
    QString outputPath;
    int width = 854;
    int height = 480;
    int fps = 30;
    int crf = 21;
    int bitrateKbps = 0; // 0 = Auto (CRF for libx264, resolution/FPS-scaled bitrate for HW/CBR encoders)
    QString preset = QStringLiteral("ultrafast");
    QString encoderName = QStringLiteral("libx264");
    QString format = QStringLiteral("mp4");
    bool includeAudio = true;
    int audioSampleRate = 48000;
    int audioChannels = 2;
    int audioBitrate = 128000;
    int maxFrameQueue = 4;
};

struct EncodingStats {
    quint64 encodedFrames = 0;
    quint64 droppedFrames = 0;
    int requestedFps = 30;
    double captureFps = 0.0;
    double currentFps = 0.0;
    double encodingSpeed = 0.0;
    double cpuUsagePercent = 0.0;
    qint64 estimatedBytes = 0;
    qint64 elapsedMs = 0;
    QString activeEncoder;
};

class FFmpegEncoder : public QObject {
    Q_OBJECT
public:
    explicit FFmpegEncoder(QObject* parent = nullptr);
    ~FFmpegEncoder() override;

    bool start(const EncoderConfig& config, QString* errorOut);
    void stop();
    void setPaused(bool paused);
    bool isRunning() const { return m_running.load(); }
    bool isPaused() const { return m_paused.load(); }

    void pushVideoFrame(const VideoFrame& frame);
    void pushAudioChunk(const AudioChunk& chunk);
    void setCaptureFps(double fps) { m_captureFps.store(fps); }

    QString activeEncoderName() const { return m_activeEncoderName; }
    EncodingStats currentStats() const;

signals:
    void statsUpdated(const EncodingStats& stats);
    void encoderError(const QString& error);

private:
    void workerLoop();
    bool initMuxerAndCodecs(QString* errorOut);
    bool openVideoCodec(const QString& codecName, QString* errorOut);
    bool openAudioCodec(QString* errorOut);
    void cleanupFFmpeg();

    bool encodeVideoFrame(const VideoFrame& vf);
    bool encodeAudioSamples(const AudioChunk& chunk);
    bool flushAudioFifo(bool flushAll);
    bool drainEncoder(AVCodecContext* ctx, AVStream* stream);
    bool writeInterleavedPacket(AVPacket* pkt, AVCodecContext* ctx, AVStream* stream);

    EncoderConfig m_config;
    QString m_activeEncoderName;

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_stopRequested{false};
    std::atomic<bool> m_paused{false};

    qint64 m_startTimeNs = -1;
    qint64 m_pauseStartNs = -1;
    qint64 m_totalPausedNs = 0;

    mutable QMutex m_queueMutex;
    QWaitCondition m_queueCv;
    std::deque<VideoFrame> m_videoQueue;
    std::deque<AudioChunk> m_audioQueue;

    std::thread m_workerThread;

    // Stats
    std::atomic<quint64> m_encodedFrames{0};
    std::atomic<quint64> m_droppedFrames{0};
    std::atomic<qint64> m_estimatedBytes{0};
    std::atomic<qint64> m_elapsedMs{0};
    std::atomic<double> m_currentFps{0.0};
    std::atomic<double> m_captureFps{0.0};
    std::atomic<double> m_encodingSpeed{0.0};
    std::atomic<double> m_cpuPercent{0.0};

    // FFmpeg contexts (owned by worker thread after init)
    AVFormatContext* m_fmtCtx = nullptr;
    AVCodecContext* m_videoCtx = nullptr;
    AVCodecContext* m_audioCtx = nullptr;
    AVStream* m_videoStream = nullptr;
    AVStream* m_audioStream = nullptr;
    AVFrame* m_yuvFrame = nullptr;
    AVFrame* m_letterboxTempFrame = nullptr;
    AVFrame* m_audioFrame = nullptr;
    AVPacket* m_packet = nullptr;
    SwsContext* m_swsCtx = nullptr;
    int m_lastSrcW = 0;
    int m_lastSrcH = 0;
    int m_lastScaledW = 0;
    int m_lastScaledH = 0;
    int m_encPixFmt = 0; // AV_PIX_FMT_YUV420P default
    SwrContext* m_swrCtx = nullptr;
    AVAudioFifo* m_audioFifo = nullptr;

    qint64 m_lastVideoPts = -1;
    qint64 m_audioSamplesWritten = 0;
};
