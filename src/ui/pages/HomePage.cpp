#include "ui/pages/HomePage.h"
#include "settings/AppSettings.h"
#include "ui/IconHelper.h"
#include "utilities/DiskUtils.h"
#include "utilities/FormatUtils.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QStorageInfo>
#include <QVBoxLayout>

HomePage::HomePage(RecordingLibrary* library, QWidget* parent)
    : QWidget(parent), m_library(library) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 24, 24, 24);
    root->setSpacing(18);

    // Welcome Header
    auto* headerRow = new QHBoxLayout();
    auto* welcomeCol = new QVBoxLayout();
    auto* titleLbl = new QLabel(tr("Welcome to Heta Record"), this);
    titleLbl->setObjectName(QStringLiteral("PageTitle"));
    auto* subLbl = new QLabel(tr("Lightweight, focused screen & window recording built for everyday and low-end PCs."), this);
    subLbl->setObjectName(QStringLiteral("MutedText"));
    welcomeCol->addWidget(titleLbl);
    welcomeCol->addWidget(subLbl);
    headerRow->addLayout(welcomeCol, 1);

    m_quickSettingsBtn = new QPushButton(tr("Quick Settings"), this);
    headerRow->addWidget(m_quickSettingsBtn);
    root->addLayout(headerRow);

    // Hero Action Card
    auto* heroCard = new QFrame(this);
    heroCard->setObjectName(QStringLiteral("Card"));
    auto* heroLayout = new QHBoxLayout(heroCard);
    heroLayout->setContentsMargins(20, 20, 20, 20);
    heroLayout->setSpacing(16);

    auto* heroText = new QVBoxLayout();
    auto* heroTitle = new QLabel(tr("Ready to capture"), heroCard);
    heroTitle->setObjectName(QStringLiteral("SectionTitle"));
    auto* heroDesc = new QLabel(tr("Select a specific application window or monitor display, configure independent audio, and record clean MP4 video."), heroCard);
    heroDesc->setObjectName(QStringLiteral("MutedText"));
    heroDesc->setWordWrap(true);
    heroText->addWidget(heroTitle);
    heroText->addWidget(heroDesc);
    heroLayout->addLayout(heroText, 1);

    m_bigStartBtn = new QPushButton(tr("  Start Recording"), heroCard);
    m_bigStartBtn->setObjectName(QStringLiteral("PrimaryButton"));
    m_bigStartBtn->setMinimumSize(210, 48);
    heroLayout->addWidget(m_bigStartBtn);
    root->addWidget(heroCard);

    // Dashboard Grid
    auto* grid = new QGridLayout();
    grid->setSpacing(14);

    // Card 1: Current Status
    auto* statusCard = new QFrame(this);
    statusCard->setObjectName(QStringLiteral("Card"));
    auto* statusLay = new QVBoxLayout(statusCard);
    statusLay->setContentsMargins(16, 16, 16, 16);
    statusLay->setSpacing(6);
    auto* stHead = new QLabel(tr("Recording Status"), statusCard);
    stHead->setObjectName(QStringLiteral("MutedText"));
    m_statusValue = new QLabel(tr("Idle — Ready"), statusCard);
    m_statusValue->setObjectName(QStringLiteral("SectionTitle"));
    m_statusValue->setWordWrap(true);
    auto* openRecBtn = new QPushButton(tr("Open Recorder Studio"), statusCard);
    statusLay->addWidget(stHead);
    statusLay->addWidget(m_statusValue);
    statusLay->addStretch();
    statusLay->addWidget(openRecBtn, 0, Qt::AlignLeft);

    // Card 2: Current Configuration
    auto* cfgCard = new QFrame(this);
    cfgCard->setObjectName(QStringLiteral("Card"));
    auto* cfgLay = new QVBoxLayout(cfgCard);
    cfgLay->setContentsMargins(16, 16, 16, 16);
    cfgLay->setSpacing(6);
    auto* cfgHead = new QLabel(tr("Current Configuration"), cfgCard);
    cfgHead->setObjectName(QStringLiteral("MutedText"));
    m_configValue = new QLabel(cfgCard);
    m_configValue->setWordWrap(true);
    cfgLay->addWidget(cfgHead);
    cfgLay->addWidget(m_configValue);
    cfgLay->addStretch();

    // Card 3: Available Disk Space
    auto* diskCard = new QFrame(this);
    diskCard->setObjectName(QStringLiteral("Card"));
    auto* diskLay = new QVBoxLayout(diskCard);
    diskLay->setContentsMargins(16, 16, 16, 16);
    diskLay->setSpacing(8);
    auto* diskHead = new QLabel(tr("Available Disk Space"), diskCard);
    diskHead->setObjectName(QStringLiteral("MutedText"));
    m_diskValue = new QLabel(diskCard);
    m_diskValue->setWordWrap(true);
    m_diskBar = new QProgressBar(diskCard);
    m_diskBar->setRange(0, 100);
    diskLay->addWidget(diskHead);
    diskLay->addWidget(m_diskValue);
    diskLay->addWidget(m_diskBar);
    diskLay->addStretch();

    // Card 4: Last Recording
    auto* lastCard = new QFrame(this);
    lastCard->setObjectName(QStringLiteral("Card"));
    auto* lastLay = new QVBoxLayout(lastCard);
    lastLay->setContentsMargins(16, 16, 16, 16);
    lastLay->setSpacing(6);
    auto* lastHead = new QLabel(tr("Last Recording"), lastCard);
    lastHead->setObjectName(QStringLiteral("MutedText"));
    m_lastRecTitle = new QLabel(tr("No recordings yet"), lastCard);
    m_lastRecTitle->setObjectName(QStringLiteral("SectionTitle"));
    m_lastRecTitle->setWordWrap(true);
    m_lastRecDetails = new QLabel(tr("Your latest captured or exported video will appear here."), lastCard);
    m_lastRecDetails->setObjectName(QStringLiteral("MutedText"));
    m_lastRecDetails->setWordWrap(true);

    auto* lastBtnRow = new QHBoxLayout();
    m_lastPlayBtn = new QPushButton(tr("Play"), lastCard);
    m_lastFolderBtn = new QPushButton(tr("Open Folder"), lastCard);
    m_lastPlayBtn->setEnabled(false);
    m_lastFolderBtn->setEnabled(false);
    lastBtnRow->addWidget(m_lastPlayBtn);
    lastBtnRow->addWidget(m_lastFolderBtn);
    lastBtnRow->addStretch();

    lastLay->addWidget(lastHead);
    lastLay->addWidget(m_lastRecTitle);
    lastLay->addWidget(m_lastRecDetails);
    lastLay->addStretch();
    lastLay->addLayout(lastBtnRow);

    grid->addWidget(statusCard, 0, 0);
    grid->addWidget(cfgCard, 0, 1);
    grid->addWidget(diskCard, 1, 0);
    grid->addWidget(lastCard, 1, 1);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    root->addLayout(grid, 1);

    updateIcons();

    connect(m_bigStartBtn, &QPushButton::clicked, this, &HomePage::startRecordingRequested);
    connect(openRecBtn, &QPushButton::clicked, this, &HomePage::openRecorderRequested);
    connect(m_quickSettingsBtn, &QPushButton::clicked, this, &HomePage::openSettingsRequested);
    connect(m_lastPlayBtn, &QPushButton::clicked, this, [this]() {
        if (!m_lastFilePath.isEmpty()) emit playRecordingRequested(m_lastFilePath);
    });
    connect(m_lastFolderBtn, &QPushButton::clicked, this, [this]() {
        if (!m_lastFilePath.isEmpty()) emit openFolderRequested(m_lastFilePath);
    });
}

void HomePage::updateIcons() {
    const AppTheme t = AppSettings::instance().theme();
    m_bigStartBtn->setIcon(IconHelper::coloredIcon("record.svg", Qt::white, 20));
    m_quickSettingsBtn->setIcon(IconHelper::themedIcon("settings.svg", t, 16));
    m_lastPlayBtn->setIcon(IconHelper::themedIcon("play.svg", t, 14));
    m_lastFolderBtn->setIcon(IconHelper::themedIcon("folder.svg", t, 14));
}

void HomePage::refreshDashboard(RecordingState state,
                                const CaptureSourceInfo& activeSource,
                                int resolutionHeight,
                                int fps,
                                bool desktopAudio,
                                bool windowAudio) {
    switch (state) {
    case RecordingState::Idle:
        m_statusValue->setText(tr("Idle — Ready to Record"));
        m_bigStartBtn->setEnabled(true);
        break;
    case RecordingState::Recording:
        m_statusValue->setText(tr("Recording Active (%1)").arg(activeSource.name));
        m_bigStartBtn->setEnabled(false);
        break;
    case RecordingState::Paused:
        m_statusValue->setText(tr("Recording Paused (%1)").arg(activeSource.name));
        m_bigStartBtn->setEnabled(false);
        break;
    }

    const QString srcText = activeSource.isValid() ? activeSource.name : tr("No source selected yet");
    const QString audioText = (desktopAudio && windowAudio) ? tr("Desktop + Window Audio")
                              : desktopAudio              ? tr("Desktop Audio Only")
                              : windowAudio               ? tr("Window Audio Only")
                                                          : tr("Audio Muted");
    const auto& s = AppSettings::instance();
    m_configValue->setText(
        tr("Source: %1\nVideo: %2p @ %3 FPS (%4)\nAudio: %5\nMode: %6")
            .arg(srcText)
            .arg(resolutionHeight)
            .arg(fps)
            .arg(s.videoFormat().toUpper(), audioText,
                 s.lowResourceMode() ? tr("Low Resource Mode ON") : tr("Standard Mode")));

    const QString folder = s.defaultSaveFolder();
    QStorageInfo storage(folder);
    const qint64 avail = DiskUtils::availableSpaceBytes(folder);
    const qint64 total = storage.isValid() ? storage.bytesTotal() : -1;
    if (avail >= 0 && total > 0) {
        const int usedPct = static_cast<int>(((total - avail) * 100LL) / total);
        m_diskBar->setValue(usedPct);
        m_diskValue->setText(tr("%1 free of %2\nSave folder: %3")
                                 .arg(FormatUtils::formatBytes(avail), FormatUtils::formatBytes(total), folder));
    } else {
        m_diskBar->setValue(0);
        m_diskValue->setText(tr("Save folder: %1").arg(folder));
    }

    if (m_library) {
        const auto last = m_library->lastRecording();
        if (last.meta.valid) {
            m_lastFilePath = last.meta.filePath;
            m_lastRecTitle->setText(last.meta.fileName);
            m_lastRecDetails->setText(
                tr("%1x%2  •  %3  •  %4")
                    .arg(last.meta.width)
                    .arg(last.meta.height)
                    .arg(FormatUtils::formatDurationMs(last.meta.durationMs),
                         FormatUtils::formatBytes(last.meta.fileSizeBytes)));
            m_lastPlayBtn->setEnabled(true);
            m_lastFolderBtn->setEnabled(true);
        } else {
            m_lastFilePath.clear();
            m_lastRecTitle->setText(tr("No recordings yet"));
            m_lastRecDetails->setText(tr("Your latest captured or exported video will appear here."));
            m_lastPlayBtn->setEnabled(false);
            m_lastFolderBtn->setEnabled(false);
        }
    }
}
