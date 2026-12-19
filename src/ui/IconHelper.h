#pragma once

#include "settings/AppSettings.h"
#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

class IconHelper {
public:
    static QIcon themedIcon(const QString& svgResourceName, AppTheme theme, int sizePx = 20);
    static QIcon coloredIcon(const QString& svgResourceName, const QColor& color, int sizePx = 20);
    static QPixmap coloredPixmap(const QString& svgResourceName, const QColor& color, int sizePx = 20);
};
