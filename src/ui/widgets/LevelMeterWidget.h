#pragma once

#include <QWidget>

class LevelMeterWidget : public QWidget {
    Q_OBJECT
public:
    explicit LevelMeterWidget(QWidget* parent = nullptr);

    void setLevels(float rmsNormalized, float peakNormalized);
    void reset();

    QSize sizeHint() const override { return QSize(140, 10); }
    QSize minimumSizeHint() const override { return QSize(60, 8); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    float m_rms = 0.0f;
    float m_peak = 0.0f;
};
