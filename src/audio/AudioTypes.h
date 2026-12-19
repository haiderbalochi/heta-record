#pragma once

#include <QMetaType>
#include <QString>
#include <vector>

struct AudioDeviceInfo {
    QString id;
    QString name;
    bool isDefault = false;
    bool isMonitor = false;
};

struct AudioCapabilities {
    bool desktopAudioSupported = false;
    bool windowAudioSupported = false;
    QString desktopAudioNotice;
    QString windowAudioNotice;
};

struct AudioChunk {
    std::vector<float> samples; // interleaved stereo float32
    int sampleRate = 48000;
    int channels = 2;
    qint64 timestampNs = 0;
};

Q_DECLARE_METATYPE(AudioDeviceInfo)
Q_DECLARE_METATYPE(AudioCapabilities)
Q_DECLARE_METATYPE(AudioChunk)
