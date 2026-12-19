#include "utilities/DiskUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStorageInfo>

namespace DiskUtils {

qint64 availableSpaceBytes(const QString& directoryPath) {
    QString checkPath = directoryPath;
    QFileInfo fi(checkPath);
    while (!checkPath.isEmpty() && !fi.exists()) {
        QDir parent(checkPath);
        if (!parent.cdUp()) break;
        checkPath = parent.absolutePath();
        fi.setFile(checkPath);
    }
    QStorageInfo storage(checkPath.isEmpty() ? QDir::homePath() : checkPath);
    if (!storage.isValid() || !storage.isReady()) {
        return -1;
    }
    return storage.bytesAvailable();
}

bool isDirectoryWritable(const QString& directoryPath, QString* errorOut) {
    if (directoryPath.trimmed().isEmpty()) {
        if (errorOut) *errorOut = QObject::tr("Folder path cannot be empty.");
        return false;
    }
    QDir dir(directoryPath);
    if (!dir.exists()) {
        if (!dir.mkpath(".")) {
            if (errorOut) *errorOut = QObject::tr("Unable to create folder: %1").arg(directoryPath);
            return false;
        }
    }
    QFileInfo info(dir.absolutePath());
    if (!info.isDir()) {
        if (errorOut) *errorOut = QObject::tr("Path is not a directory: %1").arg(directoryPath);
        return false;
    }
    const QString probeFile = dir.filePath(QStringLiteral(".heta_write_test.tmp"));
    QFile f(probeFile);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = QObject::tr("No write permission in folder: %1").arg(directoryPath);
        return false;
    }
    f.close();
    f.remove();
    return true;
}

DiskCheckResult validateOutputDirectory(const QString& directoryPath, qint64 minRequiredBytes) {
    DiskCheckResult res;
    QString err;
    if (!isDirectoryWritable(directoryPath, &err)) {
        res.ok = false;
        res.errorMessage = err;
        return res;
    }
    res.availableBytes = availableSpaceBytes(directoryPath);
    if (res.availableBytes >= 0 && res.availableBytes < minRequiredBytes) {
        res.ok = false;
        res.errorMessage = QObject::tr("Insufficient disk space in %1.").arg(directoryPath);
        return res;
    }
    res.ok = true;
    return res;
}

QString sanitizeFilename(const QString& name) {
    QString cleaned = name.trimmed();
    cleaned.replace(QRegularExpression(R"([\\/:*?"<>|])"), "_");
    while (cleaned.endsWith('.')) {
        cleaned.chop(1);
    }
    if (cleaned.isEmpty()) {
        cleaned = QStringLiteral("HetaRecord_Video");
    }
    return cleaned;
}

} // namespace DiskUtils
