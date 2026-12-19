#pragma once

#include "audio/IAudioBackend.h"
#include "capture/ICaptureBackend.h"
#include "recorder/RecordingSession.h"
#include "storage/RecordingLibrary.h"
#include <QList>
#include <QMainWindow>
#include <memory>

class AboutPage;
class HomePage;
class QPushButton;
class QStackedWidget;
class RecorderPage;
class RecordingsPage;
class SettingsPage;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void switchToPage(int index);
    void onThemeOrScaleChanged();
    void toggleTheme();
    void onSessionStopped(const QString& outputPath, bool unexpected, const QString& message);
    void openFileInFolder(const QString& filePath);
    void playRecording(const QString& filePath);
    void exportRecordingAgain(const QString& filePath);
    void enhanceRecordingAgain(const QString& filePath);
    void refreshHomeDashboard();

private:
    void updateSidebarIcons();

    std::unique_ptr<ICaptureBackend> m_capture;
    std::unique_ptr<IAudioBackend> m_audio;
    std::unique_ptr<RecordingSession> m_session;
    std::unique_ptr<RecordingLibrary> m_library;

    QStackedWidget* m_stack = nullptr;
    QList<QPushButton*> m_navButtons;
    QPushButton* m_themeToggleBtn = nullptr;

    HomePage* m_homePage = nullptr;
    RecorderPage* m_recorderPage = nullptr;
    RecordingsPage* m_recordingsPage = nullptr;
    SettingsPage* m_settingsPage = nullptr;
    AboutPage* m_aboutPage = nullptr;
};
