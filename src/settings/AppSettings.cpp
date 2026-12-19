#include "settings/AppSettings.h"
#include "utilities/FormatUtils.h"

#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>

AppSettings& AppSettings::instance() {
    static AppSettings inst;
    return inst;
}

AppSettings::AppSettings(QObject* parent) : QObject(parent) {
    load();
}

QString AppSettings::defaultVideosDir() const {
    QString movies = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (movies.isEmpty()) {
        movies = QDir::homePath() + "/Videos";
    }
    return QDir(movies).filePath(QStringLiteral("HetaRecord"));
}

void AppSettings::load() {
    QSettings s(QStringLiteral("HetaRecord"), QStringLiteral("HetaRecord"));

    const QString fallbackDir = defaultVideosDir();
    QDir().mkpath(fallbackDir);

    m_language = s.value("general/language", "en").toString();
    m_defaultSaveFolder = s.value("general/defaultSaveFolder", fallbackDir).toString();
    m_preferredExportFolder = s.value("general/preferredExportFolder", fallbackDir).toString();
    m_startMinimized = s.value("general/startMinimized", false).toBool();
    m_rememberTheme = s.value("general/rememberTheme", true).toBool();

    const QString themeStr = s.value("appearance/theme", "dark").toString();
    if (m_rememberTheme) {
        m_theme = (themeStr == "light") ? AppTheme::Light : AppTheme::Dark;
    } else {
        m_theme = AppTheme::Dark;
    }
    m_uiScale = std::clamp(s.value("appearance/uiScale", 1.0).toDouble(), 0.9, 1.5);

    m_defaultResolutionHeight = FormatUtils::normalizeResolutionHeight(
        s.value("recording/resolutionHeight", 480).toInt());
    m_defaultFps = s.value("recording/fps", 30).toInt();
    if (m_defaultFps != 15 && m_defaultFps != 20 && m_defaultFps != 24 && m_defaultFps != 30 && m_defaultFps != 60) {
        m_defaultFps = 30;
    }
    m_encoderPreference = s.value("recording/encoderPreference", "auto").toString();
    m_encoderPreset = s.value("recording/encoderPreset", "ultrafast").toString();
    if (m_encoderPreset != "ultrafast" && m_encoderPreset != "superfast" &&
        m_encoderPreset != "veryfast" && m_encoderPreset != "faster") {
        m_encoderPreset = QStringLiteral("ultrafast");
    }
    m_crf = std::clamp(s.value("recording/crf", 21).toInt(), 15, 35);
    m_targetBitrateKbps = std::clamp(s.value("recording/bitrateKbps", 0).toInt(), 0, 25000);
    m_videoFormat = s.value("recording/videoFormat", "mp4").toString();
    if (m_videoFormat != "mp4" && m_videoFormat != "mkv") {
        m_videoFormat = "mp4";
    }

    m_defaultWindowAudio = s.value("audio/defaultWindowAudio", false).toBool();
    m_defaultDesktopAudio = s.value("audio/defaultDesktopAudio", true).toBool();
    m_windowAudioVolume = std::clamp(s.value("audio/windowVolume", 100).toInt(), 0, 150);
    m_desktopAudioVolume = std::clamp(s.value("audio/desktopVolume", 100).toInt(), 0, 150);
    m_desktopAudioDeviceId = s.value("audio/desktopDeviceId", "default").toString();

    m_lowResourceMode = s.value("performance/lowResourceMode", true).toBool();
    m_previewEnabled = s.value("performance/previewEnabled", true).toBool();
    m_frameBufferDepth = std::clamp(s.value("performance/frameBufferDepth", 4).toInt(), 2, 16);
    m_allowHardwareEncoding = s.value("performance/allowHardwareEncoding", false).toBool();
    m_diagnosticMode = s.value("advanced/diagnosticMode", false).toBool();
}

void AppSettings::save() {
    QSettings s(QStringLiteral("HetaRecord"), QStringLiteral("HetaRecord"));

    s.setValue("general/language", m_language);
    s.setValue("general/defaultSaveFolder", m_defaultSaveFolder);
    s.setValue("general/preferredExportFolder", m_preferredExportFolder);
    s.setValue("general/startMinimized", m_startMinimized);
    s.setValue("general/rememberTheme", m_rememberTheme);

    s.setValue("appearance/theme", (m_theme == AppTheme::Light) ? "light" : "dark");
    s.setValue("appearance/uiScale", m_uiScale);

    s.setValue("recording/resolutionHeight", m_defaultResolutionHeight);
    s.setValue("recording/fps", m_defaultFps);
    s.setValue("recording/encoderPreference", m_encoderPreference);
    s.setValue("recording/encoderPreset", m_encoderPreset);
    s.setValue("recording/crf", m_crf);
    s.setValue("recording/bitrateKbps", m_targetBitrateKbps);
    s.setValue("recording/videoFormat", m_videoFormat);

    s.setValue("audio/defaultWindowAudio", m_defaultWindowAudio);
    s.setValue("audio/defaultDesktopAudio", m_defaultDesktopAudio);
    s.setValue("audio/windowVolume", m_windowAudioVolume);
    s.setValue("audio/desktopVolume", m_desktopAudioVolume);
    s.setValue("audio/desktopDeviceId", m_desktopAudioDeviceId);

    s.setValue("performance/lowResourceMode", m_lowResourceMode);
    s.setValue("performance/previewEnabled", m_previewEnabled);
    s.setValue("performance/frameBufferDepth", m_frameBufferDepth);
    s.setValue("performance/allowHardwareEncoding", m_allowHardwareEncoding);
    s.setValue("advanced/diagnosticMode", m_diagnosticMode);
    s.sync();
}

void AppSettings::resetToDefaults() {
    QSettings s(QStringLiteral("HetaRecord"), QStringLiteral("HetaRecord"));
    s.clear();
    s.sync();
    load();
    emit themeChanged(m_theme);
    emit uiScaleChanged(m_uiScale);
    emit settingsChanged();
}

void AppSettings::setLanguage(const QString& lang) {
    if (m_language != lang) {
        m_language = lang;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setDefaultSaveFolder(const QString& folder) {
    if (m_defaultSaveFolder != folder) {
        m_defaultSaveFolder = folder;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setPreferredExportFolder(const QString& folder) {
    if (m_preferredExportFolder != folder) {
        m_preferredExportFolder = folder;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setStartMinimized(bool enabled) {
    if (m_startMinimized != enabled) {
        m_startMinimized = enabled;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setRememberTheme(bool enabled) {
    if (m_rememberTheme != enabled) {
        m_rememberTheme = enabled;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setTheme(AppTheme theme) {
    if (m_theme != theme) {
        m_theme = theme;
        save();
        emit themeChanged(m_theme);
        emit settingsChanged();
    }
}

void AppSettings::setUiScale(double scale) {
    scale = std::clamp(scale, 0.9, 1.5);
    if (std::abs(m_uiScale - scale) > 0.001) {
        m_uiScale = scale;
        save();
        emit uiScaleChanged(m_uiScale);
        emit settingsChanged();
    }
}

void AppSettings::setDefaultResolutionHeight(int height) {
    height = FormatUtils::normalizeResolutionHeight(height);
    if (m_defaultResolutionHeight != height) {
        m_defaultResolutionHeight = height;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setDefaultFps(int fps) {
    if (m_defaultFps != fps) {
        m_defaultFps = fps;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setEncoderPreference(const QString& pref) {
    if (m_encoderPreference != pref) {
        m_encoderPreference = pref;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setEncoderPreset(const QString& preset) {
    if (m_encoderPreset != preset) {
        m_encoderPreset = preset;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setCrf(int crf) {
    crf = std::clamp(crf, 15, 35);
    if (m_crf != crf) {
        m_crf = crf;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setTargetBitrateKbps(int kbps) {
    kbps = std::clamp(kbps, 0, 25000);
    if (m_targetBitrateKbps != kbps) {
        m_targetBitrateKbps = kbps;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setVideoFormat(const QString& fmt) {
    if (m_videoFormat != fmt) {
        m_videoFormat = fmt;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setDefaultWindowAudio(bool on) {
    if (m_defaultWindowAudio != on) {
        m_defaultWindowAudio = on;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setDefaultDesktopAudio(bool on) {
    if (m_defaultDesktopAudio != on) {
        m_defaultDesktopAudio = on;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setWindowAudioVolume(int vol) {
    vol = std::clamp(vol, 0, 150);
    if (m_windowAudioVolume != vol) {
        m_windowAudioVolume = vol;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setDesktopAudioVolume(int vol) {
    vol = std::clamp(vol, 0, 150);
    if (m_desktopAudioVolume != vol) {
        m_desktopAudioVolume = vol;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setDesktopAudioDeviceId(const QString& id) {
    if (m_desktopAudioDeviceId != id) {
        m_desktopAudioDeviceId = id;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setLowResourceMode(bool enabled) {
    if (m_lowResourceMode != enabled) {
        m_lowResourceMode = enabled;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setPreviewEnabled(bool enabled) {
    if (m_previewEnabled != enabled) {
        m_previewEnabled = enabled;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setFrameBufferDepth(int depth) {
    depth = std::clamp(depth, 2, 16);
    if (m_frameBufferDepth != depth) {
        m_frameBufferDepth = depth;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setAllowHardwareEncoding(bool allow) {
    if (m_allowHardwareEncoding != allow) {
        m_allowHardwareEncoding = allow;
        save();
        emit settingsChanged();
    }
}

void AppSettings::setDiagnosticMode(bool enabled) {
    if (m_diagnosticMode != enabled) {
        m_diagnosticMode = enabled;
        save();
        emit settingsChanged();
    }
}
