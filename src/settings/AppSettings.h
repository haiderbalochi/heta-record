#pragma once

#include <QObject>
#include <QString>

enum class AppTheme {
    Dark,
    Light
};

class AppSettings : public QObject {
    Q_OBJECT
public:
    static AppSettings& instance();

    void load();
    void save();
    void resetToDefaults();

    // General
    QString language() const { return m_language; }
    void setLanguage(const QString& lang);

    QString defaultSaveFolder() const { return m_defaultSaveFolder; }
    void setDefaultSaveFolder(const QString& folder);

    QString preferredExportFolder() const { return m_preferredExportFolder; }
    void setPreferredExportFolder(const QString& folder);

    bool startMinimized() const { return m_startMinimized; }
    void setStartMinimized(bool enabled);

    bool rememberTheme() const { return m_rememberTheme; }
    void setRememberTheme(bool enabled);

    // Appearance
    AppTheme theme() const { return m_theme; }
    void setTheme(AppTheme theme);

    double uiScale() const { return m_uiScale; }
    void setUiScale(double scale);

    // Recording
    int defaultResolutionHeight() const { return m_defaultResolutionHeight; }
    void setDefaultResolutionHeight(int height);

    int defaultFps() const { return m_defaultFps; }
    void setDefaultFps(int fps);

    QString encoderPreference() const { return m_encoderPreference; }
    void setEncoderPreference(const QString& pref);

    QString encoderPreset() const { return m_encoderPreset; }
    void setEncoderPreset(const QString& preset);

    int crf() const { return m_crf; }
    void setCrf(int crf);

    int targetBitrateKbps() const { return m_targetBitrateKbps; }
    void setTargetBitrateKbps(int kbps);

    QString videoFormat() const { return m_videoFormat; }
    void setVideoFormat(const QString& fmt);

    // Audio
    bool defaultWindowAudio() const { return m_defaultWindowAudio; }
    void setDefaultWindowAudio(bool on);

    bool defaultDesktopAudio() const { return m_defaultDesktopAudio; }
    void setDefaultDesktopAudio(bool on);

    int windowAudioVolume() const { return m_windowAudioVolume; }
    void setWindowAudioVolume(int vol);

    int desktopAudioVolume() const { return m_desktopAudioVolume; }
    void setDesktopAudioVolume(int vol);

    QString desktopAudioDeviceId() const { return m_desktopAudioDeviceId; }
    void setDesktopAudioDeviceId(const QString& id);

    // Performance
    bool lowResourceMode() const { return m_lowResourceMode; }
    void setLowResourceMode(bool enabled);

    bool previewEnabled() const { return m_previewEnabled; }
    void setPreviewEnabled(bool enabled);

    int frameBufferDepth() const { return m_frameBufferDepth; }
    void setFrameBufferDepth(int depth);

    bool allowHardwareEncoding() const { return m_allowHardwareEncoding; }
    void setAllowHardwareEncoding(bool allow);

    bool diagnosticMode() const { return m_diagnosticMode; }
    void setDiagnosticMode(bool enabled);

signals:
    void settingsChanged();
    void themeChanged(AppTheme theme);
    void uiScaleChanged(double scale);

private:
    explicit AppSettings(QObject* parent = nullptr);
    QString defaultVideosDir() const;

    QString m_language = QStringLiteral("en");
    QString m_defaultSaveFolder;
    QString m_preferredExportFolder;
    bool m_startMinimized = false;
    bool m_rememberTheme = true;

    AppTheme m_theme = AppTheme::Dark;
    double m_uiScale = 1.0;

    int m_defaultResolutionHeight = 480;
    int m_defaultFps = 30;
    QString m_encoderPreference = QStringLiteral("auto");
    QString m_encoderPreset = QStringLiteral("ultrafast");
    int m_crf = 21;
    int m_targetBitrateKbps = 0; // 0 = Auto (CRF for libx264, resolution/FPS-scaled CBR for HW encoders)
    QString m_videoFormat = QStringLiteral("mp4");

    bool m_defaultWindowAudio = false;
    bool m_defaultDesktopAudio = true;
    int m_windowAudioVolume = 100;
    int m_desktopAudioVolume = 100;
    QString m_desktopAudioDeviceId = QStringLiteral("default");

    bool m_lowResourceMode = true;
    bool m_previewEnabled = true;
    int m_frameBufferDepth = 4;
    bool m_allowHardwareEncoding = false;
    bool m_diagnosticMode = false;
};
