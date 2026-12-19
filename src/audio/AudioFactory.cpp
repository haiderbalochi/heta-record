#include "audio/AudioFactory.h"

#ifdef HETA_PLATFORM_LINUX
#include "audio/linux/PulsePipeWireAudioBackend.h"
#elif defined(HETA_PLATFORM_WINDOWS)
#include "audio/windows/WasapiAudioBackend.h"
#endif

std::unique_ptr<IAudioBackend> AudioFactory::createBackend(QObject* parent) {
#ifdef HETA_PLATFORM_LINUX
    return std::make_unique<PulsePipeWireAudioBackend>(parent);
#elif defined(HETA_PLATFORM_WINDOWS)
    return std::make_unique<WasapiAudioBackend>(parent);
#else
    Q_UNUSED(parent);
    return nullptr;
#endif
}
