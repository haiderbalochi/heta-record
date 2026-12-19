#pragma once

#include <QSize>
#include <QString>
#include <cstdint>

namespace FormatUtils {

QString formatBytes(qint64 bytes);
QString formatDurationMs(qint64 ms);
QString formatTimestampFilename(const QString& prefix = "HetaRecord", const QString& extension = "mp4");

// Compute target size fitting inside targetHeight (e.g. 360, 480, 720, 1080)
// while strictly preserving aspect ratio and ensuring even width/height for YUV420p/H.264.
QSize computeAspectFitSize(const QSize& sourceSize, int targetHeight);

// Ensure dimensions are >= 2 and divisible by 2.
QSize makeEvenSize(const QSize& size);

// Clamp resolution height to supported capture targets: 360, 480, 720, or 1080 (default 480).
int normalizeResolutionHeight(int height);

// Compute recommended video bitrate (bps) scaled for resolution and FPS (used for CBR/HW encoders).
qint64 recommendedBitrateBps(int height, int fps);

struct SystemSpecs {
    int logicalCores = 2;
    qint64 totalRamMb = 4096;
};

enum class LoadSeverity {
    Low,
    Balanced,
    Moderate,
    Heavy,
    VeryHeavy
};

struct PerformanceEstimate {
    LoadSeverity severity = LoadSeverity::Balanced;
    QString levelName;
    QString summary;
    bool showWarning = false;
};

SystemSpecs detectSystemSpecs();
PerformanceEstimate estimateRecordingLoad(int height,
                                          int fps,
                                          bool usingHardwareEncoder,
                                          const QString& x264Preset,
                                          const SystemSpecs& specs);

} // namespace FormatUtils
