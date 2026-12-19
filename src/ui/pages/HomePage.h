#pragma once

#include "recorder/RecordingSession.h"
#include "storage/RecordingLibrary.h"
#include <QWidget>

class QLabel;
class QProgressBar;
class QPushButton;

class HomePage : public QWidget {
    Q_OBJECT
public:
    explicit HomePage(RecordingLibrary* library, QWidget* parent = nullptr);

    void refreshDashboard(RecordingState state,
                          const CaptureSourceInfo& activeSource,
                          int resolutionHeight,
                          int fps,
                          bool desktopAudio,
                          bool windowAudio);
    void updateIcons();

signals:
    void startRecordingRequested();
    void openRecorderRequested();
    void openSettingsRequested();
    void playRecordingRequested(const QString& filePath);
    void openFolderRequested(const QString& filePath);

private:
    RecordingLibrary* m_library = nullptr;
    QPushButton* m_bigStartBtn = nullptr;
    QPushButton* m_quickSettingsBtn = nullptr;
    QLabel* m_statusValue = nullptr;
    QLabel* m_configValue = nullptr;
    QLabel* m_diskValue = nullptr;
    QProgressBar* m_diskBar = nullptr;
    QLabel* m_lastRecTitle = nullptr;
    QLabel* m_lastRecDetails = nullptr;
    QPushButton* m_lastPlayBtn = nullptr;
    QPushButton* m_lastFolderBtn = nullptr;
    QString m_lastFilePath;
};
