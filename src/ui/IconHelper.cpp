#include "ui/IconHelper.h"
#include "ui/ThemeManager.h"

#include <QFile>
#include <QPainter>
#include <QSvgRenderer>

QPixmap IconHelper::coloredPixmap(const QString& svgResourceName, const QColor& color, int sizePx) {
    QFile f(QStringLiteral(":/icons/") + svgResourceName);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QByteArray data = f.readAll();
    data.replace("currentColor", color.name(QColor::HexRgb).toUtf8());

    QSvgRenderer renderer(data);
    QPixmap pm(sizePx, sizePx);
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    renderer.render(&painter);
    return pm;
}

QIcon IconHelper::coloredIcon(const QString& svgResourceName, const QColor& color, int sizePx) {
    return QIcon(coloredPixmap(svgResourceName, color, sizePx));
}

QIcon IconHelper::themedIcon(const QString& svgResourceName, AppTheme theme, int sizePx) {
    const ThemePalette p = ThemeManager::paletteFor(theme);
    return coloredIcon(svgResourceName, p.textPrimary, sizePx);
}
