#pragma once

#include <QDialog>
#include <QImage>

struct AVCodecContext;
struct AVFormatContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

class QLabel;
class QPushButton;
class QSlider;
class QTimer;

class PlayerDialog : public QDialog {
    Q_OBJECT
public:
    explicit PlayerDialog(const QString& filePath, QWidget* parent = nullptr);
    ~PlayerDialog() override;

private slots:
    void togglePlayPause();
    void onTick();
    void openExternalPlayer();

private:
    bool openVideo(const QString& filePath);
    void closeVideo();
    bool decodeNextFrame();

    QString m_filePath;
    QLabel* m_videoLabel = nullptr;
    QLabel* m_timeLabel = nullptr;
    QPushButton* m_playBtn = nullptr;
    QSlider* m_seekSlider = nullptr;
    QTimer* m_timer = nullptr;

    AVFormatContext* m_fmt = nullptr;
    AVCodecContext* m_dec = nullptr;
    AVFrame* m_frame = nullptr;
    AVPacket* m_pkt = nullptr;
    SwsContext* m_sws = nullptr;
    int m_videoIdx = -1;
    qint64 m_durationMs = 0;
    qint64 m_currentMs = 0;
    bool m_playing = false;
    bool m_eof = false;
};
