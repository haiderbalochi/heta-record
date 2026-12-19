#include "storage/VideoProbe.h"

#include <QFileInfo>
#include <algorithm>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

VideoMetadata VideoProbe::probeFile(const QString& filePath) {
    VideoMetadata meta;
    meta.filePath = filePath;
    QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile()) {
        return meta;
    }
    meta.fileName = fi.fileName();
    meta.fileSizeBytes = fi.size();
    meta.createdAt = fi.birthTime().isValid() ? fi.birthTime() : fi.lastModified();

    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, filePath.toUtf8().constData(), nullptr, nullptr) < 0) {
        return meta;
    }
    if (avformat_find_stream_info(fmt, nullptr) < 0) {
        avformat_close_input(&fmt);
        return meta;
    }

    int videoIdx = -1;
    for (unsigned i = 0; i < fmt->nb_streams; ++i) {
        if (fmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && videoIdx < 0) {
            videoIdx = static_cast<int>(i);
        } else if (fmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            meta.hasAudio = true;
        }
    }

    if (videoIdx >= 0) {
        AVStream* vs = fmt->streams[videoIdx];
        meta.width = vs->codecpar->width;
        meta.height = vs->codecpar->height;
        const AVCodec* dec = avcodec_find_decoder(vs->codecpar->codec_id);
        meta.videoCodec = dec ? QString::fromUtf8(dec->name) : QStringLiteral("unknown");

        AVRational r = av_guess_frame_rate(fmt, vs, nullptr);
        if (r.num > 0 && r.den > 0) {
            meta.fps = av_q2d(r);
        }

        if (fmt->duration > 0) {
            meta.durationMs = fmt->duration / 1000LL;
        } else if (vs->duration > 0 && vs->time_base.den > 0) {
            meta.durationMs = av_rescale_q(vs->duration, vs->time_base, AVRational{1, 1000});
        }
        meta.valid = (meta.width > 0 && meta.height > 0);
    }

    avformat_close_input(&fmt);
    return meta;
}

QImage VideoProbe::extractThumbnail(const QString& filePath, int maxWidth) {
    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, filePath.toUtf8().constData(), nullptr, nullptr) < 0) {
        return {};
    }
    if (avformat_find_stream_info(fmt, nullptr) < 0) {
        avformat_close_input(&fmt);
        return {};
    }

    int videoIdx = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (videoIdx < 0) {
        avformat_close_input(&fmt);
        return {};
    }

    AVStream* vs = fmt->streams[videoIdx];
    const AVCodec* dec = avcodec_find_decoder(vs->codecpar->codec_id);
    if (!dec) {
        avformat_close_input(&fmt);
        return {};
    }
    AVCodecContext* ctx = avcodec_alloc_context3(dec);
    avcodec_parameters_to_context(ctx, vs->codecpar);
    if (avcodec_open2(ctx, dec, nullptr) < 0) {
        avcodec_free_context(&ctx);
        avformat_close_input(&fmt);
        return {};
    }

    // Seek to 10% (or 0.5s) for a representative frame if possible
    if (fmt->duration > AV_TIME_BASE) {
        const int64_t seekTarget = std::min<int64_t>(fmt->duration / 10, 2 * AV_TIME_BASE);
        av_seek_frame(fmt, -1, seekTarget, AVSEEK_FLAG_BACKWARD);
    }

    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    QImage result;

    int packetsRead = 0;
    while (packetsRead < 120 && av_read_frame(fmt, pkt) >= 0) {
        if (pkt->stream_index == videoIdx) {
            if (avcodec_send_packet(ctx, pkt) >= 0) {
                if (avcodec_receive_frame(ctx, frame) >= 0) {
                    const int dstW = std::min(maxWidth, std::max(2, frame->width));
                    const int dstH = std::max(2, (dstW * frame->height) / std::max(1, frame->width));
                    SwsContext* sws = sws_getContext(frame->width, frame->height,
                                                     static_cast<AVPixelFormat>(frame->format),
                                                     dstW, dstH, AV_PIX_FMT_BGRA,
                                                     SWS_BILINEAR, nullptr, nullptr, nullptr);
                    if (sws) {
                        result = QImage(dstW, dstH, QImage::Format_RGB32);
                        uint8_t* dstData[1] = { result.bits() };
                        int dstStride[1] = { static_cast<int>(result.bytesPerLine()) };
                        sws_scale(sws, frame->data, frame->linesize, 0, frame->height, dstData, dstStride);
                        sws_freeContext(sws);
                    }
                    av_packet_unref(pkt);
                    break;
                }
            }
        }
        av_packet_unref(pkt);
        ++packetsRead;
    }

    av_frame_free(&frame);
    av_packet_free(&pkt);
    avcodec_free_context(&ctx);
    avformat_close_input(&fmt);
    return result;
}
