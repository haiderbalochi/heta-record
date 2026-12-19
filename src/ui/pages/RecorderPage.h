#pragma once

#include "audio/IAudioBackend.h"
#include "capture/ICaptureBackend.h"
#include "recorder/RecordingSession.h"
#include <QWidget>

class LevelMeterWidget;
class PreviewWidget;
class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QPushButton;
class QSlider;

class RecorderPage : public QWidget {
    Q_OBJECT
public:
    explicit RecorderPage(ICaptureBackend* capture,
                          IAudioBackend* audio,
                          RecordingSession* session,
                          QWidget* parent = nullptr);

    CaptureSourceInfo activeSource() const { return m_selectedSource; }
    int selectedResolutionHeight() const;
    int selectedFps() const;
    bool isDesktopAudioEnabled() const;
    bool isWindowAudioEnabled() const;

    void applySettingsDefaults();
    void updateIcons();
    void triggerQuickStart();

signals:
    void configurationChanged();

private slots:
    void openSourceContextMenu(const QPoint& globalPos);
    void selectWindowSource();
    void selectDisplaySource();
    void removeSource();
    void showSourceProperties();
    void refreshPreviewSnapshot();

    void onStartClicked();
    void onPauseResumeClicked();
    void onStopClicked();

    void onSessionStateChanged(RecordingState state);
    void onStatsUpdated(const EncodingStats& stats);

private:
    void updateResolutionSummary();
    void syncLowEndPresetSelection();
    void populateEncoderOptions();
    void resolvedQualitySettings(QString& outPreset, int& outCrf) const;
    QString selectedEncoderPreference() const;
    void refreshAudioCapabilitiesAndDevices();
    void setSelectedSource(const CaptureSourceInfo& source);

    ICaptureBackend* m_capture = nullptr;
    IAudioBackend* m_audio = nullptr;
    RecordingSession* m_session = nullptr;

    CaptureSourceInfo m_selectedSource;

    // Source & Preview
    QFrame* m_sourceCard = nullptr;
    PreviewWidget* m_previewWidget = nullptr;
    QLabel* m_sourceTitleLabel = nullptr;
    QLabel* m_sourceSubtitleLabel = nullptr;
    QPushButton* m_capWindowBtn = nullptr;
    QPushButton* m_capDisplayBtn = nullptr;
    QPushButton* m_propsBtn = nullptr;
    QPushButton* m_removeBtn = nullptr;
    QCheckBox* m_previewToggle = nullptr;
    QPushButton* m_refreshSnapBtn = nullptr;

    // Video Settings
    QComboBox* m_lowEndPresetCombo = nullptr;
    QComboBox* m_resCombo = nullptr;
    QComboBox* m_fpsCombo = nullptr;
    QComboBox* m_qualityCombo = nullptr;
    QComboBox* m_encoderCombo = nullptr;
    QLabel* m_outputResLabel = nullptr;
    QLabel* m_lowEndHintLabel = nullptr;

    // Independent Audio
    QCheckBox* m_windowAudioCheck = nullptr;
    QSlider* m_windowVolSlider = nullptr;
    QLabel* m_windowVolLabel = nullptr;
    LevelMeterWidget* m_windowMeter = nullptr;
    QLabel* m_windowStatusLabel = nullptr;

    QCheckBox* m_desktopAudioCheck = nullptr;
    QSlider* m_desktopVolSlider = nullptr;
    QLabel* m_desktopVolLabel = nullptr;
    LevelMeterWidget* m_desktopMeter = nullptr;
    QComboBox* m_desktopDeviceCombo = nullptr;
    QLabel* m_desktopStatusLabel = nullptr;

    // Recording Controls & Live Telemetry
    QPushButton* m_startBtn = nullptr;
    QPushButton* m_pauseBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QLabel* m_recBadge = nullptr;
    QLabel* m_timerLabel = nullptr;
    QLabel* m_fpsLiveLabel = nullptr;
    QLabel* m_resLiveLabel = nullptr;
    QLabel* m_sizeLiveLabel = nullptr;
    QLabel* m_perfLiveLabel = nullptr;
    QString m_activeCaptureMethod;
};
