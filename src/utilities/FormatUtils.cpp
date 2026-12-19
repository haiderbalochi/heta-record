#include "utilities/FormatUtils.h"

#include <QDateTime>
#include <QFile>
#include <QRegularExpression>
#include <QThread>
#include <algorithm>
#include <cmath>

#ifdef HETA_PLATFORM_WINDOWS
#include <windows.h>
#endif

namespace FormatUtils {

QString formatBytes(qint64 bytes) {
    if (bytes < 0) {
        return QStringLiteral("0 B");
    }
    constexpr double kb = 1024.0;
    constexpr double mb = kb * 1024.0;
    constexpr double gb = mb * 1024.0;
    constexpr double tb = gb * 1024.0;

    if (bytes >= tb) {
        return QString::number(bytes / tb, 'f', 2) + " TB";
    }
    if (bytes >= gb) {
        return QString::number(bytes / gb, 'f', 2) + " GB";
    }
    if (bytes >= mb) {
        return QString::number(bytes / mb, 'f', 1) + " MB";
    }
    if (bytes >= kb) {
        return QString::number(bytes / kb, 'f', 1) + " KB";
    }
    return QString::number(bytes) + " B";
}

QString formatDurationMs(qint64 ms) {
    if (ms < 0) ms = 0;
    const qint64 totalSec = ms / 1000;
    const qint64 hours = totalSec / 3600;
    const qint64 mins = (totalSec % 3600) / 60;
    const qint64 secs = totalSec % 60;
    return QString("%1:%2:%3")
        .arg(hours, 2, 10, QChar('0'))
        .arg(mins, 2, 10, QChar('0'))
        .arg(secs, 2, 10, QChar('0'));
}

QString formatTimestampFilename(const QString& prefix, const QString& extension) {
    const QString ts = QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss");
    const QString ext = extension.startsWith('.') ? extension.mid(1) : extension;
    return QString("%1_%2.%3").arg(prefix, ts, ext);
}

QSize makeEvenSize(const QSize& size) {
    int w = std::max(2, size.width());
    int h = std::max(2, size.height());
    if (w % 2 != 0) w += 1;
    if (h % 2 != 0) h += 1;
    return QSize(w, h);
}

QSize computeAspectFitSize(const QSize& sourceSize, int targetHeight) {
    if (!sourceSize.isValid() || sourceSize.width() <= 0 || sourceSize.height() <= 0) {
        // Fallback 16:9
        int h = std::max(2, targetHeight);
        if (h % 2 != 0) h += 1;
        int w = static_cast<int>(std::lround(h * 16.0 / 9.0));
        if (w % 2 != 0) w += 1;
        return QSize(w, h);
    }

    int h = std::max(2, targetHeight);
    if (h % 2 != 0) h += 1;
    double aspect = static_cast<double>(sourceSize.width()) / static_cast<double>(sourceSize.height());
    int w = static_cast<int>(std::lround(h * aspect));
    return makeEvenSize(QSize(w, h));
}

int normalizeResolutionHeight(int height) {
    switch (height) {
    case 360:
    case 480:
    case 720:
    case 1080:
        return height;
    default:
        return 480;
    }
}

qint64 recommendedBitrateBps(int height, int fps) {
    const double fpsFactor = std::clamp(static_cast<double>(std::max(15, fps)) / 30.0, 0.6, 1.65);
    qint64 base = 2200000;
    if (height <= 360) base = 1200000;
    else if (height <= 480) base = 2200000;
    else if (height <= 720) base = 4500000;
    else base = 8000000;
    return static_cast<qint64>(std::llround(static_cast<double>(base) * fpsFactor));
}

SystemSpecs detectSystemSpecs() {
    SystemSpecs specs;
    specs.logicalCores = std::max(1, QThread::idealThreadCount());
#ifdef HETA_PLATFORM_WINDOWS
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        specs.totalRamMb = static_cast<qint64>(mem.ullTotalPhys / (1024ULL * 1024ULL));
    }
#elif defined(HETA_PLATFORM_LINUX)
    QFile f(QStringLiteral("/proc/meminfo"));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString text = QString::fromUtf8(f.readAll());
        const QRegularExpression re(QStringLiteral("MemTotal:\\s+(\\d+)\\s+kB"));
        const auto m = re.match(text);
        if (m.hasMatch()) {
            specs.totalRamMb = std::max<qint64>(512, m.captured(1).toLongLong() / 1024LL);
        }
    }
#endif
    return specs;
}

PerformanceEstimate estimateRecordingLoad(int height,
                                          int fps,
                                          bool usingHardwareEncoder,
                                          const QString& x264Preset,
                                          const SystemSpecs& specs) {
    PerformanceEstimate est;
    // Pixel throughput relative to 480p @ 30 FPS (= 1.0 baseline)
    const QSize sz = computeAspectFitSize(QSize(16, 9), normalizeResolutionHeight(height));
    const double baseThroughput = 854.0 * 480.0 * 30.0;
    const double curThroughput = static_cast<double>(sz.width()) * static_cast<double>(sz.height()) * static_cast<double>(std::max(1, fps));
    double workload = curThroughput / baseThroughput;

    if (!usingHardwareEncoder) {
        if (x264Preset == QStringLiteral("superfast")) workload *= 1.25;
        else if (x264Preset == QStringLiteral("veryfast")) workload *= 1.55;
        else if (x264Preset == QStringLiteral("faster")) workload *= 1.95;
    } else {
        workload *= 0.55;
    }

    const double coreFactor = std::clamp(static_cast<double>(specs.logicalCores) / 4.0, 0.5, 2.5);
    const double ramFactor = (specs.totalRamMb < 4500) ? 0.85 : 1.0;
    const double normalizedLoad = workload / (coreFactor * ramFactor);

    if (normalizedLoad <= 0.85) {
        est.severity = LoadSeverity::Low;
        est.levelName = QObject::tr("Low Load");
        est.summary = QObject::tr("Smooth on this PC (%1 logical threads, %2 GB RAM).")
                          .arg(specs.logicalCores)
                          .arg(static_cast<double>(specs.totalRamMb) / 1024.0, 0, 'f', 1);
    } else if (normalizedLoad <= 1.55) {
        est.severity = LoadSeverity::Balanced;
        est.levelName = QObject::tr("Balanced");
        est.summary = QObject::tr("Good fit; disable Live Preview during heavy games for best smoothness.");
    } else if (normalizedLoad <= 2.6) {
        est.severity = LoadSeverity::Moderate;
        est.levelName = QObject::tr("Moderate-High");
        est.summary = usingHardwareEncoder
                          ? QObject::tr("Noticeable load; hardware encoder reduces CPU pressure.")
                          : QObject::tr("Moderate CPU demand on %1 logical cores; close background apps.").arg(specs.logicalCores);
    } else if (normalizedLoad <= 4.2) {
        est.severity = LoadSeverity::Heavy;
        est.levelName = QObject::tr("Heavy Load");
        est.showWarning = true;
        est.summary = QObject::tr("High CPU demand at %1p @ %2 FPS. May drop frames on low-end PCs; you can still record freely.")
                          .arg(height).arg(fps);
    } else {
        est.severity = LoadSeverity::VeryHeavy;
        est.levelName = QObject::tr("Very Heavy");
        est.showWarning = true;
        est.summary = QObject::tr("Extreme workload (%1p @ %2 FPS) without hardware offload; frame drops likely on older CPUs.")
                          .arg(height).arg(fps);
    }
    return est;
}

} // namespace FormatUtils
