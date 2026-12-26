#include "platform/win32/wasapi_audio.hpp"

#ifdef _WIN32

#include <algorithm>
#include <mutex>
#include <string>
#include <thread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <initguid.h>
#include <functiondiscoverykeys_devpkey.h>

namespace grip {

struct WasapiAudio::Impl {
    std::mutex mu;
    std::thread worker;
    HANDLE wake = nullptr;
    bool stop = false;
    bool have_audio = false;
    bool have_mic = false;
    bool audio_muted = false;
    bool mic_muted = false;

    enum class Job { None, Unlock, Sidetone, ToggleAudio, ToggleMic, Volume, Refresh };
    Job job = Job::None;
    int sidetone = 0;
    int volume_delta = 0;
    std::function<void(bool)> bool_done;
    std::function<void(bool, bool)> pair_done;

    static bool is_scuf(IMMDevice* device) {
        if (!device) return false;
        IPropertyStore* store = nullptr;
        if (FAILED(device->OpenPropertyStore(STGM_READ, &store)) || !store) return false;
        PROPVARIANT id;
        PropVariantInit(&id);
        bool match = false;
        if (SUCCEEDED(store->GetValue(PKEY_Device_InstanceId, &id)) && id.vt == VT_LPWSTR && id.pwszVal) {
            std::wstring text(id.pwszVal);
            match = text.find(L"VID_1B1C") != std::wstring::npos || text.find(L"VID_1b1c") != std::wstring::npos;
        }
        PropVariantClear(&id);
        store->Release();
        return match;
    }

    static IMMDevice* find_scuf(IMMDeviceEnumerator* en, EDataFlow flow) {
        IMMDeviceCollection* devices = nullptr;
        if (FAILED(en->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &devices)) || !devices) return nullptr;
        UINT count = 0;
        devices->GetCount(&count);
        IMMDevice* found = nullptr;
        for (UINT i = 0; i < count && !found; ++i) {
            IMMDevice* device = nullptr;
            if (FAILED(devices->Item(i, &device)) || !device) continue;
            if (is_scuf(device)) found = device;
            else device->Release();
        }
        devices->Release();
        return found;
    }

    void run() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IMMDeviceEnumerator* en = nullptr;
        CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                         reinterpret_cast<void**>(&en));
        while (!stop) {
            WaitForSingleObject(wake, 500);
            if (stop) break;
            Job current = Job::None;
            int side = 0;
            int delta = 0;
            std::function<void(bool)> bool_done;
            std::function<void(bool, bool)> pair_done;
            {
                std::lock_guard<std::mutex> lock(mu);
                current = job;
                job = Job::None;
                side = sidetone;
                delta = volume_delta;
                bool_done = this->bool_done;
                pair_done = this->pair_done;
                this->bool_done = nullptr;
                this->pair_done = nullptr;
            }
            if (!en || current == Job::None) continue;

            if (current == Job::Unlock) {
                if (IMMDevice* device = find_scuf(en, eRender)) {
                    IAudioEndpointVolume* vol = nullptr;
                    if (SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                                   reinterpret_cast<void**>(&vol))) &&
                        vol) {
                        vol->SetMute(FALSE, nullptr);
                        vol->SetMasterVolumeLevelScalar(1.0f, nullptr);
                        vol->Release();
                    }
                    device->Release();
                }
            } else if (current == Job::Sidetone) {
                if (IMMDevice* device = find_scuf(en, eCapture)) {
                    IAudioEndpointVolume* vol = nullptr;
                    if (SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                                   reinterpret_cast<void**>(&vol))) &&
                        vol) {
                        const float scalar = std::clamp(side, 0, 13) / 13.0f;
                        vol->SetMute(side <= 0 ? TRUE : FALSE, nullptr);
                        vol->SetMasterVolumeLevelScalar(scalar, nullptr);
                        vol->Release();
                    }
                    device->Release();
                }
            } else if (current == Job::ToggleAudio || current == Job::ToggleMic || current == Job::Volume ||
                       current == Job::Refresh) {
                auto endpoint = [&](EDataFlow flow) -> IAudioEndpointVolume* {
                    IMMDevice* device = nullptr;
                    en->GetDefaultAudioEndpoint(flow, eMultimedia, &device);
                    if (!device) return nullptr;
                    IAudioEndpointVolume* vol = nullptr;
                    device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&vol));
                    device->Release();
                    return vol;
                };
                if (current == Job::ToggleAudio) {
                    if (auto* vol = endpoint(eRender)) {
                        BOOL muted = FALSE;
                        vol->GetMute(&muted);
                        vol->SetMute(muted ? FALSE : TRUE, nullptr);
                        vol->GetMute(&muted);
                        audio_muted = muted == TRUE;
                        vol->Release();
                    }
                    if (bool_done) bool_done(audio_muted);
                } else if (current == Job::ToggleMic) {
                    if (auto* vol = endpoint(eCapture)) {
                        BOOL muted = FALSE;
                        vol->GetMute(&muted);
                        vol->SetMute(muted ? FALSE : TRUE, nullptr);
                        vol->GetMute(&muted);
                        mic_muted = muted == TRUE;
                        vol->Release();
                    }
                    if (bool_done) bool_done(mic_muted);
                } else if (current == Job::Volume) {
                    if (auto* vol = endpoint(eRender)) {
                        float level = 0;
                        vol->GetMasterVolumeLevelScalar(&level);
                        level = std::clamp(level + (delta / 100.0f), 0.0f, 1.0f);
                        vol->SetMasterVolumeLevelScalar(level, nullptr);
                        vol->Release();
                    }
                } else if (current == Job::Refresh) {
                    if (auto* vol = endpoint(eRender)) {
                        BOOL muted = FALSE;
                        vol->GetMute(&muted);
                        audio_muted = muted == TRUE;
                        vol->Release();
                    }
                    if (auto* vol = endpoint(eCapture)) {
                        BOOL muted = FALSE;
                        vol->GetMute(&muted);
                        mic_muted = muted == TRUE;
                        vol->Release();
                    }
                    if (pair_done) pair_done(audio_muted, mic_muted);
                }
            }
        }
        if (en) en->Release();
        CoUninitialize();
    }
};

WasapiAudio::WasapiAudio() : impl_(new Impl) {}

WasapiAudio::~WasapiAudio() {
    stop();
    delete impl_;
}

void WasapiAudio::start() {
    if (impl_->worker.joinable()) return;
    impl_->wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    impl_->stop = false;
    impl_->worker = std::thread([this] { impl_->run(); });
}

void WasapiAudio::stop() {
    if (!impl_->worker.joinable()) return;
    {
        std::lock_guard<std::mutex> lock(impl_->mu);
        impl_->stop = true;
    }
    if (impl_->wake) SetEvent(impl_->wake);
    impl_->worker.join();
    if (impl_->wake) {
        CloseHandle(impl_->wake);
        impl_->wake = nullptr;
    }
}

void WasapiAudio::unlock_scuf_headset() {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->job = Impl::Job::Unlock;
    if (impl_->wake) SetEvent(impl_->wake);
}

void WasapiAudio::set_sidetone(int level) {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->sidetone = level;
    impl_->job = Impl::Job::Sidetone;
    if (impl_->wake) SetEvent(impl_->wake);
}

void WasapiAudio::toggle_audio_mute(const std::function<void(bool)>& done) {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->bool_done = done;
    impl_->job = Impl::Job::ToggleAudio;
    if (impl_->wake) SetEvent(impl_->wake);
}

void WasapiAudio::toggle_mic_mute(const std::function<void(bool)>& done) {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->bool_done = done;
    impl_->job = Impl::Job::ToggleMic;
    if (impl_->wake) SetEvent(impl_->wake);
}

void WasapiAudio::adjust_volume(int percent_delta) {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->volume_delta = percent_delta;
    impl_->job = Impl::Job::Volume;
    if (impl_->wake) SetEvent(impl_->wake);
}

void WasapiAudio::refresh_mute_states(const std::function<void(bool, bool)>& done) {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->pair_done = done;
    impl_->job = Impl::Job::Refresh;
    if (impl_->wake) SetEvent(impl_->wake);
}

}  // namespace grip

#endif
