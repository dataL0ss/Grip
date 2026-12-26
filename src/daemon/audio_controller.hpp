#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>

namespace grip {

// Runs PipeWire (wpctl/pactl) and ALSA (amixer) audio operations off the input thread.
class AudioController {
public:
    AudioController();
    ~AudioController();

    AudioController(const AudioController&) = delete;
    AudioController& operator=(const AudioController&) = delete;

    void stop();

    void unlock_scuf_headset_volume();
    void set_sidetone(int level_0_to_13);
    void toggle_audio_mute(std::function<void(bool)> on_result = {});
    void toggle_mic_mute(std::function<void(bool)> on_result = {});
    void adjust_volume(int delta_percent);
    void refresh_mute_states(std::function<void(bool audio_muted, bool mic_muted)> on_result);

private:
    void worker_loop();
    void post(std::function<void()> job);

    std::mutex mu_;
    std::condition_variable cv_;
    std::queue<std::function<void()>> jobs_;
    bool stopping_ = false;
    std::thread worker_;
};

}  // namespace grip
