#pragma once

#include <QDateTime>
#include <QImage>
#include <QString>

struct VideoMetadata {
    bool valid = false;
    QString filePath;
    QString fileName;
    int width = 0;
    int height = 0;
    double fps = 0.0;
    qint64 durationMs = 0;
    qint64 fileSizeBytes = 0;
    QDateTime createdAt;
    QString videoCodec;
    bool hasAudio = false;
};

class VideoProbe {
public:
    static VideoMetadata probeFile(const QString& filePath);
    static QImage extractThumbnail(const QString& filePath, int maxWidth = 320);
};
