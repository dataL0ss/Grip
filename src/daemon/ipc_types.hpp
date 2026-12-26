#pragma once

#include <functional>
#include <string>
#include <vector>

namespace grip {

struct DaemonCallbacks {
    std::function<std::string()> get_status_json;
    std::function<std::vector<std::string>()> list_profiles;
    std::function<std::string(const std::string&)> get_profile_json;
    std::function<bool(const std::string&)> set_active_profile;
    std::function<bool(const std::string&)> save_profile_json;
    std::function<bool(const std::string&)> delete_profile;
    std::function<bool(const std::string&, int, bool)> set_rgb;
    std::function<bool(const std::string&, const std::string&, int, int)> set_rgb_effect;
    std::function<bool(bool)> set_eco_mode;
    std::function<bool(int)> set_sleep_minutes;
    std::function<bool(int)> set_sidetone;
    std::function<bool(int, int, int)> test_rumble;
    std::function<bool()> toggle_mic_mute;
    std::function<bool()> toggle_audio_mute;
    std::function<bool(bool)> set_live_telemetry;
    std::function<bool()> start_calibration;
    std::function<bool()> finish_calibration;
    std::function<bool()> reset_calibration;
    std::function<std::string()> get_calibration_json;
    std::function<bool(const std::string&)> save_calibration_json;
    std::function<bool(bool)> set_auto_switch;
    std::function<bool(bool)> set_passthrough_mode;
};

}  // namespace grip
