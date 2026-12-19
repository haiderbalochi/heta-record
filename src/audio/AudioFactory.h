#pragma once

#include "audio/IAudioBackend.h"
#include <memory>

class AudioFactory {
public:
    static std::unique_ptr<IAudioBackend> createBackend(QObject* parent = nullptr);
};
