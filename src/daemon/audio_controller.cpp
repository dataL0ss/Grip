#include "daemon/audio_controller.hpp"
#include "daemon/device_discovery.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>

namespace grip {

namespace {

std::string run_capture(const std::string& cmd) {
    std::string full = "LC_ALL=C.UTF-8 " + cmd + " 2>/dev/null";
    FILE* pipe = ::popen(full.c_str(), "r");
    if (!pipe) return {};
    std::array<char, 256> buf{};
    std::string out;
    while (std::fgets(buf.data(), static_cast<int>(buf.size()), pipe)) {
        out += buf.data();
    }
    ::pclose(pipe);
    return out;
}

bool query_wpctl_muted(const char* target) {
    auto out = run_capture(std::string("wpctl get-volume ") + target);
    return out.find("[MUTED]") != std::string::npos;
}

}  // namespace

AudioController::AudioController() : worker_(&AudioController::worker_loop, this) {}

AudioController::~AudioController() {
    stop();
}

void AudioController::stop() {
    {
        std::lock_guard<std::mutex> lock(mu_);
        stopping_ = true;
        std::queue<std::function<void()>> empty;
        jobs_.swap(empty);
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void AudioController::post(std::function<void()> job) {
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (stopping_) return;
        jobs_.push(std::move(job));
    }
    cv_.notify_one();
}

void AudioController::worker_loop() {
    while (true) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lock(mu_);
            cv_.wait(lock, [&] { return stopping_ || !jobs_.empty(); });
            if (stopping_) return;
            job = std::move(jobs_.front());
            jobs_.pop();
        }
        try {
            job();
        } catch (...) {
        }
    }
}

void AudioController::unlock_scuf_headset_volume() {
    post([] {
        auto card = find_scuf_alsa_card();
        if (!card) return;
        // SCUF Envision V2 ALSA headphone control (index 1) initializes at 16,16 (-32 dB).
        // Set it to 32,32 (0 dB) so PipeWire has full headroom.
        std::string c = std::to_string(*card);
        run_capture("amixer -c " + c + " cset name='Headset Playback Volume',index=1 32,32");
        run_capture("amixer -c " + c + " cset name='Headset Playback Switch',index=1 on");
    });
}

void AudioController::set_sidetone(int level_0_to_13) {
    int lv = std::clamp(level_0_to_13, 0, 13);
    post([lv] {
        auto card = find_scuf_alsa_card();
        if (!card) return;
        std::string c = std::to_string(*card);
        if (lv <= 0) {
            run_capture("amixer -c " + c + " cset name='Headset Playback Switch',index=0 off");
        } else {
            run_capture("amixer -c " + c + " cset name='Headset Playback Switch',index=0 on");
            run_capture("amixer -c " + c + " cset name='Headset Playback Volume',index=0 " +
                        std::to_string(lv));
        }
    });
}

void AudioController::toggle_audio_mute(std::function<void(bool)> on_result) {
    post([cb = std::move(on_result)] {
        run_capture("wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle");
        bool muted = query_wpctl_muted("@DEFAULT_AUDIO_SINK@");
        if (cb) cb(muted);
    });
}

void AudioController::toggle_mic_mute(std::function<void(bool)> on_result) {
    post([cb = std::move(on_result)] {
        run_capture("wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle");
        bool muted = query_wpctl_muted("@DEFAULT_AUDIO_SOURCE@");
        if (cb) cb(muted);
    });
}

void AudioController::adjust_volume(int delta_percent) {
    post([delta_percent] {
        int mag = std::abs(delta_percent);
        std::string sign = (delta_percent >= 0) ? "+" : "-";
        run_capture("wpctl set-volume -l 1.0 @DEFAULT_AUDIO_SINK@ " + std::to_string(mag) + "%" + sign);
    });
}

void AudioController::refresh_mute_states(
    std::function<void(bool audio_muted, bool mic_muted)> on_result) {
    post([cb = std::move(on_result)] {
        bool audio = query_wpctl_muted("@DEFAULT_AUDIO_SINK@");
        bool mic = query_wpctl_muted("@DEFAULT_AUDIO_SOURCE@");
        if (cb) cb(audio, mic);
    });
}

}  // namespace grip
