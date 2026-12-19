#include "encoder/FFmpegEncoder.h"
#include "utilities/FormatUtils.h"
#include "utilities/Logger.h"

#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>

#ifdef HETA_PLATFORM_LINUX
#include <sys/resource.h>
#include <unistd.h>
#elif defined(HETA_PLATFORM_WINDOWS)
#include <windows.h>
#endif

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace {

constexpr int kVideoTimeBaseDen = 15360;

QString ffError(int errnum) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(errnum, buf, sizeof(buf));
    return QString::fromUtf8(buf);
}

qint64 steadyNowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

qint64 processCpuTimeUs() {
#ifdef HETA_PLATFORM_LINUX
    struct rusage ru{};
    if (getrusage(RUSAGE_SELF, &ru) == 0) {
        const qint64 usr = static_cast<qint64>(ru.ru_utime.tv_sec) * 1000000LL + ru.ru_utime.tv_usec;
        const qint64 sys = static_cast<qint64>(ru.ru_stime.tv_sec) * 1000000LL + ru.ru_stime.tv_usec;
        return usr + sys;
    }
    return 0;
#elif defined(HETA_PLATFORM_WINDOWS)
    FILETIME ct{}, et{}, kt{}, ut{};
    if (GetProcessTimes(GetCurrentProcess(), &ct, &et, &kt, &ut)) {
        ULARGE_INTEGER k{}, u{};
        k.LowPart = kt.dwLowDateTime;
        k.HighPart = kt.dwHighDateTime;
        u.LowPart = ut.dwLowDateTime;
        u.HighPart = ut.dwHighDateTime;
        return static_cast<qint64>((k.QuadPart + u.QuadPart) / 10ULL);
    }
    return 0;
#else
    return 0;
#endif
}

int cpuCoreCount() {
#ifdef HETA_PLATFORM_LINUX
    const long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? static_cast<int>(n) : 1;
#elif defined(HETA_PLATFORM_WINDOWS)
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    return si.dwNumberOfProcessors > 0 ? static_cast<int>(si.dwNumberOfProcessors) : 1;
#else
    return 1;
#endif
}

void fillBlackFrame(AVFrame* frame) {
    if (!frame) return;
    for (int y = 0; y < frame->height; ++y) {
        std::memset(frame->data[0] + y * frame->linesize[0], 16, static_cast<size_t>(frame->width));
    }
    const int cw = frame->width / 2;
    const int ch = frame->height / 2;
    if (frame->format == AV_PIX_FMT_NV12) {
        for (int y = 0; y < ch; ++y) {
            std::memset(frame->data[1] + y * frame->linesize[1], 128, static_cast<size_t>(frame->width));
        }
    } else {
        for (int y = 0; y < ch; ++y) {
            std::memset(frame->data[1] + y * frame->linesize[1], 128, static_cast<size_t>(cw));
            std::memset(frame->data[2] + y * frame->linesize[2], 128, static_cast<size_t>(cw));
        }
    }
}

} // namespace

FFmpegEncoder::FFmpegEncoder(QObject* parent) : QObject(parent) {}

FFmpegEncoder::~FFmpegEncoder() {
    stop();
}

bool FFmpegEncoder::start(const EncoderConfig& config, QString* errorOut) {
    if (m_running.load()) {
        if (errorOut) *errorOut = QStringLiteral("Encoder is already running.");
        return false;
    }

    m_config = config;
    const QSize evenOut = FormatUtils::makeEvenSize(QSize(m_config.width, m_config.height));
    m_config.width = evenOut.width();
    m_config.height = evenOut.height();

    QFileInfo fi(m_config.outputPath);
    QDir().mkpath(fi.absolutePath());

    m_encodedFrames = 0;
    m_droppedFrames = 0;
    m_estimatedBytes = 0;
    m_elapsedMs = 0;
    m_currentFps = 0.0;
    m_captureFps = 0.0;
    m_encodingSpeed = 0.0;
    m_cpuPercent = 0.0;
    m_startTimeNs = -1;
    m_pauseStartNs = -1;
    m_totalPausedNs = 0;
    m_lastVideoPts = -1;
    m_audioSamplesWritten = 0;
    m_lastSrcW = 0;
    m_lastSrcH = 0;
    m_lastScaledW = 0;
    m_lastScaledH = 0;

    {
        QMutexLocker locker(&m_queueMutex);
        m_videoQueue.clear();
        m_audioQueue.clear();
    }

    if (!initMuxerAndCodecs(errorOut)) {
        cleanupFFmpeg();
        return false;
    }

    m_stopRequested = false;
    m_paused = false;
    m_running = true;
    m_workerThread = std::thread(&FFmpegEncoder::workerLoop, this);
    HETA_LOG_INFO("Encoder", QString("Started encoding %1x%2 @ %3 FPS using %4 (preset=%5 crf=%6) -> %7")
                                 .arg(m_config.width)
                                 .arg(m_config.height)
                                 .arg(m_config.fps)
                                 .arg(m_activeEncoderName, m_config.preset)
                                 .arg(m_config.crf)
                                 .arg(m_config.outputPath));
    return true;
}

void FFmpegEncoder::stop() {
    if (!m_running.load() && !m_workerThread.joinable()) {
        cleanupFFmpeg();
        return;
    }

    m_stopRequested = true;
    m_queueCv.wakeAll();
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
    m_running = false;
    m_paused = false;
    HETA_LOG_INFO("Encoder", QString("Stopped encoding. Frames=%1 Dropped=%2 Size=%3 bytes")
                                 .arg(m_encodedFrames.load())
                                 .arg(m_droppedFrames.load())
                                 .arg(m_estimatedBytes.load()));
}

void FFmpegEncoder::setPaused(bool paused) {
    if (!m_running.load()) return;
    bool expected = !paused;
    if (!m_paused.compare_exchange_strong(expected, paused)) {
        return;
    }
    const qint64 now = steadyNowNs();
    if (paused) {
        m_pauseStartNs = now;
    } else if (m_pauseStartNs > 0) {
        m_totalPausedNs += (now - m_pauseStartNs);
        m_pauseStartNs = -1;
    }
}

void FFmpegEncoder::pushVideoFrame(const VideoFrame& frame) {
    if (!m_running.load() || m_paused.load() || m_stopRequested.load()) {
        return;
    }
    if (frame.image.isNull()) return;

    QMutexLocker locker(&m_queueMutex);
    const size_t maxDepth = static_cast<size_t>(std::max(2, m_config.maxFrameQueue));
    if (m_videoQueue.size() >= maxDepth) {
        m_videoQueue.pop_front();
        m_droppedFrames.fetch_add(1);
    }
    m_videoQueue.push_back(frame);
    m_queueCv.wakeOne();
}

void FFmpegEncoder::pushAudioChunk(const AudioChunk& chunk) {
    if (!m_running.load() || m_paused.load() || m_stopRequested.load() || !m_config.includeAudio) {
        return;
    }
    if (chunk.samples.empty()) return;

    QMutexLocker locker(&m_queueMutex);
    if (m_audioQueue.size() >= 64) {
        m_audioQueue.pop_front();
    }
    m_audioQueue.push_back(chunk);
    m_queueCv.wakeOne();
}

EncodingStats FFmpegEncoder::currentStats() const {
    EncodingStats s;
    s.encodedFrames = m_encodedFrames.load();
    s.droppedFrames = m_droppedFrames.load();
    s.requestedFps = m_config.fps;
    s.captureFps = m_captureFps.load();
    s.currentFps = m_currentFps.load();
    s.encodingSpeed = m_encodingSpeed.load();
    s.cpuUsagePercent = m_cpuPercent.load();
    s.estimatedBytes = m_estimatedBytes.load();
    s.elapsedMs = m_elapsedMs.load();
    s.activeEncoder = m_activeEncoderName;
    return s;
}

bool FFmpegEncoder::openVideoCodec(const QString& codecName, QString* errorOut) {
    const AVCodec* codec = avcodec_find_encoder_by_name(codecName.toUtf8().constData());
    if (!codec) {
        if (errorOut) *errorOut = QString("Video encoder '%1' not found.").arg(codecName);
        return false;
    }

    m_videoCtx = avcodec_alloc_context3(codec);
    if (!m_videoCtx) {
        if (errorOut) *errorOut = QStringLiteral("Failed to allocate video codec context.");
        return false;
    }

    m_videoCtx->codec_id = codec->id;
    m_videoCtx->width = m_config.width;
    m_videoCtx->height = m_config.height;
    m_videoCtx->time_base = AVRational{1, kVideoTimeBaseDen};
    m_videoCtx->framerate = AVRational{m_config.fps, 1};
    m_videoCtx->gop_size = std::max(15, m_config.fps * 2);
    m_videoCtx->max_b_frames = 0; // Strictly monotonic DTS == PTS & low memory
    const AVPixelFormat desiredPixFmt =
        (codecName == "h264_qsv" || codecName == "h264_amf" || codecName == "h264_mf")
            ? AV_PIX_FMT_NV12
            : AV_PIX_FMT_YUV420P;
    m_videoCtx->pix_fmt = desiredPixFmt;
    m_encPixFmt = static_cast<int>(desiredPixFmt);
    m_videoCtx->thread_count = 0;

    if (m_fmtCtx->oformat->flags & AVFMT_GLOBALHEADER) {
        m_videoCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    }

    if (codecName == "libx264") {
        av_opt_set(m_videoCtx->priv_data, "preset", m_config.preset.toUtf8().constData(), 0);
        av_opt_set(m_videoCtx->priv_data, "tune", "zerolatency", 0);
        if (m_config.bitrateKbps > 0) {
            const qint64 bps = static_cast<qint64>(m_config.bitrateKbps) * 1000LL;
            m_videoCtx->bit_rate = bps;
            m_videoCtx->rc_max_rate = bps + bps / 4;
            m_videoCtx->rc_buffer_size = static_cast<int>(std::min<qint64>(bps * 2, std::numeric_limits<int>::max()));
        } else {
            av_opt_set(m_videoCtx->priv_data, "crf", QByteArray::number(m_config.crf).constData(), 0);
        }
        // Keep deblocking enabled even on ultrafast so UI/text avoids blocky square artifacts
        av_opt_set(m_videoCtx->priv_data, "x264-params", "deblock=0,0", 0);
    } else {
        const qint64 targetBitrate = (m_config.bitrateKbps > 0)
                                         ? static_cast<qint64>(m_config.bitrateKbps) * 1000LL
                                         : FormatUtils::recommendedBitrateBps(m_config.height, m_config.fps);
        m_videoCtx->bit_rate = targetBitrate;
    }

    int ret = avcodec_open2(m_videoCtx, codec, nullptr);
    if (ret < 0 && desiredPixFmt != AV_PIX_FMT_NV12) {
        m_videoCtx->pix_fmt = AV_PIX_FMT_NV12;
        m_encPixFmt = static_cast<int>(AV_PIX_FMT_NV12);
        ret = avcodec_open2(m_videoCtx, codec, nullptr);
    }
    if (ret < 0) {
        if (errorOut) *errorOut = QString("Failed to open video encoder '%1': %2").arg(codecName, ffError(ret));
        avcodec_free_context(&m_videoCtx);
        return false;
    }

    m_videoStream = avformat_new_stream(m_fmtCtx, nullptr);
    if (!m_videoStream) {
        if (errorOut) *errorOut = QStringLiteral("Failed to create video stream.");
        return false;
    }
    m_videoStream->id = 0;
    m_videoStream->time_base = m_videoCtx->time_base;
    m_videoStream->r_frame_rate = AVRational{m_config.fps, 1};
    m_videoStream->avg_frame_rate = AVRational{m_config.fps, 1};
    ret = avcodec_parameters_from_context(m_videoStream->codecpar, m_videoCtx);
    if (ret < 0) {
        if (errorOut) *errorOut = QString("Failed to copy video codec parameters: %1").arg(ffError(ret));
        return false;
    }

    m_activeEncoderName = codecName;
    return true;
}

bool FFmpegEncoder::openAudioCodec(QString* errorOut) {
    const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_AAC);
    if (!codec) {
        if (errorOut) *errorOut = QStringLiteral("AAC audio encoder not available in FFmpeg.");
        return false;
    }

    m_audioCtx = avcodec_alloc_context3(codec);
    if (!m_audioCtx) {
        if (errorOut) *errorOut = QStringLiteral("Failed to allocate audio codec context.");
        return false;
    }

    m_audioCtx->sample_rate = m_config.audioSampleRate;
    AVChannelLayout layout = AV_CHANNEL_LAYOUT_STEREO;
    av_channel_layout_copy(&m_audioCtx->ch_layout, &layout);
    m_audioCtx->sample_fmt = AV_SAMPLE_FMT_FLTP;
    m_audioCtx->bit_rate = m_config.audioBitrate;
    m_audioCtx->time_base = AVRational{1, m_config.audioSampleRate};

    if (m_fmtCtx->oformat->flags & AVFMT_GLOBALHEADER) {
        m_audioCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    }

    int ret = avcodec_open2(m_audioCtx, codec, nullptr);
    if (ret < 0) {
        if (errorOut) *errorOut = QString("Failed to open AAC audio encoder: %1").arg(ffError(ret));
        return false;
    }

    m_audioStream = avformat_new_stream(m_fmtCtx, nullptr);
    if (!m_audioStream) {
        if (errorOut) *errorOut = QStringLiteral("Failed to create audio stream.");
        return false;
    }
    m_audioStream->id = 1;
    m_audioStream->time_base = m_audioCtx->time_base;
    ret = avcodec_parameters_from_context(m_audioStream->codecpar, m_audioCtx);
    if (ret < 0) {
        if (errorOut) *errorOut = QString("Failed to copy audio codec parameters: %1").arg(ffError(ret));
        return false;
    }

    AVChannelLayout inLayout = AV_CHANNEL_LAYOUT_STEREO;
    ret = swr_alloc_set_opts2(&m_swrCtx,
                              &m_audioCtx->ch_layout,
                              m_audioCtx->sample_fmt,
                              m_audioCtx->sample_rate,
                              &inLayout,
                              AV_SAMPLE_FMT_FLT,
                              m_config.audioSampleRate,
                              0, nullptr);
    if (ret < 0 || !m_swrCtx || swr_init(m_swrCtx) < 0) {
        if (errorOut) *errorOut = QStringLiteral("Failed to initialize audio resampler.");
        return false;
    }

    const int frameSize = m_audioCtx->frame_size > 0 ? m_audioCtx->frame_size : 1024;
    m_audioFifo = av_audio_fifo_alloc(m_audioCtx->sample_fmt, m_audioCtx->ch_layout.nb_channels, frameSize * 8);
    if (!m_audioFifo) {
        if (errorOut) *errorOut = QStringLiteral("Failed to allocate audio FIFO.");
        return false;
    }

    m_audioFrame = av_frame_alloc();
    m_audioFrame->nb_samples = frameSize;
    m_audioFrame->format = m_audioCtx->sample_fmt;
    av_channel_layout_copy(&m_audioFrame->ch_layout, &m_audioCtx->ch_layout);
    m_audioFrame->sample_rate = m_audioCtx->sample_rate;
    if (av_frame_get_buffer(m_audioFrame, 0) < 0) {
        if (errorOut) *errorOut = QStringLiteral("Failed to allocate audio frame buffer.");
        return false;
    }

    return true;
}

bool FFmpegEncoder::initMuxerAndCodecs(QString* errorOut) {
    const QByteArray pathUtf8 = m_config.outputPath.toUtf8();
    const char* fmtName = (m_config.format == "mkv") ? "matroska" : "mp4";

    int ret = avformat_alloc_output_context2(&m_fmtCtx, nullptr, fmtName, pathUtf8.constData());
    if (ret < 0 || !m_fmtCtx) {
        if (errorOut) *errorOut = QString("Failed to allocate muxer: %1").arg(ffError(ret));
        return false;
    }

    QString codecErr;
    QString chosen = m_config.encoderName.isEmpty() ? QStringLiteral("libx264") : m_config.encoderName;
    if (!openVideoCodec(chosen, &codecErr)) {
        if (chosen != "libx264") {
            HETA_LOG_WARN("Encoder", codecErr + " Falling back to libx264.");
            if (!openVideoCodec(QStringLiteral("libx264"), &codecErr)) {
                if (errorOut) *errorOut = codecErr;
                return false;
            }
        } else {
            if (errorOut) *errorOut = codecErr;
            return false;
        }
    }

    if (m_config.includeAudio) {
        if (!openAudioCodec(errorOut)) {
            return false;
        }
    }

    m_yuvFrame = av_frame_alloc();
    if (!m_yuvFrame) {
        if (errorOut) *errorOut = QStringLiteral("Failed to allocate YUV video frame.");
        return false;
    }
    m_yuvFrame->format = m_encPixFmt;
    m_yuvFrame->width = m_config.width;
    m_yuvFrame->height = m_config.height;
    if (av_frame_get_buffer(m_yuvFrame, 32) < 0) {
        if (errorOut) *errorOut = QStringLiteral("Failed to allocate YUV frame buffer.");
        return false;
    }

    m_packet = av_packet_alloc();
    if (!m_packet) {
        if (errorOut) *errorOut = QStringLiteral("Failed to allocate AVPacket.");
        return false;
    }

    if (!(m_fmtCtx->oformat->flags & AVFMT_NOFILE)) {
        ret = avio_open(&m_fmtCtx->pb, pathUtf8.constData(), AVIO_FLAG_WRITE);
        if (ret < 0) {
            if (errorOut) *errorOut = QString("Failed to open output file '%1': %2").arg(m_config.outputPath, ffError(ret));
            return false;
        }
    }

    AVDictionary* muxOpts = nullptr;
    if (m_config.format == "mp4") {
        av_dict_set(&muxOpts, "movflags", "faststart", 0);
    }
    ret = avformat_write_header(m_fmtCtx, &muxOpts);
    av_dict_free(&muxOpts);
    if (ret < 0) {
        if (errorOut) *errorOut = QString("Failed to write container header: %1").arg(ffError(ret));
        return false;
    }

    return true;
}

void FFmpegEncoder::cleanupFFmpeg() {
    if (m_swsCtx) {
        sws_freeContext(m_swsCtx);
        m_swsCtx = nullptr;
    }
    if (m_swrCtx) {
        swr_free(&m_swrCtx);
    }
    if (m_audioFifo) {
        av_audio_fifo_free(m_audioFifo);
        m_audioFifo = nullptr;
    }
    if (m_yuvFrame) {
        av_frame_free(&m_yuvFrame);
    }
    if (m_letterboxTempFrame) {
        av_frame_free(&m_letterboxTempFrame);
    }
    if (m_audioFrame) {
        av_frame_free(&m_audioFrame);
    }
    if (m_packet) {
        av_packet_free(&m_packet);
    }
    if (m_videoCtx) {
        avcodec_free_context(&m_videoCtx);
    }
    if (m_audioCtx) {
        avcodec_free_context(&m_audioCtx);
    }
    if (m_fmtCtx) {
        if (!(m_fmtCtx->oformat->flags & AVFMT_NOFILE) && m_fmtCtx->pb) {
            avio_closep(&m_fmtCtx->pb);
        }
        avformat_free_context(m_fmtCtx);
        m_fmtCtx = nullptr;
    }
    m_videoStream = nullptr;
    m_audioStream = nullptr;
}

bool FFmpegEncoder::writeInterleavedPacket(AVPacket* pkt, AVCodecContext* ctx, AVStream* stream) {
    av_packet_rescale_ts(pkt, ctx->time_base, stream->time_base);
    pkt->stream_index = stream->index;
    const int pktSize = pkt->size;
    const int ret = av_interleaved_write_frame(m_fmtCtx, pkt);
    av_packet_unref(pkt);
    if (ret < 0) {
        emit encoderError(QString("Muxing error: %1").arg(ffError(ret)));
        return false;
    }
    m_estimatedBytes.fetch_add(pktSize);
    return true;
}

bool FFmpegEncoder::drainEncoder(AVCodecContext* ctx, AVStream* stream) {
    if (!ctx || !stream) return true;
    while (true) {
        const int ret = avcodec_receive_packet(ctx, m_packet);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            return true;
        }
        if (ret < 0) {
            emit encoderError(QString("Codec receive error: %1").arg(ffError(ret)));
            return false;
        }
        if (!writeInterleavedPacket(m_packet, ctx, stream)) {
            return false;
        }
    }
}

bool FFmpegEncoder::encodeVideoFrame(const VideoFrame& vf) {
    QImage img = vf.image;
    if (img.format() != QImage::Format_RGB32 && img.format() != QImage::Format_ARGB32) {
        img = img.convertToFormat(QImage::Format_RGB32);
    }

    const int srcW = img.width();
    const int srcH = img.height();
    if (srcW <= 0 || srcH <= 0) return true;

    const double srcAspect = static_cast<double>(srcW) / static_cast<double>(srcH);
    const double dstAspect = static_cast<double>(m_config.width) / static_cast<double>(m_config.height);
    int scaledW = m_config.width;
    int scaledH = m_config.height;
    if (std::abs(srcAspect - dstAspect) > 0.01) {
        if (srcAspect > dstAspect) {
            scaledW = m_config.width;
            scaledH = static_cast<int>(std::lround(scaledW / srcAspect));
        } else {
            scaledH = m_config.height;
            scaledW = static_cast<int>(std::lround(scaledH * srcAspect));
        }
        const QSize evenScaled = FormatUtils::makeEvenSize(QSize(std::min(scaledW, m_config.width), std::min(scaledH, m_config.height)));
        scaledW = std::min(evenScaled.width(), m_config.width);
        scaledH = std::min(evenScaled.height(), m_config.height);
    }

    const AVPixelFormat encPixFmt = static_cast<AVPixelFormat>(m_encPixFmt);
    if (!m_swsCtx || m_lastSrcW != srcW || m_lastSrcH != srcH || m_lastScaledW != scaledW || m_lastScaledH != scaledH) {
        if (m_swsCtx) sws_freeContext(m_swsCtx);
        m_swsCtx = sws_getContext(srcW, srcH, AV_PIX_FMT_BGRA,
                                  scaledW, scaledH, encPixFmt,
                                  SWS_BICUBIC, nullptr, nullptr, nullptr);
        m_lastSrcW = srcW;
        m_lastSrcH = srcH;
        m_lastScaledW = scaledW;
        m_lastScaledH = scaledH;

        if (m_letterboxTempFrame) {
            av_frame_free(&m_letterboxTempFrame);
        }
        if (scaledW != m_config.width || scaledH != m_config.height) {
            m_letterboxTempFrame = av_frame_alloc();
            m_letterboxTempFrame->format = encPixFmt;
            m_letterboxTempFrame->width = scaledW;
            m_letterboxTempFrame->height = scaledH;
            av_frame_get_buffer(m_letterboxTempFrame, 32);
        }
    }

    if (!m_swsCtx) return false;
    av_frame_make_writable(m_yuvFrame);

    const uint8_t* srcSlice[1] = { img.constBits() };
    const int srcStride[1] = { static_cast<int>(img.bytesPerLine()) };

    if (scaledW == m_config.width && scaledH == m_config.height) {
        sws_scale(m_swsCtx, srcSlice, srcStride, 0, srcH, m_yuvFrame->data, m_yuvFrame->linesize);
    } else {
        av_frame_make_writable(m_letterboxTempFrame);
        sws_scale(m_swsCtx, srcSlice, srcStride, 0, srcH, m_letterboxTempFrame->data, m_letterboxTempFrame->linesize);
        fillBlackFrame(m_yuvFrame);

        const int offX = ((m_config.width - scaledW) / 2) & ~1;
        const int offY = ((m_config.height - scaledH) / 2) & ~1;

        for (int y = 0; y < scaledH; ++y) {
            std::memcpy(m_yuvFrame->data[0] + (offY + y) * m_yuvFrame->linesize[0] + offX,
                        m_letterboxTempFrame->data[0] + y * m_letterboxTempFrame->linesize[0],
                        static_cast<size_t>(scaledW));
        }
        if (encPixFmt == AV_PIX_FMT_NV12) {
            for (int y = 0; y < scaledH / 2; ++y) {
                std::memcpy(m_yuvFrame->data[1] + (offY / 2 + y) * m_yuvFrame->linesize[1] + offX,
                            m_letterboxTempFrame->data[1] + y * m_letterboxTempFrame->linesize[1],
                            static_cast<size_t>(scaledW));
            }
        } else {
            for (int y = 0; y < scaledH / 2; ++y) {
                std::memcpy(m_yuvFrame->data[1] + (offY / 2 + y) * m_yuvFrame->linesize[1] + offX / 2,
                            m_letterboxTempFrame->data[1] + y * m_letterboxTempFrame->linesize[1],
                            static_cast<size_t>(scaledW / 2));
                std::memcpy(m_yuvFrame->data[2] + (offY / 2 + y) * m_yuvFrame->linesize[2] + offX / 2,
                            m_letterboxTempFrame->data[2] + y * m_letterboxTempFrame->linesize[2],
                            static_cast<size_t>(scaledW / 2));
            }
        }
    }

    if (m_startTimeNs < 0) {
        m_startTimeNs = vf.timestampNs;
    }
    const qint64 elapsedNs = std::max<qint64>(0, vf.timestampNs - m_startTimeNs - m_totalPausedNs);
    const qint64 ticksPerFrame = std::max<qint64>(1, kVideoTimeBaseDen / std::max(1, m_config.fps));
    const qint64 idealSlot = (elapsedNs * m_config.fps + 500000000LL) / 1000000000LL;
    const qint64 slotPts = idealSlot * ticksPerFrame;
    const qint64 pts = (m_lastVideoPts < 0) ? 0 : std::max(m_lastVideoPts + ticksPerFrame, slotPts);
    m_lastVideoPts = pts;
    m_yuvFrame->pts = pts;
    m_yuvFrame->duration = ticksPerFrame;
    m_elapsedMs.store(elapsedNs / 1000000LL);

    int ret = avcodec_send_frame(m_videoCtx, m_yuvFrame);
    if (ret < 0) {
        emit encoderError(QString("Video send_frame error: %1").arg(ffError(ret)));
        return false;
    }
    if (!drainEncoder(m_videoCtx, m_videoStream)) {
        return false;
    }
    m_encodedFrames.fetch_add(1);
    return true;
}

bool FFmpegEncoder::encodeAudioSamples(const AudioChunk& chunk) {
    if (!m_audioCtx || !m_swrCtx || !m_audioFifo) return true;
    const int inFrames = static_cast<int>(chunk.samples.size() / std::max(1, chunk.channels));
    if (inFrames <= 0) return true;

    const int outSamplesCapacity = swr_get_out_samples(m_swrCtx, inFrames) + 64;
    uint8_t** converted = nullptr;
    int convertedLinesize = 0;
    if (av_samples_alloc_array_and_samples(&converted, &convertedLinesize,
                                           m_audioCtx->ch_layout.nb_channels,
                                           outSamplesCapacity,
                                           m_audioCtx->sample_fmt, 0) < 0) {
        return false;
    }

    const uint8_t* inData[1] = { reinterpret_cast<const uint8_t*>(chunk.samples.data()) };
    const int outSamples = swr_convert(m_swrCtx, converted, outSamplesCapacity, inData, inFrames);
    if (outSamples > 0) {
        if (av_audio_fifo_realloc(m_audioFifo, av_audio_fifo_size(m_audioFifo) + outSamples) >= 0) {
            av_audio_fifo_write(m_audioFifo, reinterpret_cast<void**>(converted), outSamples);
        }
    }
    if (converted) {
        av_freep(&converted[0]);
        av_freep(&converted);
    }

    return flushAudioFifo(false);
}

bool FFmpegEncoder::flushAudioFifo(bool flushAll) {
    if (!m_audioCtx || !m_audioFifo) return true;
    const int frameSize = m_audioCtx->frame_size > 0 ? m_audioCtx->frame_size : 1024;

    while (av_audio_fifo_size(m_audioFifo) >= frameSize ||
           (flushAll && av_audio_fifo_size(m_audioFifo) > 0)) {
        const int toRead = std::min(av_audio_fifo_size(m_audioFifo), frameSize);
        av_frame_make_writable(m_audioFrame);
        m_audioFrame->nb_samples = toRead;
        if (av_audio_fifo_read(m_audioFifo, reinterpret_cast<void**>(m_audioFrame->data), toRead) < toRead) {
            return false;
        }
        if (toRead < frameSize) {
            for (int ch = 0; ch < m_audioCtx->ch_layout.nb_channels; ++ch) {
                float* dst = reinterpret_cast<float*>(m_audioFrame->data[ch]);
                std::memset(dst + toRead, 0, static_cast<size_t>(frameSize - toRead) * sizeof(float));
            }
            m_audioFrame->nb_samples = frameSize;
        }

        m_audioFrame->pts = m_audioSamplesWritten;
        m_audioSamplesWritten += m_audioFrame->nb_samples;

        const int ret = avcodec_send_frame(m_audioCtx, m_audioFrame);
        if (ret < 0) {
            emit encoderError(QString("Audio send_frame error: %1").arg(ffError(ret)));
            return false;
        }
        if (!drainEncoder(m_audioCtx, m_audioStream)) {
            return false;
        }
    }
    return true;
}

void FFmpegEncoder::workerLoop() {
    auto lastStatsTime = std::chrono::steady_clock::now();
    quint64 lastStatFrames = 0;
    qint64 lastMediaMs = 0;
    qint64 lastCpuUs = processCpuTimeUs();
    const int cores = cpuCoreCount();

    while (true) {
        VideoFrame vf;
        bool hasVideo = false;
        AudioChunk ac;
        bool hasAudio = false;

        {
            QMutexLocker locker(&m_queueMutex);
            while (m_videoQueue.empty() && m_audioQueue.empty() && !m_stopRequested.load()) {
                m_queueCv.wait(&m_queueMutex, 50);
            }
            if (!m_audioQueue.empty()) {
                ac = std::move(m_audioQueue.front());
                m_audioQueue.pop_front();
                hasAudio = true;
            }
            if (!m_videoQueue.empty()) {
                vf = std::move(m_videoQueue.front());
                m_videoQueue.pop_front();
                hasVideo = true;
            }
            if (!hasVideo && !hasAudio && m_stopRequested.load()) {
                break;
            }
        }

        if (hasVideo) {
            encodeVideoFrame(vf);
        }
        if (hasAudio) {
            if (m_startTimeNs >= 0) {
                encodeAudioSamples(ac);
            }
        }

        const auto now = std::chrono::steady_clock::now();
        const auto msSinceStats = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastStatsTime).count();
        if (msSinceStats >= 500) {
            const quint64 curFrames = m_encodedFrames.load();
            const qint64 curMediaMs = m_elapsedMs.load();
            const qint64 curCpuUs = processCpuTimeUs();

            const double instFps = static_cast<double>(curFrames - lastStatFrames) * 1000.0 / static_cast<double>(msSinceStats);
            const double speed = m_paused.load()
                                     ? 0.0
                                     : static_cast<double>(std::max<qint64>(0, curMediaMs - lastMediaMs)) / static_cast<double>(msSinceStats);
            const double cpuPct = std::clamp(
                (static_cast<double>(std::max<qint64>(0, curCpuUs - lastCpuUs)) /
                 (static_cast<double>(msSinceStats) * 10.0 * static_cast<double>(cores))),
                0.0, 100.0);

            m_currentFps.store(instFps);
            m_encodingSpeed.store(speed);
            m_cpuPercent.store(cpuPct);

            lastStatFrames = curFrames;
            lastMediaMs = curMediaMs;
            lastCpuUs = curCpuUs;
            lastStatsTime = now;
            emit statsUpdated(currentStats());
        }
    }

    if (m_videoCtx) {
        avcodec_send_frame(m_videoCtx, nullptr);
        drainEncoder(m_videoCtx, m_videoStream);
    }
    if (m_audioCtx) {
        flushAudioFifo(true);
        avcodec_send_frame(m_audioCtx, nullptr);
        drainEncoder(m_audioCtx, m_audioStream);
    }
    if (m_fmtCtx) {
        av_write_trailer(m_fmtCtx);
        if (m_fmtCtx->pb) {
            m_estimatedBytes.store(avio_size(m_fmtCtx->pb));
        }
    }
    cleanupFFmpeg();
    emit statsUpdated(currentStats());
}
