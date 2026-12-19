#include "ui/dialogs/PlayerDialog.h"
#include "utilities/FormatUtils.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

PlayerDialog::PlayerDialog(const QString& filePath, QWidget* parent)
    : QDialog(parent), m_filePath(filePath) {
    setWindowTitle(tr("Heta Record Player"));
    resize(780, 520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);

    m_videoLabel = new QLabel(this);
    m_videoLabel->setMinimumSize(480, 300);
    m_videoLabel->setAlignment(Qt::AlignCenter);
    m_videoLabel->setObjectName(QStringLiteral("SurfaceAlt"));
    root->addWidget(m_videoLabel, 1);

    m_seekSlider = new QSlider(Qt::Horizontal, this);
    m_seekSlider->setRange(0, 1000);
    root->addWidget(m_seekSlider);

    auto* ctrlRow = new QHBoxLayout();
    m_playBtn = new QPushButton(tr("Pause"), this);
    m_playBtn->setObjectName(QStringLiteral("PrimaryButton"));
    m_timeLabel = new QLabel(QStringLiteral("00:00:00 / 00:00:00"), this);
    auto* extBtn = new QPushButton(tr("Open in System Media Player"), this);
    auto* closeBtn = new QPushButton(tr("Close"), this);

    ctrlRow->addWidget(m_playBtn);
    ctrlRow->addWidget(m_timeLabel);
    ctrlRow->addStretch();
    ctrlRow->addWidget(extBtn);
    ctrlRow->addWidget(closeBtn);
    root->addLayout(ctrlRow);

    auto* hintLbl = new QLabel(tr("Built-in lightweight preview (video frames). Use 'Open in System Media Player' for full A/V playback."), this);
    hintLbl->setObjectName(QStringLiteral("MutedText"));
    root->addWidget(hintLbl);

    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, this, &PlayerDialog::onTick);
    connect(m_playBtn, &QPushButton::clicked, this, &PlayerDialog::togglePlayPause);
    connect(extBtn, &QPushButton::clicked, this, &PlayerDialog::openExternalPlayer);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_seekSlider, &QSlider::sliderReleased, this, [this]() {
        if (!m_fmt || m_durationMs <= 0) return;
        const qint64 targetUs = (static_cast<qint64>(m_seekSlider->value()) * m_durationMs * 1000LL) / 1000LL;
        av_seek_frame(m_fmt, -1, targetUs, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(m_dec);
        m_eof = false;
        decodeNextFrame();
    });

    if (openVideo(filePath)) {
        decodeNextFrame();
        m_playing = true;
        m_timer->start(33);
    } else {
        m_videoLabel->setText(tr("Unable to open video for preview."));
        m_playBtn->setEnabled(false);
    }
}

PlayerDialog::~PlayerDialog() {
    closeVideo();
}

bool PlayerDialog::openVideo(const QString& filePath) {
    if (avformat_open_input(&m_fmt, filePath.toUtf8().constData(), nullptr, nullptr) < 0) return false;
    if (avformat_find_stream_info(m_fmt, nullptr) < 0) return false;
    m_videoIdx = av_find_best_stream(m_fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (m_videoIdx < 0) return false;

    AVStream* vs = m_fmt->streams[m_videoIdx];
    const AVCodec* dec = avcodec_find_decoder(vs->codecpar->codec_id);
    if (!dec) return false;
    m_dec = avcodec_alloc_context3(dec);
    avcodec_parameters_to_context(m_dec, vs->codecpar);
    if (avcodec_open2(m_dec, dec, nullptr) < 0) return false;

    m_durationMs = m_fmt->duration > 0 ? m_fmt->duration / 1000LL : 0;
    AVRational fps = av_guess_frame_rate(m_fmt, vs, nullptr);
    const int intervalMs = (fps.num > 0 && fps.den > 0) ? std::clamp(1000 * fps.den / fps.num, 16, 100) : 33;
    m_timer->setInterval(intervalMs);

    m_frame = av_frame_alloc();
    m_pkt = av_packet_alloc();
    return true;
}

void PlayerDialog::closeVideo() {
    if (m_timer) m_timer->stop();
    if (m_sws) { sws_freeContext(m_sws); m_sws = nullptr; }
    if (m_frame) av_frame_free(&m_frame);
    if (m_pkt) av_packet_free(&m_pkt);
    if (m_dec) avcodec_free_context(&m_dec);
    if (m_fmt) avformat_close_input(&m_fmt);
}

bool PlayerDialog::decodeNextFrame() {
    if (!m_fmt || !m_dec || m_eof) return false;
    while (av_read_frame(m_fmt, m_pkt) >= 0) {
        if (m_pkt->stream_index == m_videoIdx) {
            if (avcodec_send_packet(m_dec, m_pkt) >= 0) {
                if (avcodec_receive_frame(m_dec, m_frame) >= 0) {
                    if (!m_sws) {
                        m_sws = sws_getContext(m_frame->width, m_frame->height,
                                               static_cast<AVPixelFormat>(m_frame->format),
                                               m_frame->width, m_frame->height, AV_PIX_FMT_BGRA,
                                               SWS_BILINEAR, nullptr, nullptr, nullptr);
                    }
                    if (m_sws) {
                        QImage img(m_frame->width, m_frame->height, QImage::Format_RGB32);
                        uint8_t* dst[1] = { img.bits() };
                        int stride[1] = { static_cast<int>(img.bytesPerLine()) };
                        sws_scale(m_sws, m_frame->data, m_frame->linesize, 0, m_frame->height, dst, stride);
                        m_videoLabel->setPixmap(QPixmap::fromImage(img).scaled(
                            m_videoLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
                    }
                    if (m_frame->pts != AV_NOPTS_VALUE) {
                        m_currentMs = av_rescale_q(m_frame->pts, m_fmt->streams[m_videoIdx]->time_base, AVRational{1, 1000});
                    }
                    m_timeLabel->setText(QString("%1 / %2")
                                             .arg(FormatUtils::formatDurationMs(m_currentMs),
                                                  FormatUtils::formatDurationMs(m_durationMs)));
                    if (m_durationMs > 0 && !m_seekSlider->isSliderDown()) {
                        m_seekSlider->setValue(static_cast<int>((m_currentMs * 1000LL) / m_durationMs));
                    }
                    av_packet_unref(m_pkt);
                    return true;
                }
            }
        }
        av_packet_unref(m_pkt);
    }
    m_eof = true;
    m_playing = false;
    m_playBtn->setText(tr("Replay"));
    return false;
}

void PlayerDialog::togglePlayPause() {
    if (m_eof) {
        av_seek_frame(m_fmt, -1, 0, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(m_dec);
        m_eof = false;
        m_playing = true;
        m_playBtn->setText(tr("Pause"));
        return;
    }
    m_playing = !m_playing;
    m_playBtn->setText(m_playing ? tr("Pause") : tr("Play"));
}

void PlayerDialog::onTick() {
    if (m_playing) {
        decodeNextFrame();
    }
}

void PlayerDialog::openExternalPlayer() {
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(m_filePath))) {
        QMessageBox::warning(this, tr("Open Player"), tr("Could not launch the system media player for %1").arg(m_filePath));
    }
}
