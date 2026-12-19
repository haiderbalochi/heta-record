#include "storage/RecordingLibrary.h"
#include "settings/AppSettings.h"
#include "storage/StorageManager.h"
#include "utilities/DiskUtils.h"
#include "utilities/Logger.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>

RecordingLibrary::RecordingLibrary(QObject* parent) : QObject(parent) {}

QString RecordingLibrary::indexFilePath() const {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dir.isEmpty()) dir = QDir::homePath() + "/.local/share/HetaRecord";
    QDir().mkpath(dir);
    return QDir(dir).filePath(QStringLiteral("recordings_index.json"));
}

QStringList RecordingLibrary::loadTrackedPaths() const {
    QFile f(indexFilePath());
    if (!f.open(QIODevice::ReadOnly)) return {};
    const auto doc = QJsonDocument::fromJson(f.readAll());
    QStringList res;
    for (const auto& val : doc.array()) {
        const QString p = val.toString();
        if (!p.isEmpty()) res.append(p);
    }
    return res;
}

void RecordingLibrary::saveTrackedPaths(const QStringList& paths) const {
    QJsonArray arr;
    for (const QString& p : paths) {
        arr.append(p);
    }
    QFile f(indexFilePath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }
}

void RecordingLibrary::ensureThumbnail(RecordingItem& item) {
    const QString thumbPath = StorageManager::thumbnailCachePathFor(item.meta.filePath);
    if (!QFile::exists(thumbPath)) {
        const QImage thumb = VideoProbe::extractThumbnail(item.meta.filePath, 320);
        if (!thumb.isNull()) {
            thumb.save(thumbPath, "JPEG", 82);
        }
    }
    if (QFile::exists(thumbPath)) {
        item.thumbnailPath = thumbPath;
    }
}

void RecordingLibrary::registerFile(const QString& filePath) {
    if (filePath.isEmpty() || !QFile::exists(filePath)) return;
    QStringList tracked = loadTrackedPaths();
    const QString canon = QFileInfo(filePath).absoluteFilePath();
    if (!tracked.contains(canon)) {
        tracked.prepend(canon);
        saveTrackedPaths(tracked);
    }
    refresh();
}

void RecordingLibrary::refresh() {
    m_items.clear();
    QSet<QString> seen;
    QStringList candidatePaths;

    const QStringList folders = {
        AppSettings::instance().defaultSaveFolder(),
        AppSettings::instance().preferredExportFolder()
    };

    for (const QString& folder : folders) {
        if (folder.isEmpty()) continue;
        QDir dir(folder);
        if (!dir.exists()) continue;
        const auto files = dir.entryInfoList(QStringList() << "*.mp4" << "*.mkv", QDir::Files, QDir::Time);
        for (const QFileInfo& fi : files) {
            const QString abs = fi.absoluteFilePath();
            if (!seen.contains(abs)) {
                seen.insert(abs);
                candidatePaths.append(abs);
            }
        }
    }

    QStringList validTracked;
    for (const QString& p : loadTrackedPaths()) {
        if (QFile::exists(p)) {
            validTracked.append(p);
            if (!seen.contains(p)) {
                seen.insert(p);
                candidatePaths.append(p);
            }
        }
    }
    saveTrackedPaths(validTracked);

    for (const QString& path : candidatePaths) {
        RecordingItem item;
        item.meta = VideoProbe::probeFile(path);
        if (item.meta.valid) {
            ensureThumbnail(item);
            m_items.append(item);
        }
    }

    std::sort(m_items.begin(), m_items.end(), [](const RecordingItem& a, const RecordingItem& b) {
        return a.meta.createdAt > b.meta.createdAt;
    });

    emit libraryUpdated();
}

RecordingItem RecordingLibrary::lastRecording() const {
    if (m_items.isEmpty()) return {};
    return m_items.first();
}

bool RecordingLibrary::renameRecording(const QString& filePath, const QString& newBaseName, QString* newPathOut, QString* errorOut) {
    QFileInfo fi(filePath);
    if (!fi.exists()) {
        if (errorOut) *errorOut = tr("Original file not found.");
        return false;
    }
    const QString clean = DiskUtils::sanitizeFilename(newBaseName);
    QString targetName = clean;
    const QString ext = fi.suffix();
    if (!ext.isEmpty() && !targetName.endsWith("." + ext, Qt::CaseInsensitive)) {
        targetName += "." + ext;
    }
    const QString newPath = fi.dir().filePath(targetName);
    if (newPath == fi.absoluteFilePath()) {
        if (newPathOut) *newPathOut = newPath;
        return true;
    }
    if (QFile::exists(newPath)) {
        if (errorOut) *errorOut = tr("A file with that name already exists.");
        return false;
    }
    if (!QFile::rename(filePath, newPath)) {
        if (errorOut) *errorOut = tr("Failed to rename file. Check permissions.");
        return false;
    }

    QStringList tracked = loadTrackedPaths();
    for (QString& p : tracked) {
        if (p == fi.absoluteFilePath()) p = newPath;
    }
    saveTrackedPaths(tracked);

    if (newPathOut) *newPathOut = newPath;
    HETA_LOG_INFO("Library", QString("Renamed recording %1 -> %2").arg(filePath, newPath));
    refresh();
    return true;
}

bool RecordingLibrary::deleteRecording(const QString& filePath, QString* errorOut) {
    if (!QFile::exists(filePath)) {
        if (errorOut) *errorOut = tr("File no longer exists.");
        return false;
    }
    if (!QFile::remove(filePath)) {
        if (errorOut) *errorOut = tr("Could not delete file. Check permissions.");
        return false;
    }
    const QString thumb = StorageManager::thumbnailCachePathFor(filePath);
    QFile::remove(thumb);

    QStringList tracked = loadTrackedPaths();
    tracked.removeAll(QFileInfo(filePath).absoluteFilePath());
    saveTrackedPaths(tracked);

    HETA_LOG_INFO("Library", QString("Deleted recording %1").arg(filePath));
    refresh();
    return true;
}
