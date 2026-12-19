#pragma once

#include <QImage>
#include <QPixmap>
#include <QString>
#include <QWidget>

class PreviewWidget : public QWidget {
    Q_OBJECT
public:
    explicit PreviewWidget(QWidget* parent = nullptr);

    void setFrame(const QImage& image);
    void setSnapshot(const QPixmap& pixmap);
    void setPreviewEnabled(bool enabled);
    void setPlaceholderText(const QString& text);
    void clear();

signals:
    void contextMenuRequested(const QPoint& globalPos);

protected:
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    QPixmap m_pixmap;
    bool m_previewEnabled = true;
    QString m_placeholder;
};
