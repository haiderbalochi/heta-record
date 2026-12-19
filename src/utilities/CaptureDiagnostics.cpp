#include "utilities/CaptureDiagnostics.h"
#include "utilities/Logger.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTextStream>
#include <algorithm>

namespace {

bool checkImageHasPixels(const QImage& img) {
    if (img.isNull() || img.width() <= 0 || img.height() <= 0) return false;
    const int stepX = std::max(1, img.width() / 24);
    const int stepY = std::max(1, img.height() / 24);
    for (int y = 0; y < img.height(); y += stepY) {
        const uint32_t* row = reinterpret_cast<const uint32_t*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); x += stepX) {
            if ((row[x] & 0x00FFFFFFU) != 0U) return true;
        }
    }
    return false;
}

QString pixelFormatName(QImage::Format fmt) {
    switch (fmt) {
    case QImage::Format_RGB32:               return QStringLiteral("QImage::Format_RGB32 (BGRX)");
    case QImage::Format_ARGB32:              return QStringLiteral("QImage::Format_ARGB32 (BGRA)");
    case QImage::Format_ARGB32_Premultiplied:return QStringLiteral("QImage::Format_ARGB32_Premultiplied");
    default:                                 return QString("QImage::Format(%1)").arg(static_cast<int>(fmt));
    }
}

} // namespace

CaptureDiagnostics::CaptureDiagnostics(QObject* parent) : QObject(parent) {}

QString CaptureDiagnostics::diagnosticsDirectory() {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty()) dir = QDir::homePath() + "/.local/share/HetaRecord";
    const QString diagDir = QDir(dir).filePath(QStringLiteral("diagnostics"));
    QDir().mkpath(diagDir);
    return diagDir;
}

void CaptureDiagnostics::beginSession(const QString& sourceId,
                                      const QString& sourceName,
                                      const QString& sourceType,
                                      const QString& backendName,
                                      const QSize& sourceSize,
                                      int requestedFps,
                                      const QString& encoderStatus,
                                      const QString& audioStatus,
                                      const QString& outputPath,
                                      bool saveRawDiagnosticPng) {
    SessionDiagnosticReport snap;
    {
        QMutexLocker locker(&m_mutex);
        m_report = SessionDiagnosticReport{};
        m_report.timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss");
        m_report.selectedSourceId = sourceId;
        m_report.selectedSourceName = sourceName;
        m_report.sourceType = sourceType;
        m_report.captureBackend = backendName;
        m_report.captureMethod = backendName;
        m_report.sourceDimensions = sourceSize;
        m_report.requestedFps = requestedFps;
        m_report.encoderStatus = encoderStatus;
        m_report.audioStatus = audioStatus;
        m_report.outputPath = outputPath;
        m_savePng = saveRawDiagnosticPng;
        m_active = true;
        snap = m_report;
    }

    HETA_LOG_INFO("Diagnostics", QString("Session started | Source=%1 (%2) | Backend=%3 | Target=%4 FPS")
                                     .arg(sourceName, sourceId, backendName)
                                     .arg(requestedFps));
    emit reportUpdated(snap);
}

void CaptureDiagnostics::setCaptureMethod(const QString& method) {
    SessionDiagnosticReport snap;
    {
        QMutexLocker locker(&m_mutex);
        if (!m_active) return;
        m_report.captureMethod = method;
        snap = m_report;
    }
    HETA_LOG_INFO("Diagnostics", QString("Active capture method: %1").arg(method));
    emit reportUpdated(snap);
}

void CaptureDiagnostics::recordCapturedFrame(const QImage& frame) {
    if (frame.isNull()) return;
    bool shouldLogFirst = false;
    bool nonBlack = false;
    QString pngPath;
    SessionDiagnosticReport snap;

    {
        QMutexLocker locker(&m_mutex);
        if (!m_active) return;
        m_report.actualFrameDimensions = frame.size();
        m_report.framePixelFormat = pixelFormatName(frame.format());

        if (!m_report.firstFrameChecked) {
            m_report.firstFrameChecked = true;
            nonBlack = checkImageHasPixels(frame);
            m_report.firstFrameNonBlack = nonBlack;
            shouldLogFirst = true;
            if (m_savePng) {
                pngPath = QDir(diagnosticsDirectory())
                              .filePath(QString("raw_frame_%1.png").arg(m_report.timestamp));
                m_report.diagnosticPngPath = pngPath;
            }
            if (!nonBlack) {
                m_report.errorsAndWarnings.append(
                    QStringLiteral("Initial captured frame contained only black pixels."));
            }
        }
        snap = m_report;
    }

    if (!pngPath.isEmpty()) {
        frame.save(pngPath, "PNG");
        HETA_LOG_INFO("Diagnostics", QString("Saved raw pre-encode diagnostic PNG: %1").arg(pngPath));
    }
    if (shouldLogFirst) {
        HETA_LOG_INFO("Diagnostics", QString("First frame: %1x%2 fmt=%3 nonBlack=%4")
                                         .arg(snap.actualFrameDimensions.width())
                                         .arg(snap.actualFrameDimensions.height())
                                         .arg(snap.framePixelFormat)
                                         .arg(nonBlack ? "true" : "false"));
        emit reportUpdated(snap);
    }
}

void CaptureDiagnostics::updatePerformance(double captureFps,
                                           double encodedFps,
                                           quint64 encodedFrames,
                                           quint64 droppedFrames,
                                           double encodingSpeed,
                                           double cpuPercent,
                                           const QString& encoderName) {
    SessionDiagnosticReport snap;
    {
        QMutexLocker locker(&m_mutex);
        if (!m_active) return;
        m_report.actualCaptureFps = captureFps;
        m_report.actualEncodedFps = encodedFps;
        m_report.encodedFrames = encodedFrames;
        m_report.droppedFrames = droppedFrames;
        m_report.encodingSpeed = encodingSpeed;
        m_report.cpuUsagePercent = cpuPercent;
        if (!encoderName.isEmpty()) {
            m_report.encoderStatus = encoderName;
        }
        snap = m_report;
    }
    emit reportUpdated(snap);
}

void CaptureDiagnostics::updateAudioStatus(const QString& status) {
    QMutexLocker locker(&m_mutex);
    if (!m_active) return;
    m_report.audioStatus = status;
}

void CaptureDiagnostics::addWarningOrError(const QString& msg) {
    if (msg.trimmed().isEmpty()) return;
    SessionDiagnosticReport snap;
    {
        QMutexLocker locker(&m_mutex);
        if (!m_active) return;
        m_report.errorsAndWarnings.append(msg);
        snap = m_report;
    }
    HETA_LOG_WARN("Diagnostics", msg);
    emit reportUpdated(snap);
}

QString CaptureDiagnostics::finalizeAndSave() {
    SessionDiagnosticReport r;
    {
        QMutexLocker locker(&m_mutex);
        if (!m_active) return {};
        m_active = false;
        r = m_report;
    }

    const QString logPath = QDir(diagnosticsDirectory()).filePath(QString("diag_%1.log").arg(r.timestamp));
    QFile f(logPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QTextStream out(&f);
        out << "=== Heta Record Capture Diagnostic Report ===\n";
        out << "Timestamp:             " << r.timestamp << "\n";
        out << "Selected Source:       " << r.selectedSourceName << "\n";
        out << "Selected Window/ID:    " << r.selectedSourceId << "\n";
        out << "Source Type:           " << r.sourceType << "\n";
        out << "Capture Backend:       " << r.captureBackend << "\n";
        out << "Capture Method:        " << r.captureMethod << "\n";
        out << "Source Dimensions:     " << r.sourceDimensions.width() << "x" << r.sourceDimensions.height() << "\n";
        out << "Actual Frame Size:     " << r.actualFrameDimensions.width() << "x" << r.actualFrameDimensions.height() << "\n";
        out << "Frame Pixel Format:    " << r.framePixelFormat << "\n";
        out << "First Frame Non-Black: " << (r.firstFrameChecked ? (r.firstFrameNonBlack ? "YES" : "NO (BLACK)") : "Not Captured") << "\n";
        out << "Requested FPS:         " << r.requestedFps << "\n";
        out << "Actual Capture FPS:    " << QString::number(r.actualCaptureFps, 'f', 2) << "\n";
        out << "Actual Encoded FPS:    " << QString::number(r.actualEncodedFps, 'f', 2) << "\n";
        out << "Encoded Frames:        " << r.encodedFrames << "\n";
        out << "Dropped Frames:        " << r.droppedFrames << "\n";
        out << "Encoding Speed:        " << QString::number(r.encodingSpeed, 'f', 2) << "x\n";
        out << "Process CPU Usage:     " << QString::number(r.cpuUsagePercent, 'f', 1) << "%\n";
        out << "Encoder Status:        " << r.encoderStatus << "\n";
        out << "Audio Capture Status:  " << r.audioStatus << "\n";
        out << "Output File:           " << r.outputPath << "\n";
        if (!r.diagnosticPngPath.isEmpty()) {
            out << "Diagnostic Raw PNG:    " << r.diagnosticPngPath << "\n";
        }
        if (r.errorsAndWarnings.isEmpty()) {
            out << "Errors/Warnings:       None\n";
        } else {
            out << "Errors/Warnings:\n";
            for (const QString& e : r.errorsAndWarnings) {
                out << "  - " << e << "\n";
            }
        }
    }

    HETA_LOG_INFO("Diagnostics", QString("Diagnostic report saved to %1 (CaptureFPS=%2, EncodedFPS=%3, Dropped=%4, NonBlack=%5)")
                                     .arg(logPath)
                                     .arg(r.actualCaptureFps, 0, 'f', 1)
                                     .arg(r.actualEncodedFps, 0, 'f', 1)
                                     .arg(r.droppedFrames)
                                     .arg(r.firstFrameNonBlack ? "YES" : "NO"));
    return logPath;
}

SessionDiagnosticReport CaptureDiagnostics::snapshot() const {
    QMutexLocker locker(&m_mutex);
    return m_report;
}
