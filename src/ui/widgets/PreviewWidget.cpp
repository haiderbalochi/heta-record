#include "ui/widgets/PreviewWidget.h"
#include "settings/AppSettings.h"
#include "ui/ThemeManager.h"

#include <QContextMenuEvent>
#include <QPainter>

PreviewWidget::PreviewWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(210);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_placeholder = tr("Right-click here to select a Window or Display source");
}

void PreviewWidget::setFrame(const QImage& image) {
    if (!m_previewEnabled || image.isNull()) return;
    m_pixmap = QPixmap::fromImage(image.scaled(size(), Qt::KeepAspectRatio, Qt::FastTransformation));
    update();
}

void PreviewWidget::setSnapshot(const QPixmap& pixmap) {
    m_pixmap = pixmap;
    update();
}

void PreviewWidget::setPreviewEnabled(bool enabled) {
    m_previewEnabled = enabled;
    update();
}

void PreviewWidget::setPlaceholderText(const QString& text) {
    m_placeholder = text;
    update();
}

void PreviewWidget::clear() {
    m_pixmap = QPixmap();
    update();
}

void PreviewWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const ThemePalette pal = ThemeManager::paletteFor(AppSettings::instance().theme());
    const QRect r = rect().adjusted(1, 1, -1, -1);

    p.setPen(QPen(pal.border, 1.0));
    p.setBrush(AppSettings::instance().theme() == AppTheme::Dark ? QColor("#0B0D11") : QColor("#EAECEF"));
    p.drawRoundedRect(r, 10.0, 10.0);

    if (!m_previewEnabled) {
        p.setPen(pal.textSecondary);
        p.drawText(r, Qt::AlignCenter | Qt::TextWordWrap,
                   tr("Preview disabled to save CPU & RAM (Low Resource Mode).\nRecording still captures normally."));
        return;
    }

    if (m_pixmap.isNull()) {
        p.setPen(pal.textSecondary);
        p.drawText(r.adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, m_placeholder);
        return;
    }

    const QSize scaledSize = m_pixmap.size().scaled(r.size() - QSize(12, 12), Qt::KeepAspectRatio);
    const QRect targetRect(
        r.x() + (r.width() - scaledSize.width()) / 2,
        r.y() + (r.height() - scaledSize.height()) / 2,
        scaledSize.width(),
        scaledSize.height());
    p.drawPixmap(targetRect, m_pixmap);
}

void PreviewWidget::contextMenuEvent(QContextMenuEvent* event) {
    emit contextMenuRequested(event->globalPos());
}
