#pragma once

#include "audio/IAudioBackend.h"
#include "capture/ICaptureBackend.h"
#include <QWidget>

class AboutPage : public QWidget {
    Q_OBJECT
public:
    explicit AboutPage(ICaptureBackend* capture, IAudioBackend* audio, QWidget* parent = nullptr);
};
