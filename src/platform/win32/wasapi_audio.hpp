#pragma once

#ifdef _WIN32

#include <functional>
#include <string>

namespace grip {

class WasapiAudio {
public:
    WasapiAudio();
    ~WasapiAudio();

    WasapiAudio(const WasapiAudio&) = delete;
    WasapiAudio& operator=(const WasapiAudio&) = delete;

    void start();
    void stop();

    void unlock_scuf_headset();
    void set_sidetone(int level);
    void toggle_audio_mute(const std::function<void(bool)>& done);
    void toggle_mic_mute(const std::function<void(bool)>& done);
    void adjust_volume(int percent_delta);
    void refresh_mute_states(const std::function<void(bool, bool)>& done);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace grip

#endif
