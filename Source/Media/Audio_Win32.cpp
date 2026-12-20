#include "Media/Audio.h"

#include <windows.h>

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

namespace Player {

namespace {

// The interfaces' identifiers written out: __uuidof is a Microsoft extension the build refuses.
constexpr GUID kDeviceEnumeratorClass{0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
constexpr GUID kDeviceEnumerator{0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
constexpr GUID kAudioClient{0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
constexpr GUID kAudioRenderClient{0xF294ACFC, 0x3146, 0x4483, {0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2}};
constexpr GUID kIeeeFloat{0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

template <class T> void Drop(T*& p) {
    if (p != nullptr) p->Release(), p = nullptr;
}

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// WASAPI in shared mode, woken by the device: each wake fills what the device's buffer has free.
class WasapiAudio final : public Audio {
public:
    explicit WasapiAudio(Pull pull) : pull_(std::move(pull)) {}

    bool Start(std::string* error) {
        std::mutex wait;
        std::condition_variable ready;
        bool told = false, good = false;
        thread_ = std::thread([&, this] {
            const bool made = Open(error);
            {
                std::lock_guard<std::mutex> lock(wait);
                told = true, good = made;
            }
            ready.notify_one();
            if (made) Loop();
            Close();
        });
        std::unique_lock<std::mutex> lock(wait);
        ready.wait(lock, [&] { return told; });
        return good;
    }

    ~WasapiAudio() override {
        stop_ = true;
        if (wake_ != nullptr) SetEvent(wake_);
        if (thread_.joinable()) thread_.join();
        if (wake_ != nullptr) CloseHandle(wake_);
    }

    void SetPaused(bool paused) override { paused_ = paused; }

    double Heard() const override {
        std::lock_guard<std::mutex> lock(mark_);
        if (running_ <= 0.0) return heard_;
        // Between two wakes the play head goes on at the steady clock's pace, no further than a wake's worth.
        return heard_ + std::clamp(Now() - at_, 0.0, 0.05);
    }

private:
    static bool Fail(std::string* error, const char* what, HRESULT code) {
        if (error != nullptr) {
            char text[96];
            std::snprintf(text, sizeof text, "Audio: %s (0x%08lX)", what, static_cast<unsigned long>(code));
            *error = text;
        }
        return false;
    }

    bool Open(std::string* error) {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        com_ = SUCCEEDED(hr);
        IMMDeviceEnumerator* devices = nullptr;
        hr = CoCreateInstance(kDeviceEnumeratorClass, nullptr, CLSCTX_ALL, kDeviceEnumerator, reinterpret_cast<void**>(&devices));
        if (FAILED(hr)) return Fail(error, "no device enumerator", hr);
        IMMDevice* device = nullptr;
        hr = devices->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        Drop(devices);
        if (FAILED(hr)) return Fail(error, "no default output", hr);
        hr = device->Activate(kAudioClient, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client_));
        Drop(device);
        if (FAILED(hr)) return Fail(error, "the output did not open", hr);

        WAVEFORMATEXTENSIBLE format{};
        format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        format.Format.nChannels = kChannels;
        format.Format.nSamplesPerSec = kRate;
        format.Format.wBitsPerSample = 32;
        format.Format.nBlockAlign = kChannels * 4;
        format.Format.nAvgBytesPerSec = kRate * kChannels * 4;
        format.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
        format.Samples.wValidBitsPerSample = 32;
        format.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
        format.SubFormat = kIeeeFloat;
        // The system's mixer converts to the device's own rate and channels.
        const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &format.Format, nullptr);
        if (FAILED(hr)) return Fail(error, "the output refused stereo floats", hr);
        wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        hr = client_->SetEventHandle(wake_);
        if (FAILED(hr)) return Fail(error, "the output takes no event", hr);
        hr = client_->GetBufferSize(&capacity_);
        if (FAILED(hr)) return Fail(error, "the output has no buffer", hr);
        hr = client_->GetService(kAudioRenderClient, reinterpret_cast<void**>(&render_));
        if (FAILED(hr)) return Fail(error, "the output has no render service", hr);
        hr = client_->Start();
        if (FAILED(hr)) return Fail(error, "the output did not start", hr);
        return true;
    }

    void Loop() {
        std::uint64_t written = 0, silent = 0;
        while (!stop_) {
            WaitForSingleObject(wake_, 200);
            if (stop_) break;
            UINT32 queued = 0;
            if (FAILED(client_->GetCurrentPadding(&queued))) continue;
            // The play head among the callback's frames: everything written less what waits, less the silence written.
            const std::uint64_t head = written - std::min<std::uint64_t>(queued, written);
            const double heard = static_cast<double>(head - std::min(silent, head)) / kRate;
            const UINT32 free = capacity_ - queued;
            std::size_t had = 0;
            if (free > 0) {
                BYTE* bytes = nullptr;
                if (FAILED(render_->GetBuffer(free, &bytes))) continue;
                float* out = reinterpret_cast<float*>(bytes);
                if (!paused_) had = std::min<std::size_t>(pull_(out, free), free);
                std::memset(out + had * kChannels, 0, (free - had) * kChannels * sizeof(float));
                render_->ReleaseBuffer(free, 0);
                written += free, silent += free - had;
            }
            std::lock_guard<std::mutex> lock(mark_);
            heard_ = std::max(heard_, heard), at_ = Now();
            running_ = had > 0 ? 1.0 : 0.0;
        }
    }

    void Close() {
        if (client_ != nullptr) client_->Stop();
        Drop(render_), Drop(client_);
        if (com_) CoUninitialize();
    }

    Pull pull_;
    std::thread thread_;
    std::atomic<bool> stop_{false}, paused_{false};
    HANDLE wake_ = nullptr;
    IAudioClient* client_ = nullptr;
    IAudioRenderClient* render_ = nullptr;
    UINT32 capacity_ = 0;
    bool com_ = false;
    mutable std::mutex mark_;
    double heard_ = 0.0, at_ = 0.0, running_ = 0.0;
};

} // namespace

std::unique_ptr<Audio> Audio::Create(Pull pull, std::string* error) {
    auto audio = std::make_unique<WasapiAudio>(std::move(pull));
    if (!audio->Start(error)) return nullptr;
    return audio;
}

} // namespace Player
