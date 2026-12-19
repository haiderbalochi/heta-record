#pragma once

#include <QIcon>
#include <QImage>
#include <QMetaType>
#include <QPixmap>
#include <QRect>
#include <QString>
#include <cstdint>

enum class CaptureSourceType {
    None = 0,
    Window,
    Display
};

struct CaptureSourceInfo {
    CaptureSourceType type = CaptureSourceType::None;
    QString id;
    QString name;
    QString detail;
    quint64 nativeHandle = 0;
    quint64 processId = 0;
    QRect geometry;
    QIcon icon;
    QPixmap thumbnail;

    bool isValid() const {
        return type != CaptureSourceType::None && !id.isEmpty();
    }
};

struct VideoFrame {
    QImage image; // Stored as QImage::Format_RGB32 / Format_ARGB32 (BGRA bytes on x86_64)
    qint64 timestampNs = 0;
    bool windowMinimized = false;
    bool sourceClosed = false;
};

Q_DECLARE_METATYPE(CaptureSourceInfo)
Q_DECLARE_METATYPE(VideoFrame)
