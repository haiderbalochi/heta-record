#include "ui/pages/RecorderPage.h"
#include "encoder/HardwareEncoderDetector.h"
#include "settings/AppSettings.h"
#include "ui/IconHelper.h"
#include "ui/ThemeManager.h"
#include "ui/dialogs/SourcePropertiesDialog.h"
#include "ui/dialogs/SourceSelectDialog.h"
#include "ui/widgets/LevelMeterWidget.h"
#include "ui/widgets/PreviewWidget.h"
#include "utilities/FormatUtils.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QVBoxLayout>

RecorderPage::RecorderPage(ICaptureBackend* capture,
                           IAudioBackend* audio,
                           RecordingSession* session,
                           QWidget* parent)
    : QWidget(parent), m_capture(capture), m_audio(audio), m_session(session) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 20, 20, 20);
    root->setSpacing(14);

    // Header
    auto* titleLbl = new QLabel(tr("Recorder Studio"), this);
    titleLbl->setObjectName(QStringLiteral("PageTitle"));
    root->addWidget(titleLbl);

    // Main split: Left = Source & Preview, Right = Video + Audio Controls
    auto* mainCols = new QHBoxLayout();
    mainCols->setSpacing(14);

    // --- LEFT COLUMN: Recording Source Area ---
    m_sourceCard = new QFrame(this);
    m_sourceCard->setObjectName(QStringLiteral("Card"));
    m_sourceCard->setContextMenuPolicy(Qt::CustomContextMenu);
    auto* srcLay = new QVBoxLayout(m_sourceCard);
    srcLay->setContentsMargins(14, 14, 14, 14);
    srcLay->setSpacing(10);

    auto* srcHeadRow = new QHBoxLayout();
    auto* srcTextCol = new QVBoxLayout();
    m_sourceTitleLabel = new QLabel(tr("No Recording Source Selected"), m_sourceCard);
    m_sourceTitleLabel->setObjectName(QStringLiteral("SectionTitle"));
    m_sourceSubtitleLabel = new QLabel(tr("Right-click the preview area or use the buttons below to choose a Window or Display."), m_sourceCard);
    m_sourceSubtitleLabel->setObjectName(QStringLiteral("MutedText"));
    m_sourceSubtitleLabel->setWordWrap(true);
    srcTextCol->addWidget(m_sourceTitleLabel);
    srcTextCol->addWidget(m_sourceSubtitleLabel);
    srcHeadRow->addLayout(srcTextCol, 1);
    srcLay->addLayout(srcHeadRow);

    auto* srcBtnRow = new QGridLayout();
    srcBtnRow->setSpacing(6);
    m_capWindowBtn = new QPushButton(tr("Capture Window"), m_sourceCard);
    m_capDisplayBtn = new QPushButton(tr("Capture Display"), m_sourceCard);
    m_propsBtn = new QPushButton(tr("Properties"), m_sourceCard);
    m_removeBtn = new QPushButton(tr("Remove"), m_sourceCard);
    m_propsBtn->setEnabled(false);
    m_removeBtn->setEnabled(false);
    srcBtnRow->addWidget(m_capWindowBtn, 0, 0);
    srcBtnRow->addWidget(m_capDisplayBtn, 0, 1);
    srcBtnRow->addWidget(m_propsBtn, 1, 0);
    srcBtnRow->addWidget(m_removeBtn, 1, 1);
    srcLay->addLayout(srcBtnRow);

    m_previewWidget = new PreviewWidget(m_sourceCard);
    srcLay->addWidget(m_previewWidget, 1);

    auto* previewCtrlRow = new QHBoxLayout();
    m_previewToggle = new QCheckBox(tr("Enable Live Preview"), m_sourceCard);
    m_refreshSnapBtn = new QPushButton(tr("Refresh Snapshot"), m_sourceCard);
    m_refreshSnapBtn->setEnabled(false);
    previewCtrlRow->addWidget(m_previewToggle);
    previewCtrlRow->addStretch();
    previewCtrlRow->addWidget(m_refreshSnapBtn);
    srcLay->addLayout(previewCtrlRow);

    mainCols->addWidget(m_sourceCard, 11);

    // --- RIGHT COLUMN: Video + Independent Audio (scrollable cleanly on small screens) ---
    auto* rightScroll = new QScrollArea(this);
    rightScroll->setWidgetResizable(true);
    rightScroll->setFrameShape(QFrame::NoFrame);
    rightScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* rightContainer = new QWidget(rightScroll);
    auto* rightCol = new QVBoxLayout(rightContainer);
    rightCol->setContentsMargins(0, 0, 10, 0);
    rightCol->setSpacing(10);

    // Video Settings Card
    auto* vidCard = new QFrame(this);
    vidCard->setObjectName(QStringLiteral("Card"));
    auto* vidLay = new QVBoxLayout(vidCard);
    vidLay->setContentsMargins(14, 14, 14, 14);
    vidLay->setSpacing(8);

    auto* vidTitle = new QLabel(tr("Video Configuration"), vidCard);
    vidTitle->setObjectName(QStringLiteral("SectionTitle"));
    vidLay->addWidget(vidTitle);

    auto* vidGrid = new QGridLayout();
    vidGrid->setSpacing(7);
    vidGrid->addWidget(new QLabel(tr("Performance Preset:"), vidCard), 0, 0);
    m_lowEndPresetCombo = new QComboBox(vidCard);
    m_lowEndPresetCombo->addItem(tr("Low-End (480p @ 24 FPS — Low CPU)"), QStringLiteral("low_480_24"));
    m_lowEndPresetCombo->addItem(tr("Low-End Ultra-Light (360p @ 20 FPS)"), QStringLiteral("low_360_20"));
    m_lowEndPresetCombo->addItem(tr("Balanced (720p @ 30 FPS — Quality & CPU)"), QStringLiteral("bal_720_30"));
    m_lowEndPresetCombo->addItem(tr("High Quality (1080p @ 30 FPS — Crisp HD)"), QStringLiteral("hq_1080_30"));
    m_lowEndPresetCombo->addItem(tr("High FPS (720p @ 60 FPS — Smooth Motion)"), QStringLiteral("hfps_720_60"));
    m_lowEndPresetCombo->addItem(tr("High FPS Full HD (1080p @ 60 FPS)"), QStringLiteral("hfps_1080_60"));
    m_lowEndPresetCombo->addItem(tr("Custom (Manual)"), QStringLiteral("custom"));
    vidGrid->addWidget(m_lowEndPresetCombo, 0, 1);

    vidGrid->addWidget(new QLabel(tr("Resolution:"), vidCard), 1, 0);
    m_resCombo = new QComboBox(vidCard);
    m_resCombo->addItem(tr("360p — 640x360 (Low-end friendly)"), 360);
    m_resCombo->addItem(tr("480p — 854x480 (Default)"), 480);
    m_resCombo->addItem(tr("720p HD — 1280x720"), 720);
    m_resCombo->addItem(tr("1080p Full HD — 1920x1080"), 1080);
    vidGrid->addWidget(m_resCombo, 1, 1);

    vidGrid->addWidget(new QLabel(tr("Frame Rate:"), vidCard), 2, 0);
    m_fpsCombo = new QComboBox(vidCard);
    m_fpsCombo->addItem(tr("15 FPS (Ultra-light)"), 15);
    m_fpsCombo->addItem(tr("20 FPS"), 20);
    m_fpsCombo->addItem(tr("24 FPS (Cinematic light)"), 24);
    m_fpsCombo->addItem(tr("30 FPS (Default)"), 30);
    m_fpsCombo->addItem(tr("60 FPS (High CPU)"), 60);
    vidGrid->addWidget(m_fpsCombo, 2, 1);

    vidGrid->addWidget(new QLabel(tr("Quality Preset:"), vidCard), 3, 0);
    m_qualityCombo = new QComboBox(vidCard);
    m_qualityCombo->addItem(tr("Use Settings Default"), QStringLiteral("settings"));
    m_qualityCombo->addItem(tr("Low CPU (ultrafast • CRF 23)"), QStringLiteral("ultrafast:23"));
    m_qualityCombo->addItem(tr("Balanced (superfast • CRF 21)"), QStringLiteral("superfast:21"));
    m_qualityCombo->addItem(tr("High Quality (veryfast • CRF 19)"), QStringLiteral("veryfast:19"));
    vidGrid->addWidget(m_qualityCombo, 3, 1);

    vidGrid->addWidget(new QLabel(tr("Video Encoder:"), vidCard), 4, 0);
    m_encoderCombo = new QComboBox(vidCard);
    vidGrid->addWidget(m_encoderCombo, 4, 1);
    vidGrid->setColumnStretch(1, 1);

    for (QComboBox* cb : {m_lowEndPresetCombo, m_resCombo, m_fpsCombo, m_qualityCombo, m_encoderCombo}) {
        cb->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        cb->setMinimumContentsLength(16);
    }

    m_outputResLabel = new QLabel(vidCard);
    m_outputResLabel->setObjectName(QStringLiteral("MutedText"));
    m_outputResLabel->setWordWrap(true);
    vidGrid->addWidget(m_outputResLabel, 5, 0, 1, 2);
    vidLay->addLayout(vidGrid);

    m_lowEndHintLabel = new QLabel(vidCard);
    m_lowEndHintLabel->setObjectName(QStringLiteral("MutedText"));
    m_lowEndHintLabel->setWordWrap(true);
    vidLay->addWidget(m_lowEndHintLabel);

    populateEncoderOptions();

    rightCol->addWidget(vidCard);

    // Audio Capture Card
    auto* audCard = new QFrame(this);
    audCard->setObjectName(QStringLiteral("Card"));
    auto* audLay = new QVBoxLayout(audCard);
    audLay->setContentsMargins(14, 14, 14, 14);
    audLay->setSpacing(10);

    auto* audTitle = new QLabel(tr("Independent Audio Capture"), audCard);
    audTitle->setObjectName(QStringLiteral("SectionTitle"));
    audLay->addWidget(audTitle);

    // A. Window Audio
    auto* winAudBox = new QFrame(audCard);
    winAudBox->setObjectName(QStringLiteral("SurfaceAlt"));
    auto* winAudLay = new QVBoxLayout(winAudBox);
    winAudLay->setContentsMargins(10, 10, 10, 10);
    winAudLay->setSpacing(6);

    auto* winTopRow = new QHBoxLayout();
    m_windowAudioCheck = new QCheckBox(tr("Window Audio (Selected App Only)"), winAudBox);
    m_windowVolLabel = new QLabel(QStringLiteral("100%"), winAudBox);
    winTopRow->addWidget(m_windowAudioCheck, 1);
    winTopRow->addWidget(m_windowVolLabel);
    winAudLay->addLayout(winTopRow);

    m_windowVolSlider = new QSlider(Qt::Horizontal, winAudBox);
    m_windowVolSlider->setRange(0, 150);
    m_windowVolSlider->setValue(100);
    m_windowMeter = new LevelMeterWidget(winAudBox);
    m_windowStatusLabel = new QLabel(winAudBox);
    m_windowStatusLabel->setObjectName(QStringLiteral("MutedText"));
    m_windowStatusLabel->setWordWrap(true);

    winAudLay->addWidget(m_windowVolSlider);
    winAudLay->addWidget(m_windowMeter);
    winAudLay->addWidget(m_windowStatusLabel);
    audLay->addWidget(winAudBox);

    // B. Desktop Audio
    auto* deskAudBox = new QFrame(audCard);
    deskAudBox->setObjectName(QStringLiteral("SurfaceAlt"));
    auto* deskAudLay = new QVBoxLayout(deskAudBox);
    deskAudLay->setContentsMargins(10, 10, 10, 10);
    deskAudLay->setSpacing(6);

    auto* deskTopRow = new QHBoxLayout();
    m_desktopAudioCheck = new QCheckBox(tr("Desktop Audio (All System Sound)"), deskAudBox);
    m_desktopVolLabel = new QLabel(QStringLiteral("100%"), deskAudBox);
    deskTopRow->addWidget(m_desktopAudioCheck, 1);
    deskTopRow->addWidget(m_desktopVolLabel);
    deskAudLay->addLayout(deskTopRow);

    m_desktopDeviceCombo = new QComboBox(deskAudBox);
    m_desktopDeviceCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_desktopDeviceCombo->setMinimumContentsLength(16);
    m_desktopVolSlider = new QSlider(Qt::Horizontal, deskAudBox);
    m_desktopVolSlider->setRange(0, 150);
    m_desktopVolSlider->setValue(100);
    m_desktopMeter = new LevelMeterWidget(deskAudBox);
    m_desktopStatusLabel = new QLabel(deskAudBox);
    m_desktopStatusLabel->setObjectName(QStringLiteral("MutedText"));
    m_desktopStatusLabel->setWordWrap(true);

    deskAudLay->addWidget(m_desktopDeviceCombo);
    deskAudLay->addWidget(m_desktopVolSlider);
    deskAudLay->addWidget(m_desktopMeter);
    deskAudLay->addWidget(m_desktopStatusLabel);
    audLay->addWidget(deskAudBox);

    rightCol->addWidget(audCard);
    rightCol->addStretch();
    rightScroll->setWidget(rightContainer);
    mainCols->addWidget(rightScroll, 10);
    root->addLayout(mainCols, 1);

    // --- BOTTOM: Recording Controls & Telemetry ---
    auto* ctrlCard = new QFrame(this);
    ctrlCard->setObjectName(QStringLiteral("Card"));
    auto* ctrlLay = new QHBoxLayout(ctrlCard);
    ctrlLay->setContentsMargins(16, 12, 16, 12);
    ctrlLay->setSpacing(14);

    m_recBadge = new QLabel(tr("IDLE"), ctrlCard);
    m_recBadge->setAlignment(Qt::AlignCenter);
    m_recBadge->setFixedWidth(74);
    m_recBadge->setStyleSheet(QStringLiteral("background:#2A303C; color:#DCE1EA; border-radius:6px; padding:5px; font-weight:700;"));
    ctrlLay->addWidget(m_recBadge);

    auto* metricsCol = new QVBoxLayout();
    metricsCol->setSpacing(3);
    auto* topMetrics = new QHBoxLayout();
    topMetrics->setSpacing(16);
    m_timerLabel = new QLabel(QStringLiteral("00:00:00"), ctrlCard);
    m_timerLabel->setObjectName(QStringLiteral("SectionTitle"));
    m_fpsLiveLabel = new QLabel(tr("FPS: --"), ctrlCard);
    m_resLiveLabel = new QLabel(tr("Res: --"), ctrlCard);
    m_sizeLiveLabel = new QLabel(tr("Size: 0 B"), ctrlCard);
    topMetrics->addWidget(m_timerLabel);
    topMetrics->addWidget(m_fpsLiveLabel);
    topMetrics->addWidget(m_resLiveLabel);
    topMetrics->addWidget(m_sizeLiveLabel);
    topMetrics->addStretch();

    m_perfLiveLabel = new QLabel(tr("Ready. Select a source and click Start Recording."), ctrlCard);
    m_perfLiveLabel->setObjectName(QStringLiteral("MutedText"));

    metricsCol->addLayout(topMetrics);
    metricsCol->addWidget(m_perfLiveLabel);
    ctrlLay->addLayout(metricsCol, 1);

    m_startBtn = new QPushButton(tr("Start Recording"), ctrlCard);
    m_startBtn->setObjectName(QStringLiteral("PrimaryButton"));
    m_startBtn->setMinimumHeight(38);
    m_pauseBtn = new QPushButton(tr("Pause"), ctrlCard);
    m_pauseBtn->setMinimumHeight(38);
    m_pauseBtn->setEnabled(false);
    m_stopBtn = new QPushButton(tr("Stop"), ctrlCard);
    m_stopBtn->setObjectName(QStringLiteral("DangerButton"));
    m_stopBtn->setMinimumHeight(38);
    m_stopBtn->setEnabled(false);

    ctrlLay->addWidget(m_startBtn);
    ctrlLay->addWidget(m_pauseBtn);
    ctrlLay->addWidget(m_stopBtn);
    root->addWidget(ctrlCard);

    // Connections
    connect(m_sourceCard, &QWidget::customContextMenuRequested, this, &RecorderPage::openSourceContextMenu);
    connect(m_previewWidget, &PreviewWidget::contextMenuRequested, this, &RecorderPage::openSourceContextMenu);

    connect(m_capWindowBtn, &QPushButton::clicked, this, &RecorderPage::selectWindowSource);
    connect(m_capDisplayBtn, &QPushButton::clicked, this, &RecorderPage::selectDisplaySource);
    connect(m_propsBtn, &QPushButton::clicked, this, &RecorderPage::showSourceProperties);
    connect(m_removeBtn, &QPushButton::clicked, this, &RecorderPage::removeSource);
    connect(m_refreshSnapBtn, &QPushButton::clicked, this, &RecorderPage::refreshPreviewSnapshot);

    connect(m_previewToggle, &QCheckBox::toggled, this, [this](bool on) {
        AppSettings::instance().setPreviewEnabled(on);
        m_previewWidget->setPreviewEnabled(on);
        if (on && m_selectedSource.isValid() && (!m_session || m_session->state() == RecordingState::Idle)) {
            refreshPreviewSnapshot();
        }
    });

    connect(m_lowEndPresetCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        const QString p = m_lowEndPresetCombo->currentData().toString();
        auto applyPreset = [&](int h, int fps, const QString& qualKey) {
            const QSignalBlocker bRes(m_resCombo);
            const QSignalBlocker bFps(m_fpsCombo);
            const QSignalBlocker bQual(m_qualityCombo);
            if (int i = m_resCombo->findData(h); i >= 0) m_resCombo->setCurrentIndex(i);
            if (int i = m_fpsCombo->findData(fps); i >= 0) m_fpsCombo->setCurrentIndex(i);
            if (int i = m_qualityCombo->findData(qualKey); i >= 0) m_qualityCombo->setCurrentIndex(i);
            updateResolutionSummary();
            emit configurationChanged();
        };
        if (p == "low_480_24") applyPreset(480, 24, QStringLiteral("ultrafast:23"));
        else if (p == "low_360_20") applyPreset(360, 20, QStringLiteral("ultrafast:23"));
        else if (p == "bal_720_30") applyPreset(720, 30, QStringLiteral("superfast:21"));
        else if (p == "hq_1080_30") applyPreset(1080, 30, QStringLiteral("veryfast:19"));
        else if (p == "hfps_720_60") applyPreset(720, 60, QStringLiteral("ultrafast:23"));
        else if (p == "hfps_1080_60") applyPreset(1080, 60, QStringLiteral("ultrafast:23"));
    });

    connect(m_resCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        syncLowEndPresetSelection();
        updateResolutionSummary();
        emit configurationChanged();
    });
    connect(m_fpsCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        syncLowEndPresetSelection();
        updateResolutionSummary();
        emit configurationChanged();
    });
    connect(m_qualityCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        syncLowEndPresetSelection();
        updateResolutionSummary();
        emit configurationChanged();
    });
    connect(m_encoderCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        updateResolutionSummary();
        emit configurationChanged();
    });

    connect(m_windowAudioCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_session) m_session->setWindowAudioEnabled(on);
        emit configurationChanged();
    });
    connect(m_desktopAudioCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_session) m_session->setDesktopAudioEnabled(on);
        emit configurationChanged();
    });
    connect(m_windowVolSlider, &QSlider::valueChanged, this, [this](int val) {
        m_windowVolLabel->setText(QString("%1%").arg(val));
        if (m_session) m_session->setWindowVolume(val);
    });
    connect(m_desktopVolSlider, &QSlider::valueChanged, this, [this](int val) {
        m_desktopVolLabel->setText(QString("%1%").arg(val));
        if (m_session) m_session->setDesktopVolume(val);
    });

    connect(m_startBtn, &QPushButton::clicked, this, &RecorderPage::onStartClicked);
    connect(m_pauseBtn, &QPushButton::clicked, this, &RecorderPage::onPauseResumeClicked);
    connect(m_stopBtn, &QPushButton::clicked, this, &RecorderPage::onStopClicked);

    if (m_session) {
        connect(m_session, &RecordingSession::stateChanged, this, &RecorderPage::onSessionStateChanged);
        connect(m_session, &RecordingSession::statsUpdated, this, &RecorderPage::onStatsUpdated);
        connect(m_session, &RecordingSession::previewFrameReady, m_previewWidget, &PreviewWidget::setFrame);
        connect(m_session, &RecordingSession::captureMethodChanged, this, [this](const QString& method) {
            m_activeCaptureMethod = method;
        });
        connect(m_session, &RecordingSession::sessionError, this, [this](const QString& err) {
            QMessageBox::critical(this, tr("Recording Error"), err);
        });
    }
    if (m_capture) {
        connect(m_capture, &ICaptureBackend::sourceStateChanged, this, [this](const QString& msg, bool /*min*/, bool /*closed*/) {
            m_perfLiveLabel->setText(msg);
        });
    }
    if (m_audio) {
        connect(m_audio, &IAudioBackend::desktopLevelChanged, m_desktopMeter, &LevelMeterWidget::setLevels);
        connect(m_audio, &IAudioBackend::windowLevelChanged, m_windowMeter, &LevelMeterWidget::setLevels);
        connect(m_audio, &IAudioBackend::desktopStatusChanged, this, [this](const QString& msg, bool /*active*/) {
            m_desktopStatusLabel->setText(msg);
        });
        connect(m_audio, &IAudioBackend::windowStatusChanged, this, [this](const QString& msg, bool /*active*/) {
            m_windowStatusLabel->setText(msg);
        });
    }

    applySettingsDefaults();
    updateIcons();
    updateResolutionSummary();
    refreshAudioCapabilitiesAndDevices();
}

void RecorderPage::applySettingsDefaults() {
    const auto& s = AppSettings::instance();
    const QSignalBlocker bRes(m_resCombo);
    const QSignalBlocker bFps(m_fpsCombo);
    const QSignalBlocker bQual(m_qualityCombo);
    const QSignalBlocker bEnc(m_encoderCombo);

    const int resIdx = m_resCombo->findData(s.defaultResolutionHeight());
    if (resIdx >= 0) m_resCombo->setCurrentIndex(resIdx);

    const int fpsIdx = m_fpsCombo->findData(s.defaultFps());
    if (fpsIdx >= 0) m_fpsCombo->setCurrentIndex(fpsIdx);

    m_qualityCombo->setCurrentIndex(0); // Use Settings Default (respects user CRF/preset)
    const int encIdx = m_encoderCombo->findData(s.encoderPreference());
    m_encoderCombo->setCurrentIndex(encIdx >= 0 ? encIdx : 0);

    m_previewToggle->setChecked(s.previewEnabled());
    m_previewWidget->setPreviewEnabled(s.previewEnabled());

    m_windowAudioCheck->setChecked(s.defaultWindowAudio());
    m_desktopAudioCheck->setChecked(s.defaultDesktopAudio());
    m_windowVolSlider->setValue(s.windowAudioVolume());
    m_desktopVolSlider->setValue(s.desktopAudioVolume());
    syncLowEndPresetSelection();
    updateResolutionSummary();
}

void RecorderPage::syncLowEndPresetSelection() {
    const QSignalBlocker blocker(m_lowEndPresetCombo);
    const int h = selectedResolutionHeight();
    const int fps = selectedFps();
    const QString q = m_qualityCombo->currentData().toString();
    QString key = QStringLiteral("custom");
    if (h == 480 && fps == 24 && q == "ultrafast:23") key = QStringLiteral("low_480_24");
    else if (h == 360 && fps == 20 && q == "ultrafast:23") key = QStringLiteral("low_360_20");
    else if (h == 720 && fps == 30 && q == "superfast:21") key = QStringLiteral("bal_720_30");
    else if (h == 1080 && fps == 30 && q == "veryfast:19") key = QStringLiteral("hq_1080_30");
    else if (h == 720 && fps == 60 && q == "ultrafast:23") key = QStringLiteral("hfps_720_60");
    else if (h == 1080 && fps == 60 && q == "ultrafast:23") key = QStringLiteral("hfps_1080_60");

    const int idx = m_lowEndPresetCombo->findData(key);
    m_lowEndPresetCombo->setCurrentIndex(idx >= 0 ? idx : m_lowEndPresetCombo->findData(QStringLiteral("custom")));
}

void RecorderPage::populateEncoderOptions() {
    const QSignalBlocker blocker(m_encoderCombo);
    const QString prev = m_encoderCombo->currentData().toString();
    m_encoderCombo->clear();
    m_encoderCombo->addItem(tr("Auto (Recommended)"), QStringLiteral("auto"));
    m_encoderCombo->addItem(tr("Software H.264 (libx264)"), QStringLiteral("software"));

    const auto info = HardwareEncoderDetector::probeAll();
    int hwCount = 0;
    for (const auto& e : info.encoders) {
        if (e.isHardware && e.available) {
            m_encoderCombo->addItem(tr("%1 (Hardware)").arg(e.displayName), e.id);
            ++hwCount;
        }
    }
    if (hwCount == 0) {
        m_encoderCombo->setToolTip(tr("No supported hardware H.264 encoder detected on this GPU; reliable software libx264 will be used."));
    } else {
        m_encoderCombo->setToolTip(tr("Choose Auto or select a detected hardware or software H.264 encoder."));
    }
    const int idx = m_encoderCombo->findData(prev);
    if (idx >= 0) m_encoderCombo->setCurrentIndex(idx);
}

void RecorderPage::resolvedQualitySettings(QString& outPreset, int& outCrf) const {
    const auto& s = AppSettings::instance();
    const QString q = m_qualityCombo->currentData().toString();
    const int colon = q.indexOf(':');
    if (colon > 0) {
        outPreset = q.left(colon);
        bool ok = false;
        const int parsed = q.mid(colon + 1).toInt(&ok);
        outCrf = ok ? parsed : s.crf();
    } else {
        outPreset = s.encoderPreset();
        outCrf = s.crf();
    }
}

QString RecorderPage::selectedEncoderPreference() const {
    const QString v = m_encoderCombo->currentData().toString();
    return v.isEmpty() ? QStringLiteral("auto") : v;
}

void RecorderPage::updateIcons() {
    const AppTheme t = AppSettings::instance().theme();
    m_capWindowBtn->setIcon(IconHelper::themedIcon("window.svg", t, 15));
    m_capDisplayBtn->setIcon(IconHelper::themedIcon("display.svg", t, 15));
    m_propsBtn->setIcon(IconHelper::themedIcon("info.svg", t, 15));
    m_removeBtn->setIcon(IconHelper::themedIcon("trash.svg", t, 15));
    m_startBtn->setIcon(IconHelper::coloredIcon("record.svg", Qt::white, 16));
    m_pauseBtn->setIcon(IconHelper::themedIcon(
        (m_session && m_session->state() == RecordingState::Paused) ? QStringLiteral("play.svg") : QStringLiteral("pause.svg"),
        t, 15));
    m_stopBtn->setIcon(IconHelper::coloredIcon("stop.svg", Qt::white, 15));
    updateResolutionSummary();
}

int RecorderPage::selectedResolutionHeight() const {
    return m_resCombo->currentData().toInt();
}

int RecorderPage::selectedFps() const {
    return m_fpsCombo->currentData().toInt();
}

bool RecorderPage::isDesktopAudioEnabled() const {
    return m_desktopAudioCheck->isChecked();
}

bool RecorderPage::isWindowAudioEnabled() const {
    return m_windowAudioCheck->isChecked();
}

void RecorderPage::openSourceContextMenu(const QPoint& globalPos) {
    if (m_session && m_session->state() != RecordingState::Idle) return;

    QMenu menu(this);
    const AppTheme t = AppSettings::instance().theme();
    QAction* actWin = menu.addAction(IconHelper::themedIcon("window.svg", t, 15), tr("Capture Window"));
    QAction* actDisp = menu.addAction(IconHelper::themedIcon("display.svg", t, 15), tr("Capture Display"));
    menu.addSeparator();
    QAction* actRemove = menu.addAction(IconHelper::themedIcon("trash.svg", t, 15), tr("Remove Source"));
    QAction* actProps = menu.addAction(IconHelper::themedIcon("info.svg", t, 15), tr("Source Properties"));

    actRemove->setEnabled(m_selectedSource.isValid());
    actProps->setEnabled(m_selectedSource.isValid());

    QAction* chosen = menu.exec(globalPos);
    if (chosen == actWin) selectWindowSource();
    else if (chosen == actDisp) selectDisplaySource();
    else if (chosen == actRemove) removeSource();
    else if (chosen == actProps) showSourceProperties();
}

void RecorderPage::selectWindowSource() {
    if (!m_capture) return;
    SourceSelectDialog dlg(m_capture, CaptureSourceType::Window, this);
    if (dlg.exec() == QDialog::Accepted && dlg.selectedSource().isValid()) {
        setSelectedSource(dlg.selectedSource());
    }
}

void RecorderPage::selectDisplaySource() {
    if (!m_capture) return;
    SourceSelectDialog dlg(m_capture, CaptureSourceType::Display, this);
    if (dlg.exec() == QDialog::Accepted && dlg.selectedSource().isValid()) {
        setSelectedSource(dlg.selectedSource());
    }
}

void RecorderPage::setSelectedSource(const CaptureSourceInfo& source) {
    m_selectedSource = source;
    m_sourceTitleLabel->setText(source.name);
    m_sourceSubtitleLabel->setText(
        QString("%1  •  %2")
            .arg(source.type == CaptureSourceType::Window ? tr("Window Capture") : tr("Display Capture"),
                 source.detail));
    m_propsBtn->setEnabled(true);
    m_removeBtn->setEnabled(true);
    m_refreshSnapBtn->setEnabled(true);

    updateResolutionSummary();
    refreshAudioCapabilitiesAndDevices();
    if (m_previewToggle->isChecked()) {
        refreshPreviewSnapshot();
    }
    emit configurationChanged();
}

void RecorderPage::removeSource() {
    m_selectedSource = {};
    m_sourceTitleLabel->setText(tr("No Recording Source Selected"));
    m_sourceSubtitleLabel->setText(tr("Right-click the preview area or use the buttons below to choose a Window or Display."));
    m_propsBtn->setEnabled(false);
    m_removeBtn->setEnabled(false);
    m_refreshSnapBtn->setEnabled(false);
    m_previewWidget->clear();
    updateResolutionSummary();
    refreshAudioCapabilitiesAndDevices();
    emit configurationChanged();
}

void RecorderPage::showSourceProperties() {
    if (!m_selectedSource.isValid()) return;
    QString audioNote = tr("Desktop Audio supported.");
    if (m_audio) {
        const auto caps = m_audio->queryCapabilities(m_selectedSource.processId, m_selectedSource.name);
        audioNote = QString("Desktop: %1\nWindow: %2").arg(caps.desktopAudioNotice, caps.windowAudioNotice);
    }
    SourcePropertiesDialog dlg(m_selectedSource, selectedResolutionHeight(), audioNote, this);
    dlg.exec();
}

void RecorderPage::refreshPreviewSnapshot() {
    if (!m_capture || !m_selectedSource.isValid() || !m_previewToggle->isChecked()) return;
    const QPixmap snap = m_capture->capturePreviewSnapshot(m_selectedSource);
    if (!snap.isNull()) {
        m_previewWidget->setSnapshot(snap);
    } else {
        m_previewWidget->clear();
        m_previewWidget->setPlaceholderText(tr("Snapshot unavailable (window may be minimized, closed, or Wayland portal stream)."));
    }
}

void RecorderPage::updateResolutionSummary() {
    const int targetH = selectedResolutionHeight();
    const int fps = selectedFps();
    if (m_selectedSource.isValid()) {
        const QSize out = FormatUtils::computeAspectFitSize(m_selectedSource.geometry.size(), targetH);
        m_outputResLabel->setText(
            tr("Output Resolution: %1 x %2 @ %3 FPS (from %4 x %5, aspect preserved)")
                .arg(out.width()).arg(out.height()).arg(fps)
                .arg(m_selectedSource.geometry.width()).arg(m_selectedSource.geometry.height()));
    } else {
        const QSize out = FormatUtils::computeAspectFitSize(QSize(16, 9), targetH);
        m_outputResLabel->setText(tr("Target Output: %1 x %2 @ %3 FPS (16:9 default, adapts to source aspect)")
                                      .arg(out.width()).arg(out.height()).arg(fps));
    }

    QString encPreset;
    int crf = 21;
    resolvedQualitySettings(encPreset, crf);
    const QString encPref = selectedEncoderPreference();
    const bool allowHw = AppSettings::instance().allowHardwareEncoding() ||
                         (encPref != "auto" && encPref != "software");
    const QString resolvedEnc = HardwareEncoderDetector::chooseBestEncoder(encPref, allowHw);
    const bool isHw = (resolvedEnc != "libx264" && resolvedEnc != "mpeg4");

    static const FormatUtils::SystemSpecs kSpecs = FormatUtils::detectSystemSpecs();
    const auto est = FormatUtils::estimateRecordingLoad(targetH, fps, isHw, encPreset, kSpecs);
    const QString text = tr("Estimated Load [%1]: %2").arg(est.levelName, est.summary);
    m_lowEndHintLabel->setText(est.showWarning ? tr("Warning — %1").arg(text) : text);

    const ThemePalette pal = ThemeManager::paletteFor(AppSettings::instance().theme());
    if (est.showWarning) {
        m_lowEndHintLabel->setStyleSheet(QString("color: %1; font-weight: 500;").arg(pal.warning.name()));
    } else {
        m_lowEndHintLabel->setStyleSheet(QString("color: %1;").arg(pal.textSecondary.name()));
    }
}

void RecorderPage::refreshAudioCapabilitiesAndDevices() {
    if (!m_audio) return;
    const auto devs = m_audio->enumerateDesktopDevices();
    const QString prevId = m_desktopDeviceCombo->currentData().toString();
    m_desktopDeviceCombo->clear();
    m_desktopDeviceCombo->addItem(tr("Default System Output Monitor"), QStringLiteral("default"));
    for (const auto& d : devs) {
        m_desktopDeviceCombo->addItem(d.name, d.id);
    }
    const int idx = m_desktopDeviceCombo->findData(prevId);
    if (idx >= 0) m_desktopDeviceCombo->setCurrentIndex(idx);

    const auto caps = m_audio->queryCapabilities(m_selectedSource.processId, m_selectedSource.name);
    m_desktopStatusLabel->setText(caps.desktopAudioNotice);
    m_windowStatusLabel->setText(caps.windowAudioNotice);
    m_windowAudioCheck->setEnabled(caps.windowAudioSupported);
    if (!caps.windowAudioSupported && m_windowAudioCheck->isChecked()) {
        m_windowAudioCheck->setChecked(false);
    }
}

void RecorderPage::triggerQuickStart() {
    if (!m_selectedSource.isValid()) {
        selectWindowSource();
        if (!m_selectedSource.isValid()) return;
    }
    onStartClicked();
}

void RecorderPage::onStartClicked() {
    if (!m_session) return;
    if (!m_selectedSource.isValid()) {
        QMessageBox::information(this, tr("Select a Source"), tr("Please select a Window or Display source before starting recording."));
        return;
    }

    const auto& s = AppSettings::instance();
    QString encPreset;
    int crf = s.crf();
    resolvedQualitySettings(encPreset, crf);
    const QString encPref = selectedEncoderPreference();

    RecordingSessionConfig cfg;
    cfg.source = m_selectedSource;
    cfg.resolutionHeight = selectedResolutionHeight();
    cfg.fps = selectedFps();
    cfg.format = s.videoFormat();
    cfg.desktopAudioEnabled = m_desktopAudioCheck->isChecked();
    cfg.windowAudioEnabled = m_windowAudioCheck->isChecked();
    cfg.desktopVolume = m_desktopVolSlider->value();
    cfg.windowVolume = m_windowVolSlider->value();
    cfg.desktopAudioDeviceId = m_desktopDeviceCombo->currentData().toString();
    cfg.encoderPreference = encPref;
    cfg.encoderPreset = encPreset;
    cfg.crf = crf;
    cfg.bitrateKbps = s.targetBitrateKbps();
    cfg.allowHardwareEncoding = s.allowHardwareEncoding() || (encPref != "auto" && encPref != "software");
    cfg.frameBufferDepth = s.frameBufferDepth();

    QString warn;
    QString err;
    if (!m_session->start(cfg, &warn, &err)) {
        QMessageBox::critical(this, tr("Cannot Start Recording"), err);
        return;
    }
    if (!warn.isEmpty()) {
        m_perfLiveLabel->setText(warn);
    }
}

void RecorderPage::onPauseResumeClicked() {
    if (!m_session) return;
    if (m_session->state() == RecordingState::Recording) {
        m_session->pause();
    } else if (m_session->state() == RecordingState::Paused) {
        m_session->resume();
    }
}

void RecorderPage::onStopClicked() {
    if (!m_session) return;
    m_session->stop();
}

void RecorderPage::onSessionStateChanged(RecordingState state) {
    const bool idle = (state == RecordingState::Idle);
    m_capWindowBtn->setEnabled(idle);
    m_capDisplayBtn->setEnabled(idle);
    m_removeBtn->setEnabled(idle && m_selectedSource.isValid());
    m_lowEndPresetCombo->setEnabled(idle);
    m_resCombo->setEnabled(idle);
    m_fpsCombo->setEnabled(idle);
    m_qualityCombo->setEnabled(idle);
    m_encoderCombo->setEnabled(idle);
    m_desktopDeviceCombo->setEnabled(idle);

    m_startBtn->setEnabled(idle);
    m_pauseBtn->setEnabled(!idle);
    m_stopBtn->setEnabled(!idle);

    if (state == RecordingState::Recording) {
        m_recBadge->setText(tr("REC"));
        m_recBadge->setStyleSheet(QStringLiteral("background:#E05252; color:#FFFFFF; border-radius:6px; padding:5px; font-weight:700;"));
        m_pauseBtn->setText(tr("Pause"));
        const QSize out = m_session->currentOutputSize();
        m_resLiveLabel->setText(tr("Res: %1x%2").arg(out.width()).arg(out.height()));
    } else if (state == RecordingState::Paused) {
        m_recBadge->setText(tr("PAUSED"));
        m_recBadge->setStyleSheet(QStringLiteral("background:#E5A93C; color:#111111; border-radius:6px; padding:5px; font-weight:700;"));
        m_pauseBtn->setText(tr("Resume"));
    } else {
        m_recBadge->setText(tr("IDLE"));
        m_recBadge->setStyleSheet(QStringLiteral("background:#2A303C; color:#DCE1EA; border-radius:6px; padding:5px; font-weight:700;"));
        m_pauseBtn->setText(tr("Pause"));
        m_timerLabel->setText(QStringLiteral("00:00:00"));
        m_sizeLiveLabel->setText(tr("Size: 0 B"));
        m_desktopMeter->reset();
        m_windowMeter->reset();
        const auto d = m_session ? m_session->diagnostics()->snapshot() : SessionDiagnosticReport{};
        if (d.encodedFrames > 0) {
            m_fpsLiveLabel->setText(
                tr("Last Cap: %1  Enc: %2 / %3 FPS")
                    .arg(d.actualCaptureFps, 0, 'f', 1)
                    .arg(d.actualEncodedFps, 0, 'f', 1)
                    .arg(d.requestedFps));
            m_perfLiveLabel->setText(
                tr("Finished • Frames: %1 • Dropped: %2 • Speed: %3x • CPU: %4%")
                    .arg(d.encodedFrames)
                    .arg(d.droppedFrames)
                    .arg(d.encodingSpeed, 0, 'f', 2)
                    .arg(d.cpuUsagePercent, 0, 'f', 1));
        } else {
            m_fpsLiveLabel->setText(tr("FPS: --"));
            m_perfLiveLabel->setText(tr("Recording finished."));
        }
    }
    updateIcons();
    emit configurationChanged();
}

void RecorderPage::onStatsUpdated(const EncodingStats& stats) {
    m_timerLabel->setText(FormatUtils::formatDurationMs(stats.elapsedMs));
    m_fpsLiveLabel->setText(
        tr("Cap: %1  Enc: %2 / %3 FPS")
            .arg(stats.captureFps, 0, 'f', 1)
            .arg(stats.currentFps, 0, 'f', 1)
            .arg(stats.requestedFps));
    m_sizeLiveLabel->setText(tr("Size: %1").arg(FormatUtils::formatBytes(stats.estimatedBytes)));
    const QString methodStr = m_activeCaptureMethod.isEmpty() ? m_selectedSource.name : m_activeCaptureMethod;
    m_perfLiveLabel->setText(
        tr("%1  •  Encoder: %2 (%3x)  •  CPU: %4%  •  Frames: %5  •  Dropped: %6")
            .arg(methodStr,
                 stats.activeEncoder.isEmpty() ? QStringLiteral("libx264") : stats.activeEncoder)
            .arg(stats.encodingSpeed, 0, 'f', 2)
            .arg(stats.cpuUsagePercent, 0, 'f', 1)
            .arg(stats.encodedFrames)
            .arg(stats.droppedFrames));
}
