#pragma once

#include <QString>

class StorageManager {
public:
    static bool exportVideoFile(const QString& sourcePath,
                                const QString& destFolder,
                                const QString& fileName,
                                bool allowOverwrite,
                                QString* finalOutPath,
                                QString* errorOut);

    static QString createRawRecordingTempPath(const QString& baseFolder, const QString& format);
    static QString thumbnailCachePathFor(const QString& videoPath);
};
