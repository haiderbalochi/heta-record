#pragma once

#include <QString>

namespace DiskUtils {

struct DiskCheckResult {
    bool ok = false;
    qint64 availableBytes = 0;
    QString errorMessage;
};

qint64 availableSpaceBytes(const QString& directoryPath);
bool isDirectoryWritable(const QString& directoryPath, QString* errorOut = nullptr);
DiskCheckResult validateOutputDirectory(const QString& directoryPath, qint64 minRequiredBytes = 50LL * 1024 * 1024);
QString sanitizeFilename(const QString& name);

} // namespace DiskUtils
