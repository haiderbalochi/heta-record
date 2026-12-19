#pragma once

#include "storage/VideoProbe.h"
#include <QList>
#include <QObject>
#include <QPixmap>
#include <QString>

struct RecordingItem {
    VideoMetadata meta;
    QString thumbnailPath;
};

class RecordingLibrary : public QObject {
    Q_OBJECT
public:
    explicit RecordingLibrary(QObject* parent = nullptr);

    void refresh();
    void registerFile(const QString& filePath);
    bool renameRecording(const QString& filePath, const QString& newBaseName, QString* newPathOut, QString* errorOut);
    bool deleteRecording(const QString& filePath, QString* errorOut);

    QList<RecordingItem> items() const { return m_items; }
    RecordingItem lastRecording() const;

signals:
    void libraryUpdated();

private:
    QString indexFilePath() const;
    QStringList loadTrackedPaths() const;
    void saveTrackedPaths(const QStringList& paths) const;
    void ensureThumbnail(RecordingItem& item);

    QList<RecordingItem> m_items;
};
