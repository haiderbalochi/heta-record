#include "encoder/HardwareEncoderDetector.h"
#include "utilities/Logger.h"

#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libavutil/opt.h>
#include <libavutil/version.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace {

QString formatLibVersion(unsigned ver) {
    return QString("%1.%2.%3")
        .arg(AV_VERSION_MAJOR(ver))
        .arg(AV_VERSION_MINOR(ver))
        .arg(AV_VERSION_MICRO(ver));
}

AVPixelFormat pickPreferredSwPixFmt(const AVCodec* codec) {
    // Check common software-uploadable pixel formats supported by FFmpeg H.264/MPEG4 encoders
    Q_UNUSED(codec);
    return AV_PIX_FMT_YUV420P;
}

bool testDirectEncoder(const char* name, AVPixelFormat pixFmt, bool isHardware, QString* detailOut) {
    const AVCodec* codec = avcodec_find_encoder_by_name(name);
    if (!codec) {
        if (detailOut) *detailOut = QStringLiteral("Not compiled into this FFmpeg build.");
        return false;
    }
    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    if (!ctx) {
        if (detailOut) *detailOut = QStringLiteral("Failed to allocate codec context.");
        return false;
    }
    ctx->width = 640;
    ctx->height = 360;
    ctx->time_base = AVRational{1, 30};
    ctx->framerate = AVRational{30, 1};
    ctx->pix_fmt = pixFmt;
    if (std::strcmp(name, "libx264") == 0) {
        av_opt_set(ctx->priv_data, "preset", "ultrafast", 0);
    } else if (isHardware) {
        ctx->bit_rate = 2000000;
    }
    int ret = avcodec_open2(ctx, codec, nullptr);
    if (ret < 0 && pixFmt != AV_PIX_FMT_NV12) {
        avcodec_free_context(&ctx);
        ctx = avcodec_alloc_context3(codec);
        if (ctx) {
            ctx->width = 640;
            ctx->height = 360;
            ctx->time_base = AVRational{1, 30};
            ctx->framerate = AVRational{30, 1};
            ctx->pix_fmt = AV_PIX_FMT_NV12;
            if (isHardware) ctx->bit_rate = 2000000;
            ret = avcodec_open2(ctx, codec, nullptr);
        }
    }
    if (ctx) avcodec_free_context(&ctx);
    if (ret < 0) {
        char errBuf[AV_ERROR_MAX_STRING_SIZE] = {0};
        av_strerror(ret, errBuf, sizeof(errBuf));
        if (detailOut) *detailOut = QString("Init failed: %1").arg(errBuf);
        return false;
    }
    if (detailOut) {
        *detailOut = isHardware ? QStringLiteral("Hardware encoder ready") : QStringLiteral("Ready (software CPU encoder)");
    }
    return true;
}

bool testHwDevice(AVHWDeviceType hwType, const char* codecName, QString* detailOut) {
    const AVCodec* codec = avcodec_find_encoder_by_name(codecName);
    if (!codec) {
        if (detailOut) *detailOut = QStringLiteral("Encoder not present in FFmpeg build.");
        return false;
    }
    if (hwType == AV_HWDEVICE_TYPE_NONE) {
        return testDirectEncoder(codecName, pickPreferredSwPixFmt(codec), false, detailOut);
    }
    AVBufferRef* hwDev = nullptr;
    int ret = av_hwdevice_ctx_create(&hwDev, hwType, nullptr, nullptr, 0);
    if (ret < 0 || !hwDev) {
        char errBuf[AV_ERROR_MAX_STRING_SIZE] = {0};
        av_strerror(ret, errBuf, sizeof(errBuf));
        if (detailOut) *detailOut = QString("Hardware device unavailable (%1)").arg(errBuf);
        return false;
    }
    av_buffer_unref(&hwDev);
    const AVPixelFormat tryFmt = (std::strcmp(codecName, "h264_qsv") == 0 ||
                                  std::strcmp(codecName, "h264_amf") == 0)
                                     ? AV_PIX_FMT_NV12
                                     : AV_PIX_FMT_YUV420P;
    if (!testDirectEncoder(codecName, tryFmt, true, detailOut)) {
        if (detailOut && !detailOut->isEmpty()) {
            *detailOut = QString("Device detected, direct software-frame encode unavailable (%1)").arg(*detailOut);
        }
        return false;
    }
    return true;
}

} // namespace

FFmpegDiagnosticsInfo HardwareEncoderDetector::probeAll() {
    const int prevLogLevel = av_log_get_level();
    av_log_set_level(AV_LOG_QUIET);

    FFmpegDiagnosticsInfo info;
    info.versionString = QString::fromUtf8(av_version_info());
    info.avcodecVersion = formatLibVersion(avcodec_version());
    info.avformatVersion = formatLibVersion(avformat_version());
    info.avutilVersion = formatLibVersion(avutil_version());
    info.swscaleVersion = formatLibVersion(swscale_version());
    info.swresampleVersion = formatLibVersion(swresample_version());
    info.avfilterVersion = formatLibVersion(avfilter_version());

    {
        EncoderProbeResult r;
        r.id = QStringLiteral("libx264");
        r.displayName = QStringLiteral("H.264 Software (libx264)");
        r.isHardware = false;
        r.available = testDirectEncoder("libx264", AV_PIX_FMT_YUV420P, false, &r.details);
        info.encoders.append(r);
    }

#ifdef HETA_PLATFORM_LINUX
    {
        EncoderProbeResult r;
        r.id = QStringLiteral("h264_vaapi");
        r.displayName = QStringLiteral("Intel / AMD VA-API (h264_vaapi)");
        r.isHardware = true;
        r.available = testHwDevice(AV_HWDEVICE_TYPE_VAAPI, "h264_vaapi", &r.details);
        info.encoders.append(r);
    }
    {
        EncoderProbeResult r;
        r.id = QStringLiteral("h264_qsv");
        r.displayName = QStringLiteral("Intel Quick Sync (h264_qsv)");
        r.isHardware = true;
        r.available = testHwDevice(AV_HWDEVICE_TYPE_QSV, "h264_qsv", &r.details);
        info.encoders.append(r);
    }
    {
        EncoderProbeResult r;
        r.id = QStringLiteral("h264_nvenc");
        r.displayName = QStringLiteral("NVIDIA NVENC (h264_nvenc)");
        r.isHardware = true;
        r.available = testHwDevice(AV_HWDEVICE_TYPE_CUDA, "h264_nvenc", &r.details);
        info.encoders.append(r);
    }
#else
    {
        EncoderProbeResult r;
        r.id = QStringLiteral("h264_qsv");
        r.displayName = QStringLiteral("Intel Quick Sync (h264_qsv)");
        r.isHardware = true;
        r.available = testHwDevice(AV_HWDEVICE_TYPE_QSV, "h264_qsv", &r.details);
        info.encoders.append(r);
    }
    {
        EncoderProbeResult r;
        r.id = QStringLiteral("h264_nvenc");
        r.displayName = QStringLiteral("NVIDIA NVENC (h264_nvenc)");
        r.isHardware = true;
        r.available = testHwDevice(AV_HWDEVICE_TYPE_CUDA, "h264_nvenc", &r.details);
        info.encoders.append(r);
    }
    {
        EncoderProbeResult r;
        r.id = QStringLiteral("h264_amf");
        r.displayName = QStringLiteral("AMD AMF (h264_amf)");
        r.isHardware = true;
        r.available = testHwDevice(AV_HWDEVICE_TYPE_D3D11VA, "h264_amf", &r.details);
        info.encoders.append(r);
    }
    {
        EncoderProbeResult r;
        r.id = QStringLiteral("h264_mf");
        r.displayName = QStringLiteral("Windows Media Foundation (h264_mf)");
        r.isHardware = true;
        r.available = testDirectEncoder("h264_mf", AV_PIX_FMT_NV12, true, &r.details);
        info.encoders.append(r);
    }
#endif

    {
        EncoderProbeResult r;
        r.id = QStringLiteral("mpeg4");
        r.displayName = QStringLiteral("MPEG-4 Fallback (mpeg4)");
        r.isHardware = false;
        r.available = testDirectEncoder("mpeg4", AV_PIX_FMT_YUV420P, false, &r.details);
        info.encoders.append(r);
    }

    av_log_set_level(prevLogLevel);
    return info;
}

QString HardwareEncoderDetector::chooseBestEncoder(const QString& preference, bool allowHardware) {
    const auto info = probeAll();

    auto isAvail = [&](const QString& id) {
        for (const auto& e : info.encoders) {
            if (e.id == id && e.available) return true;
        }
        return false;
    };

    if (preference != "auto" && preference != "software") {
        if (allowHardware && isAvail(preference)) {
            return preference;
        }
        HETA_LOG_WARN("Encoder", QString("Preferred encoder '%1' unavailable or disabled; falling back to software.").arg(preference));
    }

    if (allowHardware && preference == "auto") {
        // Prefer reliable hardware encoders if explicitly enabled by user; note old Sandy Bridge VAAPI is risky so software libx264 is default when allowHardware==false.
        for (const auto& e : info.encoders) {
            if (e.isHardware && e.available) {
                return e.id;
            }
        }
    }

    if (isAvail(QStringLiteral("libx264"))) return QStringLiteral("libx264");
    if (isAvail(QStringLiteral("mpeg4"))) return QStringLiteral("mpeg4");
    return QStringLiteral("libx264");
}
