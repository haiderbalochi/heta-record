#include "ui/widgets/LevelMeterWidget.h"
#include "settings/AppSettings.h"
#include "ui/ThemeManager.h"

#include <QPainter>
#include <algorithm>
#include <cmath>

LevelMeterWidget::LevelMeterWidget(QWidget* parent) : QWidget(parent) {
    setFixedHeight(10);
}

void LevelMeterWidget::setLevels(float rmsNormalized, float peakNormalized) {
    const float r = std::clamp(rmsNormalized, 0.0f, 1.0f);
    const float p = std::clamp(peakNormalized, 0.0f, 1.0f);
    if (std::abs(r - m_rms) > 0.01f || std::abs(p - m_peak) > 0.01f) {
        m_rms = r;
        m_peak = p;
        update();
    }
}

void LevelMeterWidget::reset() {
    if (m_rms > 0.0f || m_peak > 0.0f) {
        m_rms = 0.0f;
        m_peak = 0.0f;
        update();
    }
}

void LevelMeterWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const ThemePalette pal = ThemeManager::paletteFor(AppSettings::instance().theme());
    const QRectF bgRect(0.0, 1.0, width(), height() - 2.0);
    painter.setPen(Qt::NoPen);
    painter.setBrush(pal.surfaceAltBg);
    painter.drawRoundedRect(bgRect, 4.0, 4.0);

    if (m_rms > 0.005f) {
        const double fillW = bgRect.width() * static_cast<double>(m_rms);
        QColor barColor = pal.success;
        if (m_peak > 0.90f) barColor = pal.danger;
        else if (m_peak > 0.72f) barColor = pal.warning;

        painter.setBrush(barColor);
        painter.drawRoundedRect(QRectF(bgRect.x(), bgRect.y(), fillW, bgRect.height()), 4.0, 4.0);
    }

    if (m_peak > 0.02f) {
        const double px = std::clamp(bgRect.width() * static_cast<double>(m_peak) - 2.0, 0.0, bgRect.width() - 2.0);
        painter.setBrush(pal.textPrimary);
        painter.drawRect(QRectF(px, bgRect.y(), 2.0, bgRect.height()));
    }
}
