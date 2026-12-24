#include "platform/audio.h"

#include "paf/log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// After windows.h.
#include <audioclient.h>
#include <avrt.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace platform {
namespace {

using Microsoft::WRL::ComPtr;

constexpr DWORD kRate = 48000;

struct ComScope {
    ComScope() : result(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComScope() {
        if (SUCCEEDED(result)) CoUninitialize();
    }
    HRESULT result;
};

struct Event {
    HANDLE handle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~Event() {
        if (handle) CloseHandle(handle);
    }
};

ComPtr<IMMDevice> DefaultDevice(IMMDeviceEnumerator* devices) {
    ComPtr<IMMDevice> device;
    if (!devices || FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device))) return {};
    return device;
}

std::wstring DeviceId(IMMDevice* device) {
    LPWSTR id = nullptr;
    if (!device || FAILED(device->GetId(&id))) return {};
    std::wstring result = id;
    CoTaskMemFree(id);
    return result;
}

class Win32AudioOutput : public AudioOutput {
public:
    Win32AudioOutput() {
        // On a thread, so that this one's COM mode is left alone.
        std::thread([this] {
            const ComScope com;
            ComPtr<IMMDeviceEnumerator> devices;
            CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                             IID_PPV_ARGS(&devices));
            const ComPtr<IMMDevice> device = DefaultDevice(devices.Get());
            ComPtr<IAudioClient> client;
            WAVEFORMATEX* format = nullptr;
            if (device &&
                SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)) &&
                SUCCEEDED(client->GetMixFormat(&format))) {
                if (format->nChannels >= 6) channels_ = 6;
                CoTaskMemFree(format);
            }
        }).join();
    }

    ~Win32AudioOutput() override {
        SetEvent(stop_.handle);
        if (thread_.joinable()) thread_.join();
    }

    int channels() const override { return channels_; }

    void Start(Fill fill) override {
        fill_ = std::move(fill);
        thread_ = std::thread([this] { Run(); });
    }

private:
    void Run() {
        const ComScope com;
        DWORD task = 0;
        const HANDLE priority = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
        ComPtr<IMMDeviceEnumerator> devices;
        CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices));
        bool reported = false;
        do {
            const HRESULT result = Play(devices.Get());
            if (result != S_OK && !std::exchange(reported, true)) {
                paf::Log("audio: the output is not available ({:#x})",
                         static_cast<unsigned long>(result));
            }
            if (result == S_OK) reported = false;
        } while (!stopped_ && Discard());
        if (priority) AvRevertMmThreadCharacteristics(priority);
    }

    // Until told to stop, or until the output goes away or is no longer the
    // default one. S_OK if it played.
    HRESULT Play(IMMDeviceEnumerator* devices) {
        const ComPtr<IMMDevice> device = DefaultDevice(devices);
        if (!device) return AUDCLNT_E_DEVICE_INVALIDATED;
        const std::wstring id = DeviceId(device.Get());
        ComPtr<IAudioClient> client;
        HRESULT result = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client);
        if (FAILED(result)) return result;

        WAVEFORMATEXTENSIBLE format{};
        format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        format.Format.nChannels = static_cast<WORD>(channels_);
        format.Format.nSamplesPerSec = kRate;
        format.Format.wBitsPerSample = 32;
        format.Format.nBlockAlign = static_cast<WORD>(channels_ * 4);
        format.Format.nAvgBytesPerSec = kRate * format.Format.nBlockAlign;
        format.Format.cbSize = sizeof(format) - sizeof(format.Format);
        format.Samples.wValidBitsPerSample = 32;
        format.dwChannelMask = channels_ == 6 ? KSAUDIO_SPEAKER_5POINT1 : KSAUDIO_SPEAKER_STEREO;
        format.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
        result = client->Initialize(
            AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
            0, 0, &format.Format, nullptr);
        if (FAILED(result)) return result;
        const Event ready;
        UINT32 size = 0;
        ComPtr<IAudioRenderClient> render;
        if (FAILED(result = client->SetEventHandle(ready.handle)) ||
            FAILED(result = client->GetBufferSize(&size)) ||
            FAILED(result = client->GetService(IID_PPV_ARGS(&render)))) {
            return result;
        }

        bool started = false;
        auto checked = std::chrono::steady_clock::now();
        while (true) {
            UINT32 queued = 0;
            BYTE* data = nullptr;
            if (FAILED(client->GetCurrentPadding(&queued))) return S_OK;
            if (const UINT32 frames = size - queued; frames > 0) {
                if (FAILED(render->GetBuffer(frames, &data))) return S_OK;
                fill_({reinterpret_cast<float*>(data),
                       std::size_t{frames} * static_cast<std::size_t>(channels_)});
                render->ReleaseBuffer(frames, 0);
            }
            if (!started && FAILED(result = client->Start())) return result;
            started = true;
            const HANDLE events[] = {stop_.handle, ready.handle};
            if (WaitForMultipleObjects(2, events, FALSE, 1000) == WAIT_OBJECT_0) {
                stopped_ = true;
                client->Stop();
                return S_OK;
            }
            const auto now = std::chrono::steady_clock::now();
            if (now - checked > std::chrono::seconds(1)) {
                checked = now;
                if (DeviceId(DefaultDevice(devices).Get()) != id) return S_OK;
            }
        }
    }

    // Lets a moment of sound pass unheard. False when told to stop.
    bool Discard() {
        std::vector<float> samples;
        const auto start = std::chrono::steady_clock::now();
        std::size_t done = 0;
        while (done < kRate / 4) {
            if (WaitForSingleObject(stop_.handle, 10) == WAIT_OBJECT_0) return false;
            const std::chrono::duration<double> passed = std::chrono::steady_clock::now() - start;
            const auto due = std::min(static_cast<std::size_t>(passed.count() * kRate),
                                      std::size_t{kRate});
            samples.resize((due - done) * static_cast<std::size_t>(channels_));
            fill_(samples);
            done = due;
        }
        return true;
    }

    int channels_ = 2;
    bool stopped_ = false;
    Fill fill_;
    const Event stop_;
    std::thread thread_;
};

}  // namespace

std::unique_ptr<AudioOutput> AudioOutput::Create() { return std::make_unique<Win32AudioOutput>(); }

}  // namespace platform
