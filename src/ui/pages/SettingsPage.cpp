#include "ui/pages/SettingsPage.h"
#include "encoder/HardwareEncoderDetector.h"
#include "settings/AppSettings.h"
#include "utilities/CaptureDiagnostics.h"
#include "utilities/Logger.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

SettingsPage::SettingsPage(IAudioBackend* audio, QWidget* parent)
    : QWidget(parent), m_audio(audio) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 24, 24, 24);
    root->setSpacing(14);

    auto* titleLbl = new QLabel(tr("Settings"), this);
    titleLbl->setObjectName(QStringLiteral("PageTitle"));
    root->addWidget(titleLbl);

    auto* tabs = new QTabWidget(this);

    // 1. General
    auto* genTab = new QWidget(tabs);
    auto* genForm = new QFormLayout(genTab);
    genForm->setContentsMargins(18, 18, 18, 18);
    genForm->setSpacing(12);

    m_langCombo = new QComboBox(genTab);
    m_langCombo->addItem(tr("English (Default)"), QStringLiteral("en"));
    genForm->addRow(tr("Language (Translation-ready):"), m_langCombo);

    auto* folderRow = new QHBoxLayout();
    m_saveFolderEdit = new QLineEdit(genTab);
    auto* browseBtn = new QPushButton(tr("Browse..."), genTab);
    folderRow->addWidget(m_saveFolderEdit, 1);
    folderRow->addWidget(browseBtn);
    genForm->addRow(tr("Default Save Folder:"), folderRow);

    m_startMinCheck = new QCheckBox(tr("Start Heta Record minimized"), genTab);
    m_rememberThemeCheck = new QCheckBox(tr("Remember selected theme on restart"), genTab);
    genForm->addRow(QString(), m_startMinCheck);
    genForm->addRow(QString(), m_rememberThemeCheck);
    tabs->addTab(genTab, tr("General"));

    // 2. Appearance
    auto* appTab = new QWidget(tabs);
    auto* appForm = new QFormLayout(appTab);
    appForm->setContentsMargins(18, 18, 18, 18);
    appForm->setSpacing(12);

    m_themeCombo = new QComboBox(appTab);
    m_themeCombo->addItem(tr("Dark Theme (Charcoal & Black)"), static_cast<int>(AppTheme::Dark));
    m_themeCombo->addItem(tr("Light Theme (Clean White)"), static_cast<int>(AppTheme::Light));
    appForm->addRow(tr("Theme:"), m_themeCombo);

    m_scaleCombo = new QComboBox(appTab);
    m_scaleCombo->addItem(QStringLiteral("100% (Standard)"), 1.0);
    m_scaleCombo->addItem(QStringLiteral("110% (Comfortable)"), 1.1);
    m_scaleCombo->addItem(QStringLiteral("125% (Large)"), 1.25);
    appForm->addRow(tr("Interface Scaling:"), m_scaleCombo);
    tabs->addTab(appTab, tr("Appearance"));

    // 3. Recording
    auto* recTab = new QWidget(tabs);
    auto* recForm = new QFormLayout(recTab);
    recForm->setContentsMargins(18, 18, 18, 18);
    recForm->setSpacing(12);

    m_defResCombo = new QComboBox(recTab);
    m_defResCombo->addItem(tr("360p (640x360)"), 360);
    m_defResCombo->addItem(tr("480p (854x480 - Default)"), 480);
    m_defResCombo->addItem(tr("720p HD (1280x720)"), 720);
    m_defResCombo->addItem(tr("1080p Full HD (1920x1080)"), 1080);
    recForm->addRow(tr("Default Resolution:"), m_defResCombo);

    m_defFpsCombo = new QComboBox(recTab);
    for (int f : {15, 20, 24, 30, 60}) {
        m_defFpsCombo->addItem(tr("%1 FPS").arg(f), f);
    }
    recForm->addRow(tr("Default FPS:"), m_defFpsCombo);

    m_encPrefCombo = new QComboBox(recTab);
    m_encPrefCombo->addItem(tr("Auto (Recommended)"), QStringLiteral("auto"));
    m_encPrefCombo->addItem(tr("Software H.264 (libx264)"), QStringLiteral("software"));
    m_encPrefCombo->addItem(tr("VA-API (h264_vaapi)"), QStringLiteral("h264_vaapi"));
    m_encPrefCombo->addItem(tr("Intel Quick Sync (h264_qsv)"), QStringLiteral("h264_qsv"));
    m_encPrefCombo->addItem(tr("NVIDIA NVENC (h264_nvenc)"), QStringLiteral("h264_nvenc"));
    m_encPrefCombo->addItem(tr("AMD AMF (h264_amf)"), QStringLiteral("h264_amf"));
    m_encPrefCombo->addItem(tr("Windows Media Foundation (h264_mf)"), QStringLiteral("h264_mf"));
    recForm->addRow(tr("Video Encoder:"), m_encPrefCombo);

    m_presetCombo = new QComboBox(recTab);
    m_presetCombo->addItem(tr("ultrafast (Lowest CPU - recommended for old CPUs)"), QStringLiteral("ultrafast"));
    m_presetCombo->addItem(tr("superfast (Balanced)"), QStringLiteral("superfast"));
    m_presetCombo->addItem(tr("veryfast (Higher quality, more CPU)"), QStringLiteral("veryfast"));
    m_presetCombo->addItem(tr("faster (Archive quality, high CPU)"), QStringLiteral("faster"));
    recForm->addRow(tr("x264 Preset:"), m_presetCombo);

    m_crfSpin = new QSpinBox(recTab);
    m_crfSpin->setRange(15, 35);
    m_crfSpin->setToolTip(tr("Lower CRF = higher quality & larger file; 21–23 is balanced."));
    recForm->addRow(tr("Quality (CRF 15–35):"), m_crfSpin);

    m_bitrateSpin = new QSpinBox(recTab);
    m_bitrateSpin->setRange(0, 25000);
    m_bitrateSpin->setSingleStep(500);
    m_bitrateSpin->setSpecialValueText(tr("Auto (CRF / resolution-scaled)"));
    m_bitrateSpin->setSuffix(QStringLiteral(" kbps"));
    m_bitrateSpin->setToolTip(tr("Leave at Auto for CRF quality mode (libx264), or set target kbps for CBR / hardware encoders."));
    recForm->addRow(tr("Target Bitrate:"), m_bitrateSpin);

    m_formatCombo = new QComboBox(recTab);
    m_formatCombo->addItem(tr("MP4 (Default)"), QStringLiteral("mp4"));
    m_formatCombo->addItem(tr("MKV (Matroska)"), QStringLiteral("mkv"));
    recForm->addRow(tr("Default Format:"), m_formatCombo);
    tabs->addTab(recTab, tr("Recording"));

    // 4. Audio
    auto* audTab = new QWidget(tabs);
    auto* audForm = new QFormLayout(audTab);
    audForm->setContentsMargins(18, 18, 18, 18);
    audForm->setSpacing(12);

    m_defWinAudioCheck = new QCheckBox(tr("Enable Window Audio by default (where supported)"), audTab);
    m_defDeskAudioCheck = new QCheckBox(tr("Enable Desktop Audio by default"), audTab);
    audForm->addRow(QString(), m_defWinAudioCheck);
    audForm->addRow(QString(), m_defDeskAudioCheck);

    m_defWinVolSlider = new QSlider(Qt::Horizontal, audTab);
    m_defWinVolSlider->setRange(0, 150);
    audForm->addRow(tr("Default Window Audio Volume:"), m_defWinVolSlider);

    m_defDeskVolSlider = new QSlider(Qt::Horizontal, audTab);
    m_defDeskVolSlider->setRange(0, 150);
    audForm->addRow(tr("Default Desktop Audio Volume:"), m_defDeskVolSlider);

    m_defAudioDevCombo = new QComboBox(audTab);
    m_defAudioDevCombo->addItem(tr("System Default Output Monitor"), QStringLiteral("default"));
    if (m_audio) {
        for (const auto& d : m_audio->enumerateDesktopDevices()) {
            m_defAudioDevCombo->addItem(d.name, d.id);
        }
    }
    audForm->addRow(tr("Desktop Audio Device:"), m_defAudioDevCombo);
    tabs->addTab(audTab, tr("Audio"));

    // 5. Performance
    auto* perfTab = new QWidget(tabs);
    auto* perfLay = new QVBoxLayout(perfTab);
    perfLay->setContentsMargins(18, 18, 18, 18);
    perfLay->setSpacing(12);

    auto* perfForm = new QFormLayout();
    m_lowResModeCheck = new QCheckBox(tr("Low Resource Mode (reduces preview refresh rate and window thumbnail scanning)"), perfTab);
    m_previewCheck = new QCheckBox(tr("Enable live source preview"), perfTab);
    m_bufferDepthSpin = new QSpinBox(perfTab);
    m_bufferDepthSpin->setRange(2, 16);
    m_allowHwCheck = new QCheckBox(tr("Allow hardware video encoders when detected (off by default for older integrated GPUs)"), perfTab);

    perfForm->addRow(QString(), m_lowResModeCheck);
    perfForm->addRow(QString(), m_previewCheck);
    perfForm->addRow(tr("Frame Queue Buffer Depth:"), m_bufferDepthSpin);
    perfForm->addRow(QString(), m_allowHwCheck);
    perfLay->addLayout(perfForm);

    auto* probeBtn = new QPushButton(tr("Run Hardware Encoder Detection"), perfTab);
    perfLay->addWidget(probeBtn, 0, Qt::AlignLeft);

    m_hwProbeOutput = new QPlainTextEdit(perfTab);
    m_hwProbeOutput->setReadOnly(true);
    perfLay->addWidget(m_hwProbeOutput, 1);
    tabs->addTab(perfTab, tr("Performance"));

    // 6. Advanced
    auto* advTab = new QWidget(tabs);
    auto* advLay = new QVBoxLayout(advTab);
    advLay->setContentsMargins(18, 18, 18, 18);
    advLay->setSpacing(10);

    auto* diagRow = new QHBoxLayout();
    m_diagModeCheck = new QCheckBox(tr("Capture Diagnostic Mode (save raw pre-encode PNG and verbose capture logs)"), advTab);
    auto* openDiagBtn = new QPushButton(tr("Open Diagnostics Folder"), advTab);
    diagRow->addWidget(m_diagModeCheck, 1);
    diagRow->addWidget(openDiagBtn);
    advLay->addLayout(diagRow);

    advLay->addWidget(new QLabel(tr("FFmpeg Diagnostics:"), advTab));
    m_ffmpegDiagView = new QPlainTextEdit(advTab);
    m_ffmpegDiagView->setReadOnly(true);
    m_ffmpegDiagView->setMaximumHeight(140);
    advLay->addWidget(m_ffmpegDiagView);

    auto* logHeaderRow = new QHBoxLayout();
    logHeaderRow->addWidget(new QLabel(tr("Application Log:"), advTab));
    logHeaderRow->addStretch();
    auto* clearLogBtn = new QPushButton(tr("Clear Log"), advTab);
    auto* resetBtn = new QPushButton(tr("Reset All Settings"), advTab);
    resetBtn->setObjectName(QStringLiteral("DangerButton"));
    logHeaderRow->addWidget(clearLogBtn);
    logHeaderRow->addWidget(resetBtn);
    advLay->addLayout(logHeaderRow);

    m_logView = new QPlainTextEdit(advTab);
    m_logView->setReadOnly(true);
    advLay->addWidget(m_logView, 1);
    tabs->addTab(advTab, tr("Advanced"));

    root->addWidget(tabs, 1);

    // Wire events
    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Default Save Folder"), m_saveFolderEdit->text());
        if (!dir.isEmpty()) {
            m_saveFolderEdit->setText(dir);
            AppSettings::instance().setDefaultSaveFolder(dir);
        }
    });
    connect(m_saveFolderEdit, &QLineEdit::editingFinished, this, [this]() {
        AppSettings::instance().setDefaultSaveFolder(m_saveFolderEdit->text().trimmed());
    });
    connect(m_langCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        AppSettings::instance().setLanguage(m_langCombo->currentData().toString());
    });
    connect(m_startMinCheck, &QCheckBox::toggled, this, [](bool on) {
        AppSettings::instance().setStartMinimized(on);
    });
    connect(m_rememberThemeCheck, &QCheckBox::toggled, this, [](bool on) {
        AppSettings::instance().setRememberTheme(on);
    });

    connect(m_themeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        const auto t = static_cast<AppTheme>(m_themeCombo->currentData().toInt());
        AppSettings::instance().setTheme(t);
    });
    connect(m_scaleCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        AppSettings::instance().setUiScale(m_scaleCombo->currentData().toDouble());
    });

    connect(m_defResCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        AppSettings::instance().setDefaultResolutionHeight(m_defResCombo->currentData().toInt());
        emit defaultsApplied();
    });
    connect(m_defFpsCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        AppSettings::instance().setDefaultFps(m_defFpsCombo->currentData().toInt());
        emit defaultsApplied();
    });
    connect(m_encPrefCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        AppSettings::instance().setEncoderPreference(m_encPrefCombo->currentData().toString());
        emit defaultsApplied();
    });
    connect(m_presetCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        AppSettings::instance().setEncoderPreset(m_presetCombo->currentData().toString());
        emit defaultsApplied();
    });
    connect(m_crfSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        AppSettings::instance().setCrf(v);
        emit defaultsApplied();
    });
    connect(m_bitrateSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        AppSettings::instance().setTargetBitrateKbps(v);
        emit defaultsApplied();
    });
    connect(m_formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        AppSettings::instance().setVideoFormat(m_formatCombo->currentData().toString());
    });

    connect(m_defWinAudioCheck, &QCheckBox::toggled, this, [this](bool on) {
        AppSettings::instance().setDefaultWindowAudio(on);
        emit defaultsApplied();
    });
    connect(m_defDeskAudioCheck, &QCheckBox::toggled, this, [this](bool on) {
        AppSettings::instance().setDefaultDesktopAudio(on);
        emit defaultsApplied();
    });
    connect(m_defWinVolSlider, &QSlider::valueChanged, this, [this](int v) {
        AppSettings::instance().setWindowAudioVolume(v);
        emit defaultsApplied();
    });
    connect(m_defDeskVolSlider, &QSlider::valueChanged, this, [this](int v) {
        AppSettings::instance().setDesktopAudioVolume(v);
        emit defaultsApplied();
    });
    connect(m_defAudioDevCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        AppSettings::instance().setDesktopAudioDeviceId(m_defAudioDevCombo->currentData().toString());
    });

    connect(m_lowResModeCheck, &QCheckBox::toggled, this, [](bool on) {
        AppSettings::instance().setLowResourceMode(on);
    });
    connect(m_previewCheck, &QCheckBox::toggled, this, [this](bool on) {
        AppSettings::instance().setPreviewEnabled(on);
        emit defaultsApplied();
    });
    connect(m_bufferDepthSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [](int v) {
        AppSettings::instance().setFrameBufferDepth(v);
    });
    connect(m_allowHwCheck, &QCheckBox::toggled, this, [this](bool on) {
        AppSettings::instance().setAllowHardwareEncoding(on);
        emit defaultsApplied();
    });
    connect(m_diagModeCheck, &QCheckBox::toggled, this, [](bool on) {
        AppSettings::instance().setDiagnosticMode(on);
    });
    connect(openDiagBtn, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(CaptureDiagnostics::diagnosticsDirectory()));
    });

    connect(probeBtn, &QPushButton::clicked, this, &SettingsPage::runHardwareProbe);
    connect(clearLogBtn, &QPushButton::clicked, this, [this]() {
        Logger::instance().clear();
        refreshLogs();
    });
    connect(resetBtn, &QPushButton::clicked, this, [this]() {
        const auto ans = QMessageBox::question(this, tr("Reset Settings?"),
                                               tr("Restore all Heta Record settings to default values?"),
                                               QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans == QMessageBox::Yes) {
            AppSettings::instance().resetToDefaults();
            syncFromSettings();
            emit defaultsApplied();
        }
    });

    connect(&Logger::instance(), &Logger::entryAdded, this, [this](const QString& line) {
        m_logView->appendPlainText(line);
    });

    syncFromSettings();
    runHardwareProbe();
    refreshLogs();
}

void SettingsPage::syncFromSettings() {
    const auto& s = AppSettings::instance();
    const QSignalBlocker b1(m_langCombo);
    const QSignalBlocker b2(m_themeCombo);
    const QSignalBlocker b3(m_scaleCombo);
    const QSignalBlocker b4(m_defResCombo);
    const QSignalBlocker b5(m_defFpsCombo);
    const QSignalBlocker b6(m_encPrefCombo);
    const QSignalBlocker b7(m_presetCombo);
    const QSignalBlocker b8(m_formatCombo);
    const QSignalBlocker b9(m_defAudioDevCombo);

    m_saveFolderEdit->setText(s.defaultSaveFolder());
    m_startMinCheck->setChecked(s.startMinimized());
    m_rememberThemeCheck->setChecked(s.rememberTheme());

    m_themeCombo->setCurrentIndex(m_themeCombo->findData(static_cast<int>(s.theme())));
    int scaleIdx = m_scaleCombo->findData(s.uiScale());
    if (scaleIdx < 0) scaleIdx = 0;
    m_scaleCombo->setCurrentIndex(scaleIdx);

    m_defResCombo->setCurrentIndex(std::max(0, m_defResCombo->findData(s.defaultResolutionHeight())));
    m_defFpsCombo->setCurrentIndex(std::max(0, m_defFpsCombo->findData(s.defaultFps())));
    m_encPrefCombo->setCurrentIndex(std::max(0, m_encPrefCombo->findData(s.encoderPreference())));
    m_presetCombo->setCurrentIndex(std::max(0, m_presetCombo->findData(s.encoderPreset())));
    m_crfSpin->setValue(s.crf());
    {
        const QSignalBlocker bBit(m_bitrateSpin);
        m_bitrateSpin->setValue(s.targetBitrateKbps());
    }
    m_formatCombo->setCurrentIndex(std::max(0, m_formatCombo->findData(s.videoFormat())));

    m_defWinAudioCheck->setChecked(s.defaultWindowAudio());
    m_defDeskAudioCheck->setChecked(s.defaultDesktopAudio());
    m_defWinVolSlider->setValue(s.windowAudioVolume());
    m_defDeskVolSlider->setValue(s.desktopAudioVolume());
    m_defAudioDevCombo->setCurrentIndex(std::max(0, m_defAudioDevCombo->findData(s.desktopAudioDeviceId())));

    m_lowResModeCheck->setChecked(s.lowResourceMode());
    m_previewCheck->setChecked(s.previewEnabled());
    m_bufferDepthSpin->setValue(s.frameBufferDepth());
    m_allowHwCheck->setChecked(s.allowHardwareEncoding());
    m_diagModeCheck->setChecked(s.diagnosticMode());
}

void SettingsPage::runHardwareProbe() {
    const auto info = HardwareEncoderDetector::probeAll();

    QStringList probeLines;
    for (const auto& e : info.encoders) {
        probeLines << QString("%1 [%2]: %3")
                          .arg(e.displayName,
                               e.available ? tr("AVAILABLE") : tr("UNAVAILABLE"),
                               e.details);
    }
    m_hwProbeOutput->setPlainText(probeLines.join('\n'));

    QStringList diagLines;
    diagLines << QString("FFmpeg Version: %1").arg(info.versionString)
              << QString("libavcodec: %1  |  libavformat: %2  |  libavutil: %3")
                     .arg(info.avcodecVersion, info.avformatVersion, info.avutilVersion)
              << QString("libswscale: %1  |  libswresample: %2  |  libavfilter: %3")
                     .arg(info.swscaleVersion, info.swresampleVersion, info.avfilterVersion)
              << QString("Diagnostics dir: %1").arg(CaptureDiagnostics::diagnosticsDirectory())
              << QString("Log file: %1").arg(Logger::instance().logFilePath());
    m_ffmpegDiagView->setPlainText(diagLines.join('\n'));
}

void SettingsPage::refreshLogs() {
    m_logView->setPlainText(Logger::instance().recentEntries().join('\n'));
}
