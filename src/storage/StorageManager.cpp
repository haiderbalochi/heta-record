#include "storage/StorageManager.h"
#include "utilities/DiskUtils.h"
#include "utilities/FormatUtils.h"
#include "utilities/Logger.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

bool StorageManager::exportVideoFile(const QString& sourcePath,
                                     const QString& destFolder,
                                     const QString& fileName,
                                     bool allowOverwrite,
                                     QString* finalOutPath,
                                     QString* errorOut) {
    QFileInfo srcInfo(sourcePath);
    if (!srcInfo.exists() || !srcInfo.isFile()) {
        if (errorOut) *errorOut = QObject::tr("Source recording file does not exist.");
        return false;
    }

    const qint64 requiredBytes = srcInfo.size() + 10LL * 1024 * 1024;
    const auto check = DiskUtils::validateOutputDirectory(destFolder, requiredBytes);
    if (!check.ok) {
        if (errorOut) *errorOut = check.errorMessage;
        return false;
    }

    const QString srcExt = srcInfo.suffix().isEmpty() ? QStringLiteral("mp4") : srcInfo.suffix();
    QString cleanName = DiskUtils::sanitizeFilename(fileName);
    if (!cleanName.endsWith("." + srcExt, Qt::CaseInsensitive)) {
        cleanName += "." + srcExt;
    }

    const QString targetPath = QDir(destFolder).filePath(cleanName);
    if (QFileInfo(targetPath).canonicalFilePath() == srcInfo.canonicalFilePath()) {
        if (finalOutPath) *finalOutPath = targetPath;
        return true;
    }

    if (QFile::exists(targetPath)) {
        if (!allowOverwrite) {
            if (errorOut) *errorOut = QObject::tr("File already exists: %1").arg(targetPath);
            return false;
        }
    }

    const QString tmpPath = targetPath + QStringLiteral(".export.tmp");
    QFile::remove(tmpPath);
    if (!QFile::copy(sourcePath, tmpPath)) {
        QFile::remove(tmpPath);
        if (errorOut) *errorOut = QObject::tr("Failed to copy recording to %1. Check folder permissions and free space.").arg(targetPath);
        return false;
    }

    if (QFile::exists(targetPath)) {
        if (!QFile::remove(targetPath)) {
            QFile::remove(tmpPath);
            if (errorOut) *errorOut = QObject::tr("Could not replace existing file at %1.").arg(targetPath);
            return false;
        }
    }

    if (!QFile::rename(tmpPath, targetPath)) {
        QFile::remove(tmpPath);
        if (errorOut) *errorOut = QObject::tr("Failed to finalize exported file at %1.").arg(targetPath);
        return false;
    }

    HETA_LOG_INFO("Storage", QString("Exported video to %1").arg(targetPath));
    if (finalOutPath) *finalOutPath = targetPath;
    return true;
}

QString StorageManager::createRawRecordingTempPath(const QString& baseFolder, const QString& format) {
    QDir().mkpath(baseFolder);
    const QString ext = (format == "mkv") ? QStringLiteral("mkv") : QStringLiteral("mp4");
    return QDir(baseFolder).filePath(FormatUtils::formatTimestampFilename(QStringLiteral("HetaRecord"), ext));
}

QString StorageManager::thumbnailCachePathFor(const QString& videoPath) {
    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cacheDir.isEmpty()) {
        cacheDir = QDir::homePath() + "/.cache/HetaRecord";
    }
    cacheDir = QDir(cacheDir).filePath(QStringLiteral("thumbnails"));
    QDir().mkpath(cacheDir);
    const QByteArray hash = QCryptographicHash::hash(videoPath.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QDir(cacheDir).filePath(QString::fromLatin1(hash) + QStringLiteral(".jpg"));
}
