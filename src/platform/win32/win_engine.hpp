#pragma once

#ifdef _WIN32

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace grip {

// In-process controller engine. Mirrors the Linux daemon loop and calls the same
// grip_common / BragiClient code. The GUI calls these methods directly.
// gripctl uses the named pipe, which dispatches onto the same methods.
class WinEngine {
public:
    WinEngine(std::filesystem::path config_dir, bool no_hardware);
    ~WinEngine();

    WinEngine(const WinEngine&) = delete;
    WinEngine& operator=(const WinEngine&) = delete;

    void start();
    void stop();

    void set_status_handler(std::function<void(std::string)> handler);
    void set_frame_handler(std::function<void(std::string)> handler);

    std::string status_json();
    std::vector<std::string> list_profiles();
    std::string profile_json(const std::string& name);
    bool set_active_profile(const std::string& name);
    bool save_profile_json(const std::string& text);
    bool delete_profile(const std::string& name);
    bool set_rgb(const std::string& hex, int brightness, bool follow_theme);
    bool set_rgb_effect(const std::string& effect, const std::string& hex, int brightness, int speed);
    bool set_eco(bool enabled);
    bool set_sleep(int minutes);
    bool set_sidetone(int level);
    bool test_rumble(int heavy, int light, int duration_ms);
    bool toggle_mic();
    bool toggle_audio();
    bool set_live(bool enabled);
    bool start_cal();
    bool finish_cal();
    bool reset_cal();
    std::string calibration_json();
    bool save_calibration_json(const std::string& text);
    bool set_auto_switch(bool enabled);
    bool set_passthrough(bool enabled);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace grip

#endif
