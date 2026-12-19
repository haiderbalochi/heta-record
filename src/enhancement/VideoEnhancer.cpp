#include "enhancement/VideoEnhancer.h"
#include "utilities/FormatUtils.h"
#include "utilities/Logger.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
}

namespace {

QString ffErr(int err) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(err, buf, sizeof(buf));
    return QString::fromUtf8(buf);
}

} // namespace

VideoEnhancer::VideoEnhancer(QObject* parent) : QObject(parent) {}

VideoEnhancer::~VideoEnhancer() {
    cancel();
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

bool VideoEnhancer::start(const EnhanceOptions& options) {
    if (m_running.load()) return false;
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_cancelRequested = false;
    m_running = true;
    m_thread = std::thread(&VideoEnhancer::workerLoop, this, options);
    return true;
}

void VideoEnhancer::cancel() {
    m_cancelRequested = true;
}

void VideoEnhancer::workerLoop(EnhanceOptions opts) {
    QString errMsg;
    bool success = false;
    const QString tempOutPath = opts.outputPath + QStringLiteral(".enhancing.tmp");

    AVFormatContext* inFmt = nullptr;
    AVFormatContext* outFmt = nullptr;
    AVCodecContext* decCtx = nullptr;
    AVCodecContext* encCtx = nullptr;
    AVFilterGraph* filterGraph = nullptr;
    AVFilterContext* bufferSrcCtx = nullptr;
    AVFilterContext* bufferSinkCtx = nullptr;
    AVFrame* decFrame = nullptr;
    AVFrame* filtFrame = nullptr;
    AVPacket* pkt = nullptr;
    AVPacket* encPkt = nullptr;

    auto cleanup = [&]() {
        if (filterGraph) { avfilter_graph_free(&filterGraph); filterGraph = nullptr; }
        if (decCtx) { avcodec_free_context(&decCtx); decCtx = nullptr; }
        if (encCtx) { avcodec_free_context(&encCtx); encCtx = nullptr; }
        if (inFmt) { avformat_close_input(&inFmt); inFmt = nullptr; }
        if (outFmt) {
            if (!(outFmt->oformat->flags & AVFMT_NOFILE) && outFmt->pb) {
                avio_closep(&outFmt->pb);
            }
            avformat_free_context(outFmt);
            outFmt = nullptr;
        }
        if (decFrame) { av_frame_free(&decFrame); decFrame = nullptr; }
        if (filtFrame) { av_frame_free(&filtFrame); filtFrame = nullptr; }
        if (pkt) { av_packet_free(&pkt); pkt = nullptr; }
        if (encPkt) { av_packet_free(&encPkt); encPkt = nullptr; }
    };

    do {
        emit progressChanged(0, tr("Opening source recording..."));

        if (avformat_open_input(&inFmt, opts.inputPath.toUtf8().constData(), nullptr, nullptr) < 0) {
            errMsg = tr("Could not open input recording: %1").arg(opts.inputPath);
            break;
        }
        if (avformat_find_stream_info(inFmt, nullptr) < 0) {
            errMsg = tr("Could not read stream information from recording.");
            break;
        }

        int videoIdx = -1;
        int audioIdx = -1;
        for (unsigned i = 0; i < inFmt->nb_streams; ++i) {
            if (inFmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && videoIdx < 0) {
                videoIdx = static_cast<int>(i);
            } else if (inFmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && audioIdx < 0) {
                audioIdx = static_cast<int>(i);
            }
        }

        if (videoIdx < 0) {
            errMsg = tr("No video stream found in source file.");
            break;
        }

        AVStream* inVideo = inFmt->streams[videoIdx];
        const AVCodec* decoder = avcodec_find_decoder(inVideo->codecpar->codec_id);
        if (!decoder) {
            errMsg = tr("Unsupported source video codec.");
            break;
        }
        decCtx = avcodec_alloc_context3(decoder);
        avcodec_parameters_to_context(decCtx, inVideo->codecpar);
        if (avcodec_open2(decCtx, decoder, nullptr) < 0) {
            errMsg = tr("Failed to open video decoder.");
            break;
        }

        const int targetH = (opts.targetResolution == EnhanceTargetResolution::FullHD1080p) ? 1080 : 720;
        const QSize outSize = FormatUtils::computeAspectFitSize(QSize(decCtx->width, decCtx->height), targetH);

        // Build output container matching extension
        const QString ext = QFileInfo(opts.outputPath).suffix().toLower();
        const char* outFmtName = (ext == "mkv") ? "matroska" : "mp4";
        if (avformat_alloc_output_context2(&outFmt, nullptr, outFmtName, tempOutPath.toUtf8().constData()) < 0 || !outFmt) {
            errMsg = tr("Failed to initialize output container.");
            break;
        }

        const AVCodec* encoder = avcodec_find_encoder_by_name("libx264");
        if (!encoder) encoder = avcodec_find_encoder(AV_CODEC_ID_H264);
        if (!encoder) {
            errMsg = tr("H.264 encoder unavailable for enhancement.");
            break;
        }

        encCtx = avcodec_alloc_context3(encoder);
        encCtx->width = outSize.width();
        encCtx->height = outSize.height();
        encCtx->pix_fmt = AV_PIX_FMT_YUV420P;
        encCtx->time_base = AVRational{1, 15360};
        AVRational fps = av_guess_frame_rate(inFmt, inVideo, nullptr);
        if (fps.num <= 0 || fps.den <= 0 || av_q2d(fps) > 120.0) {
            fps = AVRational{30, 1};
        }
        encCtx->framerate = fps;
        encCtx->gop_size = std::max(15, static_cast<int>(std::lround(av_q2d(fps) * 2.0)));
        encCtx->max_b_frames = 0; // Keep DTS strictly monotonic and avoid muxer timestamp jitter
        if (outFmt->oformat->flags & AVFMT_GLOBALHEADER) {
            encCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        }
        if (QString::fromUtf8(encoder->name) == "libx264") {
            av_opt_set(encCtx->priv_data, "preset", opts.preset.toUtf8().constData(), 0);
            av_opt_set(encCtx->priv_data, "crf", QByteArray::number(std::min(opts.crf, 18)).constData(), 0);
        }

        int ret = avcodec_open2(encCtx, encoder, nullptr);
        if (ret < 0) {
            errMsg = tr("Failed to open video encoder: %1").arg(ffErr(ret));
            break;
        }

        AVStream* outVideo = avformat_new_stream(outFmt, nullptr);
        outVideo->id = 0;
        outVideo->time_base = encCtx->time_base;
        outVideo->r_frame_rate = encCtx->framerate;
        outVideo->avg_frame_rate = encCtx->framerate;
        avcodec_parameters_from_context(outVideo->codecpar, encCtx);

        AVStream* outAudio = nullptr;
        if (audioIdx >= 0) {
            outAudio = avformat_new_stream(outFmt, nullptr);
            outAudio->id = 1;
            avcodec_parameters_copy(outAudio->codecpar, inFmt->streams[audioIdx]->codecpar);
            outAudio->codecpar->codec_tag = 0;
            outAudio->time_base = inFmt->streams[audioIdx]->time_base;
        }

        // Build FFmpeg filter graph: Lanczos scale + optional lightweight denoise + optional mild unsharp
        filterGraph = avfilter_graph_alloc();
        const AVFilter* buffersrc = avfilter_get_by_name("buffer");
        const AVFilter* buffersink = avfilter_get_by_name("buffersink");
        if (!filterGraph || !buffersrc || !buffersink) {
            errMsg = tr("Failed to allocate FFmpeg filter graph.");
            break;
        }

        const char* pixFmtName = av_get_pix_fmt_name(decCtx->pix_fmt);
        const QString srcArgs = QString("video_size=%1x%2:pix_fmt=%3:time_base=%4/%5:pixel_aspect=1/1")
                                    .arg(decCtx->width)
                                    .arg(decCtx->height)
                                    .arg(pixFmtName ? pixFmtName : "yuv420p")
                                    .arg(inVideo->time_base.num)
                                    .arg(inVideo->time_base.den);

        if (avfilter_graph_create_filter(&bufferSrcCtx, buffersrc, "in", srcArgs.toUtf8().constData(), nullptr, filterGraph) < 0) {
            errMsg = tr("Failed to create filter source.");
            break;
        }
        if (avfilter_graph_create_filter(&bufferSinkCtx, buffersink, "out", nullptr, nullptr, filterGraph) < 0) {
            errMsg = tr("Failed to create filter sink.");
            break;
        }

        enum AVPixelFormat pixFmts[] = { AV_PIX_FMT_YUV420P, AV_PIX_FMT_NONE };
        av_opt_set_int_list(bufferSinkCtx, "pix_fmts", pixFmts, AV_PIX_FMT_NONE, AV_OPT_SEARCH_CHILDREN);

        QStringList filters;
        // Gently smooth source block boundaries before scaling so upscaling does not amplify H.264 blocks
        if (avfilter_get_by_name("deblock")) {
            filters << QStringLiteral("deblock=filter=weak");
        }
        if (opts.lightweightDenoise) {
            filters << QStringLiteral("hqdn3d=1.2:1.2:3:3");
        }
        filters << QString("scale=%1:%2:flags=lanczos+accurate_rnd+full_chroma_int").arg(outSize.width()).arg(outSize.height());
        if (opts.mildSharpening) {
            if (avfilter_get_by_name("cas")) {
                // Contrast Adaptive Sharpen enhances edges without white/black halos
                filters << QStringLiteral("cas=strength=0.35");
            } else {
                filters << QStringLiteral("unsharp=5:5:0.25:5:5:0.0");
            }
        }
        filters << QStringLiteral("format=yuv420p");

        AVFilterInOut* outputs = avfilter_inout_alloc();
        AVFilterInOut* inputs = avfilter_inout_alloc();
        outputs->name = av_strdup("in");
        outputs->filter_ctx = bufferSrcCtx;
        outputs->pad_idx = 0;
        outputs->next = nullptr;

        inputs->name = av_strdup("out");
        inputs->filter_ctx = bufferSinkCtx;
        inputs->pad_idx = 0;
        inputs->next = nullptr;

        const QString filterDesc = filters.join(',');
        ret = avfilter_graph_parse_ptr(filterGraph, filterDesc.toUtf8().constData(), &inputs, &outputs, nullptr);
        avfilter_inout_free(&inputs);
        avfilter_inout_free(&outputs);
        if (ret < 0 || avfilter_graph_config(filterGraph, nullptr) < 0) {
            errMsg = tr("Failed to configure FFmpeg enhancement filters.");
            break;
        }

        QFileInfo outInfo(opts.outputPath);
        QDir().mkpath(outInfo.absolutePath());

        if (!(outFmt->oformat->flags & AVFMT_NOFILE)) {
            ret = avio_open(&outFmt->pb, tempOutPath.toUtf8().constData(), AVIO_FLAG_WRITE);
            if (ret < 0) {
                errMsg = tr("Failed to create enhanced output file: %1").arg(ffErr(ret));
                break;
            }
        }

        AVDictionary* muxOpts = nullptr;
        if (ext != "mkv") {
            av_dict_set(&muxOpts, "movflags", "faststart", 0);
        }
        ret = avformat_write_header(outFmt, &muxOpts);
        av_dict_free(&muxOpts);
        if (ret < 0) {
            errMsg = tr("Failed to write enhanced file header: %1").arg(ffErr(ret));
            break;
        }

        decFrame = av_frame_alloc();
        filtFrame = av_frame_alloc();
        pkt = av_packet_alloc();
        encPkt = av_packet_alloc();

        const qint64 totalDurationUs = inFmt->duration > 0 ? inFmt->duration : 0;
        int lastPct = -1;

        auto drainVideo = [&](bool flushing) -> bool {
            if (flushing) {
                avcodec_send_frame(encCtx, nullptr);
            }
            while (true) {
                int r = avcodec_receive_packet(encCtx, encPkt);
                if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return true;
                if (r < 0) return false;
                av_packet_rescale_ts(encPkt, encCtx->time_base, outVideo->time_base);
                encPkt->stream_index = outVideo->index;
                r = av_interleaved_write_frame(outFmt, encPkt);
                av_packet_unref(encPkt);
                if (r < 0) return false;
            }
        };

        qint64 lastOutPts = -1;
        auto processFilteredFrames = [&]() -> bool {
            while (true) {
                int r = av_buffersink_get_frame(bufferSinkCtx, filtFrame);
                if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return true;
                if (r < 0) return false;
                if (filtFrame->pts != AV_NOPTS_VALUE) {
                    qint64 rescaled = av_rescale_q(filtFrame->pts,
                                                   av_buffersink_get_time_base(bufferSinkCtx),
                                                   encCtx->time_base);
                    if (rescaled <= lastOutPts) rescaled = lastOutPts + 1;
                    filtFrame->pts = rescaled;
                } else {
                    filtFrame->pts = lastOutPts + 1;
                }
                lastOutPts = filtFrame->pts;
                filtFrame->pict_type = AV_PICTURE_TYPE_NONE;
                r = avcodec_send_frame(encCtx, filtFrame);
                av_frame_unref(filtFrame);
                if (r < 0 || !drainVideo(false)) return false;
            }
        };

        emit progressChanged(1, tr("Upscaling to %1x%2 (Lanczos)...").arg(outSize.width()).arg(outSize.height()));

        while (!m_cancelRequested.load() && av_read_frame(inFmt, pkt) >= 0) {
            if (pkt->stream_index == videoIdx) {
                if (totalDurationUs > 0 && pkt->pts != AV_NOPTS_VALUE) {
                    const qint64 ptsUs = av_rescale_q(pkt->pts, inVideo->time_base, AVRational{1, 1000000});
                    int pct = std::clamp(static_cast<int>((ptsUs * 96) / totalDurationUs), 1, 96);
                    if (pct != lastPct) {
                        lastPct = pct;
                        emit progressChanged(pct, tr("Enhancing video frames (%1%)...").arg(pct));
                    }
                }
                if (avcodec_send_packet(decCtx, pkt) >= 0) {
                    while (avcodec_receive_frame(decCtx, decFrame) >= 0) {
                        if (av_buffersrc_add_frame_flags(bufferSrcCtx, decFrame, AV_BUFFERSRC_FLAG_KEEP_REF) >= 0) {
                            processFilteredFrames();
                        }
                        av_frame_unref(decFrame);
                    }
                }
            } else if (pkt->stream_index == audioIdx && outAudio) {
                // Stream-copy audio with exact timebase rescaling to keep A/V sync intact
                av_packet_rescale_ts(pkt, inFmt->streams[audioIdx]->time_base, outAudio->time_base);
                pkt->stream_index = outAudio->index;
                pkt->pos = -1;
                av_interleaved_write_frame(outFmt, pkt);
            }
            av_packet_unref(pkt);
        }

        if (m_cancelRequested.load()) {
            errMsg = tr("Enhancement cancelled by user. Original recording was preserved.");
            break;
        }

        emit progressChanged(97, tr("Finalizing enhanced video..."));
        // Flush decoder -> filtergraph -> encoder
        avcodec_send_packet(decCtx, nullptr);
        while (avcodec_receive_frame(decCtx, decFrame) >= 0) {
            if (av_buffersrc_add_frame_flags(bufferSrcCtx, decFrame, AV_BUFFERSRC_FLAG_KEEP_REF) >= 0) {
                processFilteredFrames();
            }
            av_frame_unref(decFrame);
        }
        if (av_buffersrc_add_frame_flags(bufferSrcCtx, nullptr, 0) >= 0) {
            processFilteredFrames();
        }
        drainVideo(true);

        av_write_trailer(outFmt);
        cleanup();

        if (QFile::exists(opts.outputPath)) {
            QFile::remove(opts.outputPath);
        }
        if (!QFile::rename(tempOutPath, opts.outputPath)) {
            errMsg = tr("Failed to finalize enhanced file at %1").arg(opts.outputPath);
            break;
        }

        emit progressChanged(100, tr("Enhancement complete."));
        success = true;
    } while (false);

    cleanup();
    if (!success) {
        QFile::remove(tempOutPath);
        HETA_LOG_WARN("Enhancer", errMsg);
    } else {
        HETA_LOG_INFO("Enhancer", QString("Enhanced video created: %1").arg(opts.outputPath));
    }

    m_running = false;
    emit finished(success, success ? opts.outputPath : QString(), errMsg);
}
