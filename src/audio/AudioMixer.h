#pragma once

#include "audio/AudioTypes.h"
#include <QMutex>
#include <atomic>
#include <deque>
#include <vector>

// Thread-safe dual-bus audio mixer (Desktop + Window) outputting 48kHz stereo float32 frames.
class AudioMixer {
public:
    static constexpr int kSampleRate = 48000;
    static constexpr int kChannels = 2;
    static constexpr size_t kMaxBufferedSamples = kSampleRate * kChannels * 1; // 1 sec max buffer

    AudioMixer();

    void reset();
    void setDesktopEnabled(bool enabled);
    void setWindowEnabled(bool enabled);
    void setDesktopGain(float gain);
    void setWindowGain(float gain);

    bool desktopEnabled() const { return m_desktopEnabled.load(); }
    bool windowEnabled() const { return m_windowEnabled.load(); }

    void pushDesktopSamples(const float* interleavedStereo, size_t frameCount);
    void pushWindowSamples(const float* interleavedStereo, size_t frameCount);

    // Pop up to `frameCount` mixed stereo frames. Always produces silence if enabled buses have no data yet.
    // Returns level metrics [0..1] for desktop and window.
    AudioChunk mixFrames(size_t frameCount,
                         qint64 timestampNs,
                         float& outDesktopRms,
                         float& outDesktopPeak,
                         float& outWindowRms,
                         float& outWindowPeak);

    static void computeLevels(const float* samples, size_t sampleCount, float& outRmsNorm, float& outPeakNorm);

private:
    std::atomic<bool> m_desktopEnabled{true};
    std::atomic<bool> m_windowEnabled{false};
    std::atomic<float> m_desktopGain{1.0f};
    std::atomic<float> m_windowGain{1.0f};

    QMutex m_mutex;
    std::deque<float> m_desktopQueue;
    std::deque<float> m_windowQueue;
};
