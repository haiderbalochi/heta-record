#pragma once

#include "settings/AppSettings.h"
#include <QColor>
#include <QString>

class QApplication;

struct ThemePalette {
    QColor windowBg;
    QColor sidebarBg;
    QColor cardBg;
    QColor surfaceAltBg;
    QColor border;
    QColor textPrimary;
    QColor textSecondary;
    QColor accent;
    QColor accentHover;
    QColor danger;
    QColor success;
    QColor warning;
};

class ThemeManager {
public:
    static ThemePalette paletteFor(AppTheme theme);
    static QString buildStyleSheet(AppTheme theme, double scale = 1.0);
    static void applyToApplication(QApplication* app, AppTheme theme, double scale = 1.0);
};
