#pragma once

#include <QList>
#include <QString>

struct EncoderProbeResult {
    QString id;          // e.g., "libx264", "h264_vaapi", "h264_qsv", "h264_nvenc"
    QString displayName;
    bool isHardware = false;
    bool available = false;
    QString details;
};

struct FFmpegDiagnosticsInfo {
    QString versionString;
    QString avcodecVersion;
    QString avformatVersion;
    QString avutilVersion;
    QString swscaleVersion;
    QString swresampleVersion;
    QString avfilterVersion;
    QList<EncoderProbeResult> encoders;
};

class HardwareEncoderDetector {
public:
    static FFmpegDiagnosticsInfo probeAll();
    static QString chooseBestEncoder(const QString& preference, bool allowHardware);
};
