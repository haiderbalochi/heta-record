#include "audio/windows/WasapiAudioBackend.h"
#include "utilities/Logger.h"

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <initguid.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propsys.h>
#include <wrl/client.h>
#include <wrl/implements.h>

extern "C" {
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
}

#include <QStringList>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <functional>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

qint64 nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

DWORD getWindowsBuildNumber() {
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOEXW*);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return 0;
    auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
    if (!fn) return 0;
    OSVERSIONINFOEXW osv{};
    osv.dwOSVersionInfoSize = sizeof(osv);
    if (fn(&osv) == 0) {
        return osv.dwBuildNumber;
    }
    return 0;
}

class ProcessLoopbackCompletionHandler
    : public Microsoft::WRL::RuntimeClass<
          Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
          Microsoft::WRL::FtmBase,
          IActivateAudioInterfaceCompletionHandler> {
public:
    HANDLE eventHandle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HRESULT activateResult = E_FAIL;
    ComPtr<IAudioClient> audioClient;

    ~ProcessLoopbackCompletionHandler() override {
        if (eventHandle) CloseHandle(eventHandle);
    }

    STDMETHOD(ActivateCompleted)(IActivateAudioInterfaceAsyncOperation* operation) override {
        HRESULT hrActivate = E_FAIL;
        ComPtr<IUnknown> punk;
        HRESULT hr = operation->GetActivateResult(&hrActivate, &punk);
        if (SUCCEEDED(hr) && SUCCEEDED(hrActivate) && punk) {
            activateResult = punk.As(&audioClient);
        } else {
            activateResult = FAILED(hr) ? hr : hrActivate;
        }
        SetEvent(eventHandle);
        return S_OK;
    }
};

void pumpWasapiCapture(IAudioClient* client,
                       const WAVEFORMATEX* wfx,
                       std::atomic<bool>& stopRequested,
                       const std::function<void(const float*, size_t)>& pushFn) {
    if (!client || !wfx) return;

    ComPtr<IAudioCaptureClient> capture;
    if (FAILED(client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(capture.GetAddressOf())))) {
        return;
    }

    AVSampleFormat inFmt = AV_SAMPLE_FMT_FLT;
    if (wfx->wFormatTag == WAVE_FORMAT_PCM) {
        if (wfx->wBitsPerSample == 16) inFmt = AV_SAMPLE_FMT_S16;
        else if (wfx->wBitsPerSample == 32) inFmt = AV_SAMPLE_FMT_S32;
    } else if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        const auto* wfxe = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wfx);
        if (IsEqualGUID(wfxe->SubFormat, KSDATAFORMAT_SUBTYPE_PCM)) {
            if (wfx->wBitsPerSample == 16) inFmt = AV_SAMPLE_FMT_S16;
            else if (wfx->wBitsPerSample == 32) inFmt = AV_SAMPLE_FMT_S32;
        }
    }

    AVChannelLayout outLayout = AV_CHANNEL_LAYOUT_STEREO;
    AVChannelLayout inLayout{};
    av_channel_layout_default(&inLayout, std::max<int>(1, wfx->nChannels));

    SwrContext* swr = nullptr;
    if (swr_alloc_set_opts2(&swr, &outLayout, AV_SAMPLE_FMT_FLT, AudioMixer::kSampleRate,
                            &inLayout, inFmt, static_cast<int>(wfx->nSamplesPerSec), 0, nullptr) < 0 ||
        !swr || swr_init(swr) < 0) {
        if (swr) swr_free(&swr);
        return;
    }

    if (FAILED(client->Start())) {
        swr_free(&swr);
        return;
    }

    std::vector<float> outBuf;
    while (!stopRequested.load()) {
        UINT32 packetLength = 0;
        if (FAILED(capture->GetNextPacketSize(&packetLength))) break;
        if (packetLength == 0) {
            Sleep(5);
            continue;
        }
        while (packetLength > 0 && !stopRequested.load()) {
            BYTE* data = nullptr;
            UINT32 numFrames = 0;
            DWORD flags = 0;
            if (FAILED(capture->GetBuffer(&data, &numFrames, &flags, nullptr, nullptr))) break;

            if (numFrames > 0) {
                if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                    const size_t silentFrames = static_cast<size_t>(numFrames) * AudioMixer::kSampleRate /
                                                std::max<DWORD>(1, wfx->nSamplesPerSec);
                    if (silentFrames > 0) {
                        outBuf.assign(silentFrames * AudioMixer::kChannels, 0.0f);
                        pushFn(outBuf.data(), silentFrames);
                    }
                } else {
                    const int maxOut = swr_get_out_samples(swr, static_cast<int>(numFrames)) + 32;
                    outBuf.resize(static_cast<size_t>(maxOut) * AudioMixer::kChannels);
                    const uint8_t* inPtr[1] = { data };
                    uint8_t* outPtr[1] = { reinterpret_cast<uint8_t*>(outBuf.data()) };
                    const int converted = swr_convert(swr, outPtr, maxOut, inPtr, static_cast<int>(numFrames));
                    if (converted > 0) {
                        pushFn(outBuf.data(), static_cast<size_t>(converted));
                    }
                }
            }
            capture->ReleaseBuffer(numFrames);
            if (FAILED(capture->GetNextPacketSize(&packetLength))) break;
        }
    }

    client->Stop();
    swr_free(&swr);
}

} // namespace

WasapiAudioBackend::WasapiAudioBackend(QObject* parent) : IAudioBackend(parent) {}

WasapiAudioBackend::~WasapiAudioBackend() {
    stop();
}

bool WasapiAudioBackend::supportsProcessLoopback() {
    return getWindowsBuildNumber() >= 20348;
}

AudioCapabilities WasapiAudioBackend::queryCapabilities(quint64 targetProcessId, const QString& /*targetAppName*/) const {
    AudioCapabilities caps;
    const auto devs = enumerateDesktopDevices();
    caps.desktopAudioSupported = !devs.isEmpty();
    caps.desktopAudioNotice = caps.desktopAudioSupported
                                  ? tr("WASAPI loopback ready.")
                                  : tr("No active Windows audio playback device found.");

    if (!supportsProcessLoopback()) {
        caps.windowAudioSupported = false;
        caps.windowAudioNotice = tr("Per-window audio requires Windows 10 Build 20348+ or Windows 11. Please enable Desktop Audio instead.");
    } else if (targetProcessId == 0) {
        caps.windowAudioSupported = true;
        caps.windowAudioNotice = tr("WASAPI Process Loopback ready. Select a window to isolate its audio.");
    } else {
        caps.windowAudioSupported = true;
        caps.windowAudioNotice = tr("WASAPI Process Loopback ready (PID %1).").arg(targetProcessId);
    }
    return caps;
}

QList<AudioDeviceInfo> WasapiAudioBackend::enumerateDesktopDevices() const {
    QList<AudioDeviceInfo> devices;
    const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    ComPtr<IMMDeviceEnumerator> enumerator;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(enumerator.GetAddressOf())))) {
        QString defaultId;
        ComPtr<IMMDevice> defDev;
        if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &defDev)) && defDev) {
            LPWSTR idStr = nullptr;
            if (SUCCEEDED(defDev->GetId(&idStr)) && idStr) {
                defaultId = QString::fromWCharArray(idStr);
                CoTaskMemFree(idStr);
            }
        }

        ComPtr<IMMDeviceCollection> col;
        if (SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col)) && col) {
            UINT count = 0;
            col->GetCount(&count);
            for (UINT i = 0; i < count; ++i) {
                ComPtr<IMMDevice> dev;
                if (FAILED(col->Item(i, &dev)) || !dev) continue;
                LPWSTR idStr = nullptr;
                if (FAILED(dev->GetId(&idStr)) || !idStr) continue;
                const QString devId = QString::fromWCharArray(idStr);
                CoTaskMemFree(idStr);

                QString friendly = devId;
                ComPtr<IPropertyStore> props;
                if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
                    PROPVARIANT pv{};
                    PropVariantInit(&pv);
                    if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal) {
                        friendly = QString::fromWCharArray(pv.pwszVal);
                    }
                    PropVariantClear(&pv);
                }

                AudioDeviceInfo info;
                info.id = devId;
                info.name = friendly;
                info.isDefault = (devId == defaultId);
                info.isMonitor = true;
                devices.append(info);
            }
        }
    }

    if (SUCCEEDED(hrCom)) CoUninitialize();
    std::sort(devices.begin(), devices.end(), [](const AudioDeviceInfo& a, const AudioDeviceInfo& b) {
        return a.isDefault && !b.isDefault;
    });
    return devices;
}

bool WasapiAudioBackend::start(bool enableDesktop,
                               bool enableWindow,
                               const QString& desktopDeviceId,
                               quint64 targetProcessId,
                               const QString& /*targetAppName*/,
                               QString* warningOut) {
    stop();

    m_mixer.reset();
    m_mixer.setDesktopEnabled(enableDesktop);
    m_mixer.setWindowEnabled(enableWindow);
    m_targetPid = targetProcessId;

    QStringList warnings;
    if (enableWindow && (!supportsProcessLoopback() || targetProcessId == 0)) {
        const QString msg = !supportsProcessLoopback()
                                ? tr("Per-window audio is unsupported on this Windows build (<20348). Use Desktop Audio instead.")
                                : tr("Selected window has no process ID for process audio loopback.");
        warnings << msg;
        emit windowStatusChanged(msg, false);
    }

    if (warningOut && !warnings.isEmpty()) {
        *warningOut = warnings.join(" ");
    }

    m_stopRequested = false;
    m_running = true;

    m_desktopThread = std::thread(&WasapiAudioBackend::desktopCaptureLoop, this, desktopDeviceId);
    if (supportsProcessLoopback() && targetProcessId > 0) {
        m_processThread = std::thread(&WasapiAudioBackend::processCaptureLoop, this, targetProcessId);
    }
    m_mixerThread = std::thread(&WasapiAudioBackend::mixerLoop, this);
    return true;
}

void WasapiAudioBackend::stop() {
    m_stopRequested = true;
    if (m_desktopThread.joinable()) m_desktopThread.join();
    if (m_processThread.joinable()) m_processThread.join();
    if (m_mixerThread.joinable()) m_mixerThread.join();
    m_running = false;
}

void WasapiAudioBackend::setDesktopEnabled(bool enabled) {
    m_mixer.setDesktopEnabled(enabled);
    emit desktopStatusChanged(enabled ? tr("Desktop audio active") : tr("Desktop audio muted"), enabled);
}

void WasapiAudioBackend::setWindowEnabled(bool enabled) {
    m_mixer.setWindowEnabled(enabled);
    emit windowStatusChanged(enabled ? tr("Window audio active") : tr("Window audio muted"), enabled);
}

void WasapiAudioBackend::setDesktopGain(float linearGain) {
    m_mixer.setDesktopGain(linearGain);
}

void WasapiAudioBackend::setWindowGain(float linearGain) {
    m_mixer.setWindowGain(linearGain);
}

void WasapiAudioBackend::updateTargetWindow(quint64 targetProcessId, const QString& /*targetAppName*/) {
    m_targetPid = targetProcessId;
}

void WasapiAudioBackend::desktopCaptureLoop(QString deviceId) {
    const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(enumerator.GetAddressOf())))) {
        if (deviceId.isEmpty() || deviceId == "default") {
            enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        } else {
            const std::wstring wid = deviceId.toStdWString();
            if (FAILED(enumerator->GetDevice(wid.c_str(), &device))) {
                enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
            }
        }
    }

    ComPtr<IAudioClient> client;
    WAVEFORMATEX* wfx = nullptr;
    if (device && SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf())))) {
        if (SUCCEEDED(client->GetMixFormat(&wfx)) && wfx) {
            if (SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 200000, 0, wfx, nullptr))) {
                emit desktopStatusChanged(m_mixer.desktopEnabled() ? tr("Desktop audio active (WASAPI)") : tr("Desktop audio muted"),
                                          m_mixer.desktopEnabled());
                pumpWasapiCapture(client.Get(), wfx, m_stopRequested, [this](const float* samples, size_t frames) {
                    m_mixer.pushDesktopSamples(samples, frames);
                });
            }
            CoTaskMemFree(wfx);
        }
    } else {
        emit desktopStatusChanged(tr("Desktop audio device unavailable"), false);
    }

    if (SUCCEEDED(hrCom)) CoUninitialize();
}

void WasapiAudioBackend::processCaptureLoop(quint64 targetPid) {
    const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    AUDIOCLIENT_ACTIVATION_PARAMS params{};
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    params.ProcessLoopbackParams.TargetProcessId = static_cast<DWORD>(targetPid);

    PROPVARIANT activateParams{};
    activateParams.vt = VT_BLOB;
    activateParams.blob.cbSize = sizeof(params);
    activateParams.blob.pBlobData = reinterpret_cast<BYTE*>(&params);

    auto handler = Microsoft::WRL::Make<ProcessLoopbackCompletionHandler>();
    ComPtr<IActivateAudioInterfaceAsyncOperation> asyncOp;
    HRESULT hr = ActivateAudioInterfaceAsync(
        VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
        __uuidof(IAudioClient),
        &activateParams,
        handler.Get(),
        &asyncOp);

    if (SUCCEEDED(hr)) {
        WaitForSingleObject(handler->eventHandle, 5000);
        if (SUCCEEDED(handler->activateResult) && handler->audioClient) {
            WAVEFORMATEX wfx{};
            wfx.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
            wfx.nChannels = 2;
            wfx.nSamplesPerSec = AudioMixer::kSampleRate;
            wfx.wBitsPerSample = 32;
            wfx.nBlockAlign = 8;
            wfx.nAvgBytesPerSec = AudioMixer::kSampleRate * 8;

            if (SUCCEEDED(handler->audioClient->Initialize(
                    AUDCLNT_SHAREMODE_SHARED,
                    AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                    200000, 0, &wfx, nullptr))) {
                emit windowStatusChanged(m_mixer.windowEnabled() ? tr("Window audio active (WASAPI)") : tr("Window audio muted"),
                                         m_mixer.windowEnabled());
                pumpWasapiCapture(handler->audioClient.Get(), &wfx, m_stopRequested, [this](const float* samples, size_t frames) {
                    m_mixer.pushWindowSamples(samples, frames);
                });
            }
        } else {
            emit windowStatusChanged(tr("Per-window audio loopback failed to initialize on this Windows setup."), false);
        }
    }

    if (SUCCEEDED(hrCom)) CoUninitialize();
}

void WasapiAudioBackend::mixerLoop() {
    constexpr size_t kChunkFrames = 960;
    auto nextTick = std::chrono::steady_clock::now();
    int meterTick = 0;

    while (!m_stopRequested.load()) {
        nextTick += std::chrono::milliseconds(20);

        float dRms = 0.0f, dPeak = 0.0f, wRms = 0.0f, wPeak = 0.0f;
        AudioChunk chunk = m_mixer.mixFrames(kChunkFrames, nowNs(), dRms, dPeak, wRms, wPeak);
        emit mixedAudioReady(chunk);

        if (++meterTick % 3 == 0) {
            emit desktopLevelChanged(dRms, dPeak);
            emit windowLevelChanged(wRms, wPeak);
        }

        const auto now = std::chrono::steady_clock::now();
        if (nextTick > now) {
            std::this_thread::sleep_until(nextTick);
        } else {
            nextTick = now;
        }
    }
}
