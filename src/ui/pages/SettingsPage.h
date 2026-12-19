#pragma once

#include "audio/IAudioBackend.h"
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QSlider;
class QSpinBox;
class QTabWidget;

class SettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPage(IAudioBackend* audio, QWidget* parent = nullptr);

    void syncFromSettings();

signals:
    void defaultsApplied();

private slots:
    void runHardwareProbe();
    void refreshLogs();

private:
    IAudioBackend* m_audio = nullptr;

    // General
    QComboBox* m_langCombo = nullptr;
    QLineEdit* m_saveFolderEdit = nullptr;
    QCheckBox* m_startMinCheck = nullptr;
    QCheckBox* m_rememberThemeCheck = nullptr;

    // Appearance
    QComboBox* m_themeCombo = nullptr;
    QComboBox* m_scaleCombo = nullptr;

    // Recording
    QComboBox* m_defResCombo = nullptr;
    QComboBox* m_defFpsCombo = nullptr;
    QComboBox* m_encPrefCombo = nullptr;
    QComboBox* m_presetCombo = nullptr;
    QSpinBox* m_crfSpin = nullptr;
    QSpinBox* m_bitrateSpin = nullptr;
    QComboBox* m_formatCombo = nullptr;

    // Audio
    QCheckBox* m_defWinAudioCheck = nullptr;
    QCheckBox* m_defDeskAudioCheck = nullptr;
    QSlider* m_defWinVolSlider = nullptr;
    QSlider* m_defDeskVolSlider = nullptr;
    QComboBox* m_defAudioDevCombo = nullptr;

    // Performance
    QCheckBox* m_lowResModeCheck = nullptr;
    QCheckBox* m_previewCheck = nullptr;
    QSpinBox* m_bufferDepthSpin = nullptr;
    QCheckBox* m_allowHwCheck = nullptr;
    QPlainTextEdit* m_hwProbeOutput = nullptr;

    // Advanced
    QCheckBox* m_diagModeCheck = nullptr;
    QPlainTextEdit* m_ffmpegDiagView = nullptr;
    QPlainTextEdit* m_logView = nullptr;
};
