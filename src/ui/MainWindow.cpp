#include "ui/MainWindow.h"
#include "audio/AudioFactory.h"
#include "capture/CaptureFactory.h"
#include "settings/AppSettings.h"
#include "ui/IconHelper.h"
#include "ui/ThemeManager.h"
#include "ui/dialogs/CompletionDialog.h"
#include "ui/dialogs/ExportDialog.h"
#include "ui/dialogs/PlayerDialog.h"
#include "ui/pages/AboutPage.h"
#include "ui/pages/HomePage.h"
#include "ui/pages/RecorderPage.h"
#include "ui/pages/RecordingsPage.h"
#include "ui/pages/SettingsPage.h"
#include "utilities/Logger.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("Heta Record"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/app-logo.svg")));
    resize(1140, 730);
    setMinimumSize(900, 600);

    m_capture = CaptureFactory::createBackend(this);
    m_audio = AudioFactory::createBackend(this);
    m_session = std::make_unique<RecordingSession>(m_capture.get(), m_audio.get(), this);
    m_library = std::make_unique<RecordingLibrary>(this);
    m_library->refresh();

    auto* central = new QWidget(this);
    auto* root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Sidebar
    auto* sidebar = new QWidget(central);
    sidebar->setObjectName(QStringLiteral("Sidebar"));
    sidebar->setFixedWidth(216);
    auto* sideLay = new QVBoxLayout(sidebar);
    sideLay->setContentsMargins(12, 16, 12, 16);
    sideLay->setSpacing(6);

    auto* brandRow = new QHBoxLayout();
    brandRow->setSpacing(10);
    auto* logoLbl = new QLabel(sidebar);
    logoLbl->setPixmap(QPixmap(QStringLiteral(":/icons/app-logo.svg")).scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    auto* brandName = new QLabel(QStringLiteral("Heta Record"), sidebar);
    brandName->setObjectName(QStringLiteral("SectionTitle"));
    brandRow->addWidget(logoLbl);
    brandRow->addWidget(brandName);
    brandRow->addStretch();
    sideLay->addLayout(brandRow);
    sideLay->addSpacing(12);

    const QStringList navLabels = {
        tr("Home"),
        tr("Recorder"),
        tr("Recordings"),
        tr("Settings"),
        tr("About Heta Record")
    };

    for (int i = 0; i < navLabels.size(); ++i) {
        auto* btn = new QPushButton(navLabels.at(i), sidebar);
        btn->setObjectName(QStringLiteral("NavButton"));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setProperty("active", i == 0);
        sideLay->addWidget(btn);
        m_navButtons.append(btn);
        connect(btn, &QPushButton::clicked, this, [this, i]() { switchToPage(i); });
    }

    sideLay->addStretch();

    m_themeToggleBtn = new QPushButton(sidebar);
    m_themeToggleBtn->setCursor(Qt::PointingHandCursor);
    sideLay->addWidget(m_themeToggleBtn);
    connect(m_themeToggleBtn, &QPushButton::clicked, this, &MainWindow::toggleTheme);

    root->addWidget(sidebar);

    // Pages
    m_stack = new QStackedWidget(central);
    m_homePage = new HomePage(m_library.get(), m_stack);
    m_recorderPage = new RecorderPage(m_capture.get(), m_audio.get(), m_session.get(), m_stack);
    m_recordingsPage = new RecordingsPage(m_library.get(), m_stack);
    m_settingsPage = new SettingsPage(m_audio.get(), m_stack);
    m_aboutPage = new AboutPage(m_capture.get(), m_audio.get(), m_stack);

    m_stack->addWidget(m_homePage);
    m_stack->addWidget(m_recorderPage);
    m_stack->addWidget(m_recordingsPage);
    m_stack->addWidget(m_settingsPage);
    m_stack->addWidget(m_aboutPage);
    root->addWidget(m_stack, 1);

    setCentralWidget(central);

    // Wire cross-page interactions
    connect(m_homePage, &HomePage::startRecordingRequested, this, [this]() {
        switchToPage(1);
        m_recorderPage->triggerQuickStart();
    });
    connect(m_homePage, &HomePage::openRecorderRequested, this, [this]() { switchToPage(1); });
    connect(m_homePage, &HomePage::openSettingsRequested, this, [this]() { switchToPage(3); });
    connect(m_homePage, &HomePage::playRecordingRequested, this, &MainWindow::playRecording);
    connect(m_homePage, &HomePage::openFolderRequested, this, &MainWindow::openFileInFolder);

    connect(m_recorderPage, &RecorderPage::configurationChanged, this, &MainWindow::refreshHomeDashboard);
    connect(m_library.get(), &RecordingLibrary::libraryUpdated, this, &MainWindow::refreshHomeDashboard);

    connect(m_recordingsPage, &RecordingsPage::playRequested, this, &MainWindow::playRecording);
    connect(m_recordingsPage, &RecordingsPage::openFolderRequested, this, &MainWindow::openFileInFolder);
    connect(m_recordingsPage, &RecordingsPage::exportAgainRequested, this, &MainWindow::exportRecordingAgain);
    connect(m_recordingsPage, &RecordingsPage::enhanceAgainRequested, this, &MainWindow::enhanceRecordingAgain);

    connect(m_settingsPage, &SettingsPage::defaultsApplied, this, [this]() {
        m_recorderPage->applySettingsDefaults();
        refreshHomeDashboard();
    });

    connect(m_session.get(), &RecordingSession::sessionStopped, this, &MainWindow::onSessionStopped);

    connect(&AppSettings::instance(), &AppSettings::themeChanged, this, &MainWindow::onThemeOrScaleChanged);
    connect(&AppSettings::instance(), &AppSettings::uiScaleChanged, this, &MainWindow::onThemeOrScaleChanged);

    updateSidebarIcons();
    refreshHomeDashboard();
    switchToPage(0);
}

MainWindow::~MainWindow() = default;

void MainWindow::closeEvent(QCloseEvent* event) {
    if (m_session && m_session->state() != RecordingState::Idle) {
        const auto ans = QMessageBox::question(
            this,
            tr("Recording In Progress"),
            tr("A recording is currently active. Stop and save it before closing Heta Record?"),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Yes);
        if (ans != QMessageBox::Yes) {
            event->ignore();
            return;
        }
        m_session->stop();
    }
    event->accept();
}

void MainWindow::switchToPage(int index) {
    if (index < 0 || index >= m_stack->count()) return;
    m_stack->setCurrentIndex(index);
    for (int i = 0; i < m_navButtons.size(); ++i) {
        m_navButtons[i]->setProperty("active", i == index);
        m_navButtons[i]->style()->unpolish(m_navButtons[i]);
        m_navButtons[i]->style()->polish(m_navButtons[i]);
    }
    if (index == 0) {
        refreshHomeDashboard();
    } else if (index == 2) {
        m_library->refresh();
    }
}

void MainWindow::toggleTheme() {
    auto& s = AppSettings::instance();
    s.setTheme(s.theme() == AppTheme::Dark ? AppTheme::Light : AppTheme::Dark);
    m_settingsPage->syncFromSettings();
}

void MainWindow::onThemeOrScaleChanged() {
    const auto& s = AppSettings::instance();
    ThemeManager::applyToApplication(qApp, s.theme(), s.uiScale());
    updateSidebarIcons();
    m_homePage->updateIcons();
    m_recorderPage->updateIcons();
    m_recordingsPage->updateIcons();
}

void MainWindow::updateSidebarIcons() {
    const AppTheme t = AppSettings::instance().theme();
    const QStringList iconNames = {
        QStringLiteral("home.svg"),
        QStringLiteral("recorder.svg"),
        QStringLiteral("recordings.svg"),
        QStringLiteral("settings.svg"),
        QStringLiteral("about.svg")
    };
    for (int i = 0; i < m_navButtons.size() && i < iconNames.size(); ++i) {
        m_navButtons[i]->setIcon(IconHelper::themedIcon(iconNames.at(i), t, 18));
        m_navButtons[i]->setIconSize(QSize(18, 18));
    }

    if (t == AppTheme::Dark) {
        m_themeToggleBtn->setText(tr("  Light Theme"));
        m_themeToggleBtn->setIcon(IconHelper::themedIcon("sun.svg", t, 16));
    } else {
        m_themeToggleBtn->setText(tr("  Dark Theme"));
        m_themeToggleBtn->setIcon(IconHelper::themedIcon("moon.svg", t, 16));
    }
}

void MainWindow::refreshHomeDashboard() {
    m_homePage->refreshDashboard(
        m_session ? m_session->state() : RecordingState::Idle,
        m_recorderPage->activeSource(),
        m_recorderPage->selectedResolutionHeight(),
        m_recorderPage->selectedFps(),
        m_recorderPage->isDesktopAudioEnabled(),
        m_recorderPage->isWindowAudioEnabled());
}

void MainWindow::onSessionStopped(const QString& outputPath, bool unexpected, const QString& message) {
    refreshHomeDashboard();

    if (outputPath.isEmpty() || !QFileInfo::exists(outputPath)) {
        if (unexpected && !message.isEmpty()) {
            QMessageBox::warning(this, tr("Recording Stopped"), message);
        }
        return;
    }

    // Preserve original in library immediately
    m_library->registerFile(outputPath);

    if (unexpected && !message.isEmpty()) {
        QMessageBox::information(this, tr("Recording Saved"), message);
    }

    // Step 8: Post-recording completion & enhancement screen
    CompletionDialog compDlg(outputPath, true, this);
    if (compDlg.exec() != QDialog::Accepted) {
        return;
    }

    const QString fileToExport = compDlg.resultingFilePath();
    if (compDlg.wasEnhanced()) {
        m_library->registerFile(fileToExport);
    }

    // Step 9: Export & storage management dialog
    ExportDialog expDlg(fileToExport, this);
    if (expDlg.exec() == QDialog::Accepted && !expDlg.exportedFilePath().isEmpty()) {
        m_library->registerFile(expDlg.exportedFilePath());
        QMessageBox::information(
            this,
            tr("Export Complete"),
            tr("Video saved successfully to:\n%1").arg(expDlg.exportedFilePath()));
    }
}

void MainWindow::openFileInFolder(const QString& filePath) {
    const QFileInfo fi(filePath);
    QDesktopServices::openUrl(QUrl::fromLocalFile(fi.absolutePath()));
}

void MainWindow::playRecording(const QString& filePath) {
    PlayerDialog dlg(filePath, this);
    dlg.exec();
}

void MainWindow::exportRecordingAgain(const QString& filePath) {
    ExportDialog dlg(filePath, this);
    if (dlg.exec() == QDialog::Accepted && !dlg.exportedFilePath().isEmpty()) {
        m_library->registerFile(dlg.exportedFilePath());
        QMessageBox::information(
            this,
            tr("Export Complete"),
            tr("Video exported to:\n%1").arg(dlg.exportedFilePath()));
    }
}

void MainWindow::enhanceRecordingAgain(const QString& filePath) {
    CompletionDialog compDlg(filePath, false, this);
    if (compDlg.exec() != QDialog::Accepted) return;

    const QString enhancedPath = compDlg.resultingFilePath();
    m_library->registerFile(enhancedPath);

    ExportDialog expDlg(enhancedPath, this);
    if (expDlg.exec() == QDialog::Accepted && !expDlg.exportedFilePath().isEmpty()) {
        m_library->registerFile(expDlg.exportedFilePath());
        QMessageBox::information(
            this,
            tr("Enhanced Video Exported"),
            tr("Enhanced video saved to:\n%1").arg(expDlg.exportedFilePath()));
    }
}
