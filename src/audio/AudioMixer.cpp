#include "audio/AudioMixer.h"

#include <algorithm>
#include <cmath>

AudioMixer::AudioMixer() = default;

void AudioMixer::reset() {
    QMutexLocker locker(&m_mutex);
    m_desktopQueue.clear();
    m_windowQueue.clear();
}

void AudioMixer::setDesktopEnabled(bool enabled) {
    m_desktopEnabled.store(enabled);
}

void AudioMixer::setWindowEnabled(bool enabled) {
    m_windowEnabled.store(enabled);
}

void AudioMixer::setDesktopGain(float gain) {
    m_desktopGain.store(std::clamp(gain, 0.0f, 1.5f));
}

void AudioMixer::setWindowGain(float gain) {
    m_windowGain.store(std::clamp(gain, 0.0f, 1.5f));
}

void AudioMixer::pushDesktopSamples(const float* interleavedStereo, size_t frameCount) {
    if (!interleavedStereo || frameCount == 0) return;
    const size_t count = frameCount * kChannels;
    QMutexLocker locker(&m_mutex);
    for (size_t i = 0; i < count; ++i) {
        m_desktopQueue.push_back(interleavedStereo[i]);
    }
    while (m_desktopQueue.size() > kMaxBufferedSamples) {
        m_desktopQueue.pop_front();
    }
}

void AudioMixer::pushWindowSamples(const float* interleavedStereo, size_t frameCount) {
    if (!interleavedStereo || frameCount == 0) return;
    const size_t count = frameCount * kChannels;
    QMutexLocker locker(&m_mutex);
    for (size_t i = 0; i < count; ++i) {
        m_windowQueue.push_back(interleavedStereo[i]);
    }
    while (m_windowQueue.size() > kMaxBufferedSamples) {
        m_windowQueue.pop_front();
    }
}

void AudioMixer::computeLevels(const float* samples, size_t sampleCount, float& outRmsNorm, float& outPeakNorm) {
    if (!samples || sampleCount == 0) {
        outRmsNorm = 0.0f;
        outPeakNorm = 0.0f;
        return;
    }
    double sumSq = 0.0;
    float peak = 0.0f;
    for (size_t i = 0; i < sampleCount; ++i) {
        const float v = std::abs(samples[i]);
        if (v > peak) peak = v;
        sumSq += static_cast<double>(v) * static_cast<double>(v);
    }
    const float rms = static_cast<float>(std::sqrt(sumSq / static_cast<double>(sampleCount)));
    // Convert linear amplitude to perceptual dB scale [-60 dB .. 0 dB] -> [0 .. 1]
    auto toNorm = [](float lin) -> float {
        if (lin <= 1e-4f) return 0.0f;
        const float db = 20.0f * std::log10(lin);
        return std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
    };
    outRmsNorm = toNorm(rms);
    outPeakNorm = toNorm(peak);
}

AudioChunk AudioMixer::mixFrames(size_t frameCount,
                                 qint64 timestampNs,
                                 float& outDesktopRms,
                                 float& outDesktopPeak,
                                 float& outWindowRms,
                                 float& outWindowPeak) {
    AudioChunk out;
    out.sampleRate = kSampleRate;
    out.channels = kChannels;
    out.timestampNs = timestampNs;

    const size_t totalSamples = frameCount * kChannels;
    out.samples.assign(totalSamples, 0.0f);

    std::vector<float> desktopBuf(totalSamples, 0.0f);
    std::vector<float> windowBuf(totalSamples, 0.0f);

    const bool deskOn = m_desktopEnabled.load();
    const bool winOn = m_windowEnabled.load();
    const float deskGain = m_desktopGain.load();
    const float winGain = m_windowGain.load();

    {
        QMutexLocker locker(&m_mutex);
        const size_t deskAvail = std::min(totalSamples, m_desktopQueue.size());
        for (size_t i = 0; i < deskAvail; ++i) {
            desktopBuf[i] = m_desktopQueue.front() * deskGain;
            m_desktopQueue.pop_front();
        }
        if (!deskOn) {
            std::fill(desktopBuf.begin(), desktopBuf.end(), 0.0f);
        }

        const size_t winAvail = std::min(totalSamples, m_windowQueue.size());
        for (size_t i = 0; i < winAvail; ++i) {
            windowBuf[i] = m_windowQueue.front() * winGain;
            m_windowQueue.pop_front();
        }
        if (!winOn) {
            std::fill(windowBuf.begin(), windowBuf.end(), 0.0f);
        }
    }

    computeLevels(desktopBuf.data(), totalSamples, outDesktopRms, outDesktopPeak);
    computeLevels(windowBuf.data(), totalSamples, outWindowRms, outWindowPeak);

    for (size_t i = 0; i < totalSamples; ++i) {
        const float sum = desktopBuf[i] + windowBuf[i];
        // Soft limiter to avoid harsh digital clipping when both buses are active
        out.samples[i] = (std::abs(sum) > 1.0f) ? std::tanh(sum) : sum;
    }

    return out;
}
