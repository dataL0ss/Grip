#include "platform/win32/win_engine.hpp"

#ifdef _WIN32

#include "common/profile.hpp"
#include "common/remapper.hpp"
#include "common/report_decoder.hpp"
#include "common/rumble_mixer.hpp"
#include "daemon/bragi_client.hpp"
#include "platform/win32/vigem_output.hpp"
#include "platform/win32/wasapi_audio.hpp"
#include "platform/win32/win_hid.hpp"
#include "platform/win32/win_pipe_ipc.hpp"
#include "platform/win32/win_window_watcher.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace grip {
namespace {

using json = nlohmann::json;
using Clock = std::chrono::steady_clock;

constexpr int kDriverEffectId = 1;

constexpr uint64_t kSoftExtrasMask =
    button_bit(Button::P1) | button_bit(Button::P2) | button_bit(Button::P3) | button_bit(Button::P4) |
    button_bit(Button::S1) | button_bit(Button::S2) | button_bit(Button::G1) | button_bit(Button::G2) |
    button_bit(Button::G3) | button_bit(Button::G4) | button_bit(Button::G5) | button_bit(Button::Profile);

bool is_valid_rgb_effect(const std::string& effect) {
    return effect == "theme" || effect == "static" || effect == "breathing" || effect == "rainbow" ||
           effect == "battery";
}

std::string format_hex_color(uint8_t r, uint8_t g, uint8_t b) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", r, g, b);
    return std::string(buf);
}

struct CalibrationSession {
    bool active = false;
    int64_t sum_lx = 0, sum_ly = 0, sum_rx = 0, sum_ry = 0;
    int64_t center_samples = 0;
    int16_t min_lx = 0, max_lx = 0, min_ly = 0, max_ly = 0;
    int16_t min_rx = 0, max_rx = 0, min_ry = 0, max_ry = 0;

    void start() {
        *this = {};
        active = true;
    }

    void observe(const RawControllerState& st) {
        if (!active) return;
        if (center_samples < 40) {
            sum_lx += st.lx;
            sum_ly += st.ly;
            sum_rx += st.rx;
            sum_ry += st.ry;
            ++center_samples;
        }
        min_lx = std::min(min_lx, st.lx);
        max_lx = std::max(max_lx, st.lx);
        min_ly = std::min(min_ly, st.ly);
        max_ly = std::max(max_ly, st.ly);
        min_rx = std::min(min_rx, st.rx);
        max_rx = std::max(max_rx, st.rx);
        min_ry = std::min(min_ry, st.ry);
        max_ry = std::max(max_ry, st.ry);
    }

    StickCalibration finish(const StickCalibration& base) {
        StickCalibration cal = base;
        if (center_samples > 0) {
            cal.lx_center = static_cast<int16_t>(sum_lx / center_samples);
            cal.ly_center = static_cast<int16_t>(sum_ly / center_samples);
            cal.rx_center = static_cast<int16_t>(sum_rx / center_samples);
            cal.ry_center = static_cast<int16_t>(sum_ry / center_samples);
        }
        auto compute_scale = [](int32_t span, float full) -> float {
            if (span < 12000) return 1.0f;
            return std::clamp(full / static_cast<float>(span), 0.85f, 1.35f);
        };
        cal.lx_scale_neg = compute_scale(static_cast<int32_t>(cal.lx_center) - min_lx, 32768.0f);
        cal.lx_scale_pos = compute_scale(max_lx - static_cast<int32_t>(cal.lx_center), 32767.0f);
        cal.ly_scale_neg = compute_scale(static_cast<int32_t>(cal.ly_center) - min_ly, 32768.0f);
        cal.ly_scale_pos = compute_scale(max_ly - static_cast<int32_t>(cal.ly_center), 32767.0f);
        cal.rx_scale_neg = compute_scale(static_cast<int32_t>(cal.rx_center) - min_rx, 32768.0f);
        cal.rx_scale_pos = compute_scale(max_rx - static_cast<int32_t>(cal.rx_center), 32767.0f);
        cal.ry_scale_neg = compute_scale(static_cast<int32_t>(cal.ry_center) - min_ry, 32768.0f);
        cal.ry_scale_pos = compute_scale(max_ry - static_cast<int32_t>(cal.ry_center), 32767.0f);
        active = false;
        return cal;
    }
};

std::array<uint8_t, 3> hsv_to_rgb(float h, float s, float v) {
    float c = v * s;
    float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
    float m = v - c;
    float r = 0, g = 0, b = 0;
    if (h < 60) {
        r = c;
        g = x;
    } else if (h < 120) {
        r = x;
        g = c;
    } else if (h < 180) {
        g = c;
        b = x;
    } else if (h < 240) {
        g = x;
        b = c;
    } else if (h < 300) {
        r = x;
        b = c;
    } else {
        r = c;
        b = x;
    }
    return {
        static_cast<uint8_t>(std::clamp<int>(static_cast<int>((r + m) * 255.0f), 0, 255)),
        static_cast<uint8_t>(std::clamp<int>(static_cast<int>((g + m) * 255.0f), 0, 255)),
        static_cast<uint8_t>(std::clamp<int>(static_cast<int>((b + m) * 255.0f), 0, 255)),
    };
}

}  // namespace

struct WinEngine::Impl {
    Impl(std::filesystem::path config_dir, bool no_hardware)
        : config_dir_(std::move(config_dir)),
          profiles_dir_(config_dir_ / "profiles"),
          config_path_(config_dir_ / "config.json"),
          no_hardware_(no_hardware),
          pipe_([this](const std::string& line) { return handle_rpc(line); }) {}

    ~Impl() { stop(); }

    std::filesystem::path config_dir_;
    std::filesystem::path profiles_dir_;
    std::filesystem::path config_path_;
    bool no_hardware_ = false;

    std::mutex state_mu_;
    GlobalConfig global_cfg_;
    std::vector<Profile> profiles_;
    Profile active_profile_ = make_default_profile();
    bool manual_profile_override_ = false;
    DeviceTelemetry telemetry_;
    bool vigem_ready_ = false;
    bool hidhide_active_ = false;

    std::mutex handler_mu_;
    std::function<void(std::string)> status_handler_;
    std::function<void(std::string)> frame_handler_;

    std::mutex task_mu_;
    std::queue<std::function<void()>> tasks_;
    HANDLE wake_ = nullptr;
    std::atomic<bool> stop_{false};
    std::atomic<bool> hotplug_pending_{false};
    std::thread thread_;
    bool started_ = false;

    std::atomic<bool> live_telemetry_{false};
    std::atomic<bool> calibrating_{false};

    WinHidDevice gamepad_;
    WinHidDevice consumer_;
    WinControllerPaths current_{};
    BragiClient bragi_;
    VigemXboxPad vpad_;
    WinVirtualKeyboard vkbd_;
    HardwareDecopier decopier_;
    RemapEngine remapper_;
    RumbleMixer rumble_mixer_;
    WasapiAudio audio_;
    std::unique_ptr<WinHotplug> hotplug_;
    std::unique_ptr<WinWindowWatcher> watcher_;
    WinPipeServer pipe_;

    bool software_mode_ = false;
    bool passthrough_mode_ = false;
    uint64_t soft_extra_buttons_ = 0;
    RawControllerState last_raw_state_{};
    std::string last_theme_accent_;

    std::mutex rumble_mu_;
    uint8_t driver_heavy_ = 0;
    uint8_t driver_light_ = 0;
    uint8_t last_rumble_heavy_ = 0;
    uint8_t last_rumble_light_ = 0;
    Clock::time_point last_rumble_sent_{};
    uint8_t test_rumble_heavy_ = 0;
    uint8_t test_rumble_light_ = 0;
    Clock::time_point test_rumble_until_{};

    Clock::time_point next_live_emit_{};
    Clock::time_point poll_window_start_ = Clock::now();
    int poll_count_ = 0;
    int current_poll_hz_ = 0;
    CalibrationSession cal_session_{};

    void post_task(std::function<void()> fn) {
        {
            std::lock_guard<std::mutex> lock(task_mu_);
            tasks_.push(std::move(fn));
        }
        if (wake_) SetEvent(wake_);
    }

    void drain_tasks() {
        std::queue<std::function<void()>> local;
        {
            std::lock_guard<std::mutex> lock(task_mu_);
            std::swap(local, tasks_);
        }
        while (!local.empty()) {
            local.front()();
            local.pop();
        }
    }

    void start() {
        if (started_) return;
        stop_.store(false);
        global_cfg_ = load_global_config(config_path_);
        profiles_ = load_all_profiles(profiles_dir_);
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            select_profile_locked(global_cfg_.default_profile, false);
            if (!no_hardware_) vigem_ready_ = vigem_bus_present();
        }
        remapper_.set_calibration(global_cfg_.calibration);
        wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!no_hardware_) {
            audio_.start();
            hotplug_ = std::make_unique<WinHotplug>([this] {
                hotplug_pending_.store(true);
                if (wake_) SetEvent(wake_);
            });
            watcher_ = std::make_unique<WinWindowWatcher>([this](std::string exe, std::string title) {
                post_task([this, exe = std::move(exe), title = std::move(title)] {
                    on_active_window(exe, title);
                });
            });
        }
        pipe_.start();
        thread_ = std::thread([this] { run(); });
        started_ = true;
        std::cout << "[grip] engine ready"
                  << (vigem_ready_ ? " (ViGEmBus present)" : " (ViGEmBus not found)") << "\n"
                  << std::flush;
    }

    void stop() {
        stop_.store(true);
        if (wake_) SetEvent(wake_);
        if (thread_.joinable()) thread_.join();
        watcher_.reset();
        hotplug_.reset();
        audio_.stop();
        pipe_.stop();
        if (gamepad_.is_open() || bragi_.is_open() || vpad_.is_ready()) disconnect_controller();
        if (wake_) {
            CloseHandle(wake_);
            wake_ = nullptr;
        }
        started_ = false;
    }

    void run() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        if (!no_hardware_ && !passthrough_mode_) rescan_hardware();

        auto next_keepalive = Clock::now() + std::chrono::seconds(15);
        auto next_battery = Clock::now() + std::chrono::seconds(30);
        auto next_theme_check = Clock::now() + std::chrono::seconds(5);
        auto next_rgb_tick = Clock::now() + std::chrono::milliseconds(70);
        auto next_rescan = Clock::now() + std::chrono::seconds(2);

        while (!stop_.load()) {
            drain_tasks();
            if (bragi_.is_open() && bragi_.has_queued_events()) process_queued_bragi_events(Clock::now());
            if (hotplug_pending_.exchange(false)) rescan_hardware();

            const bool connected = gamepad_.is_open();
            if (connected) {
                if (!read_gamepad_reports(Clock::now())) continue;
                auto now = Clock::now();
                auto out = remapper_.tick_macros(now);
                vpad_.emit_state(out.gamepad);
                vkbd_.set_held_keys(out.held_keys);
                update_rumble_output(now);
                poll_consumer();
                if (bragi_.is_open()) bragi_.poll_async_events();
                if (bragi_.has_queued_events()) process_queued_bragi_events(now);

                if (now >= next_keepalive) {
                    if (bragi_.is_open() && software_mode_) {
                        if (!bragi_.send_keepalive()) {
                            auto mode = bragi_.read_mode();
                            if (!mode || *mode != 0x02) {
                                if (bragi_.set_software_mode()) {
                                    apply_rgb_to_hardware();
                                } else {
                                    software_mode_ = false;
                                    soft_extra_buttons_ = 0;
                                    decopier_.reset();
                                    {
                                        std::lock_guard<std::mutex> lock(state_mu_);
                                        telemetry_.software_mode = false;
                                    }
                                    broadcast_state();
                                }
                            }
                        }
                    }
                    next_keepalive = now + std::chrono::seconds(15);
                }
                if (now >= next_battery) {
                    poll_battery();
                    next_battery = now + std::chrono::seconds(30);
                }
                if (now >= next_theme_check) {
                    maybe_sync_theme_rgb();
                    next_theme_check = now + std::chrono::seconds(5);
                }
                if (now >= next_rgb_tick) {
                    tick_rgb_effect(now);
                    next_rgb_tick = now + std::chrono::milliseconds(70);
                }
            } else {
                if (wake_) WaitForSingleObject(wake_, 200);
                else Sleep(200);
                if (stop_.load()) break;
                auto now = Clock::now();
                if (!no_hardware_ && !passthrough_mode_ && now >= next_rescan) {
                    rescan_hardware();
                    next_rescan = now + std::chrono::seconds(2);
                }
            }
        }
        disconnect_controller();
    }

    std::string build_status_json() {
        std::lock_guard<std::mutex> lock(state_mu_);
        json j = {
            {"connected", telemetry_.connected},
            {"transport", std::string(transport_name(telemetry_.transport))},
            {"battery_percent", telemetry_.battery_percent},
            {"charge_state", std::string(charge_state_name(telemetry_.charge_state))},
            {"controller_firmware", telemetry_.controller_firmware},
            {"dongle_firmware", telemetry_.dongle_firmware},
            {"active_profile", telemetry_.active_profile},
            {"eco_mode", telemetry_.eco_mode},
            {"sleep_minutes", telemetry_.sleep_minutes},
            {"rgb_color", telemetry_.rgb_color},
            {"rgb_brightness", telemetry_.rgb_brightness},
            {"rgb_follow_theme", telemetry_.rgb_follow_theme},
            {"rgb_effect", telemetry_.rgb_effect},
            {"rgb_speed", telemetry_.rgb_speed},
            {"mic_muted", telemetry_.mic_muted},
            {"audio_muted", telemetry_.audio_muted},
            {"sidetone_level", telemetry_.sidetone_level},
            {"software_mode", telemetry_.software_mode},
            {"passthrough_mode", telemetry_.passthrough_mode},
            {"auto_switch", global_cfg_.auto_switch_profiles},
            {"calibrating", calibrating_.load()},
            {"live_telemetry", live_telemetry_.load()},
            {"vigem_ready", vigem_ready_},
            {"hidhide_active", hidhide_active_},
        };
        return j.dump();
    }

    void broadcast_state() {
        const std::string status = build_status_json();
        std::function<void(std::string)> handler;
        {
            std::lock_guard<std::mutex> lock(handler_mu_);
            handler = status_handler_;
        }
        if (handler) handler(status);
        pipe_.publish(json{{"event", "StateChanged"}, {"data", status}}.dump());
    }

    void broadcast_frame(const std::string& frame) {
        std::function<void(std::string)> handler;
        {
            std::lock_guard<std::mutex> lock(handler_mu_);
            handler = frame_handler_;
        }
        if (handler) handler(frame);
        pipe_.publish(json{{"event", "LiveInputFrame"}, {"data", frame}}.dump());
    }

    std::string handle_rpc(const std::string& line) {
        try {
            auto req = json::parse(line);
            json id = req.contains("id") ? req["id"] : json();
            const std::string method = req.value("method", "");
            json params = req.value("params", json::object());
            if (!params.is_object()) params = json::object();
            json result;
            bool ok = false;

            if (method == "GetStatusJson") {
                result = build_status_json();
                ok = true;
            } else if (method == "ListProfiles") {
                result = json::array();
                for (const auto& name : list_profiles()) result.push_back(name);
                ok = true;
            } else if (method == "GetProfileJson") {
                result = profile_json(params.value("name", ""));
                ok = true;
            } else if (method == "SetActiveProfile") {
                ok = set_active_profile(params.value("name", ""));
                result = ok;
            } else if (method == "SaveProfileJson") {
                ok = save_profile_json(params.value("json", ""));
                result = ok;
            } else if (method == "DeleteProfile") {
                ok = delete_profile(params.value("name", ""));
                result = ok;
            } else if (method == "SetRgb") {
                ok = set_rgb(params.value("hex", ""), params.value("brightness", 80), params.value("follow", false));
                result = ok;
            } else if (method == "SetRgbEffect") {
                ok = set_rgb_effect(params.value("effect", ""), params.value("hex", ""),
                                    params.value("brightness", 80), params.value("speed", 5));
                result = ok;
            } else if (method == "SetEcoMode") {
                ok = set_eco(params.value("enabled", false));
                result = ok;
            } else if (method == "SetSleepMinutes") {
                ok = set_sleep(params.value("minutes", 0));
                result = ok;
            } else if (method == "SetSidetone") {
                ok = set_sidetone(params.value("level", 0));
                result = ok;
            } else if (method == "TestRumble") {
                ok = test_rumble(params.value("heavy", 0), params.value("light", 0),
                                 params.value("duration_ms", 350));
                result = ok;
            } else if (method == "ToggleMicMute") {
                ok = toggle_mic();
                result = ok;
            } else if (method == "ToggleAudioMute") {
                ok = toggle_audio();
                result = ok;
            } else if (method == "SetLiveTelemetry") {
                ok = set_live(params.value("enabled", false));
                result = ok;
            } else if (method == "StartCalibration") {
                ok = start_cal();
                result = ok;
            } else if (method == "FinishCalibration") {
                ok = finish_cal();
                result = ok;
            } else if (method == "ResetCalibration") {
                ok = reset_cal();
                result = ok;
            } else if (method == "GetCalibrationJson") {
                result = calibration_json();
                ok = true;
            } else if (method == "SaveCalibrationJson") {
                ok = save_calibration_json(params.value("json", ""));
                result = ok;
            } else if (method == "SetAutoSwitch") {
                ok = set_auto_switch(params.value("enabled", false));
                result = ok;
            } else if (method == "SetPassthroughMode") {
                ok = set_passthrough(params.value("enabled", false));
                result = ok;
            }

            json resp = {{"id", id}, {"ok", ok}};
            if (ok) resp["result"] = result;
            else resp["error"] = "failed";
            return resp.dump();
        } catch (...) {
            return "{\"id\":null,\"ok\":false,\"error\":\"bad request\"}";
        }
    }

    void sync_telemetry_from_profile_locked() {
        telemetry_.active_profile = active_profile_.name;
        telemetry_.eco_mode = active_profile_.eco_mode;
        telemetry_.sleep_minutes = active_profile_.sleep_minutes;
        telemetry_.rgb_color = active_profile_.rgb_color;
        telemetry_.rgb_brightness = active_profile_.rgb_brightness;
        telemetry_.rgb_follow_theme = active_profile_.rgb_follow_theme;
        telemetry_.rgb_effect = active_profile_.rgb_effect;
        telemetry_.rgb_speed = active_profile_.rgb_speed;
        telemetry_.sidetone_level = active_profile_.sidetone_level;
    }

    void persist_active_profile_locked() {
        for (auto& profile : profiles_) {
            if (profile.name == active_profile_.name) {
                profile = active_profile_;
                break;
            }
        }
        save_profile_file(active_profile_, profiles_dir_);
    }

    bool select_profile_locked(const std::string& name, bool manual) {
        for (const auto& profile : profiles_) {
            if (profile.name == name) {
                active_profile_ = profile;
                manual_profile_override_ = manual;
                sync_telemetry_from_profile_locked();
                return true;
            }
        }
        if (!profiles_.empty() && active_profile_.name.empty()) {
            active_profile_ = profiles_.front();
            sync_telemetry_from_profile_locked();
            return true;
        }
        return false;
    }

    std::vector<std::string> list_profiles() {
        std::lock_guard<std::mutex> lock(state_mu_);
        std::vector<std::string> names;
        for (const auto& profile : profiles_) names.push_back(profile.name);
        return names;
    }

    std::string profile_json(const std::string& name) {
        std::lock_guard<std::mutex> lock(state_mu_);
        for (const auto& profile : profiles_) {
            if (profile.name == name) return profile_to_json(profile);
        }
        return profile_to_json(active_profile_);
    }

    bool set_active_profile(const std::string& name) {
        bool found = false;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            found = select_profile_locked(name, true);
        }
        if (found) {
            post_task([this] {
                apply_active_profile_to_hardware();
                broadcast_state();
            });
        }
        return found;
    }

    bool save_profile_json(const std::string& text) {
        auto parsed = profile_from_json(text);
        if (!parsed) return false;
        if (!save_profile_file(*parsed, profiles_dir_)) return false;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            bool replaced = false;
            for (auto& profile : profiles_) {
                if (profile.name == parsed->name) {
                    profile = *parsed;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) profiles_.push_back(*parsed);
            if (active_profile_.name == parsed->name) {
                active_profile_ = *parsed;
                sync_telemetry_from_profile_locked();
            }
        }
        post_task([this] {
            apply_active_profile_to_hardware();
            broadcast_state();
        });
        return true;
    }

    bool delete_profile(const std::string& name) {
        if (name == "Default") return false;
        if (!delete_profile_file(name, profiles_dir_)) return false;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            profiles_.erase(std::remove_if(profiles_.begin(), profiles_.end(),
                                           [&](const Profile& profile) { return profile.name == name; }),
                            profiles_.end());
            if (active_profile_.name == name) select_profile_locked("Default", false);
        }
        post_task([this] {
            apply_active_profile_to_hardware();
            broadcast_state();
        });
        return true;
    }

    bool set_rgb(const std::string& hex, int brightness, bool follow_theme) {
        uint8_t r = 0, g = 0, b = 0;
        const bool hex_ok = parse_hex_color(hex, r, g, b);
        if (!hex_ok && !follow_theme) return false;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            if (hex_ok) active_profile_.rgb_color = format_hex_color(r, g, b);
            active_profile_.rgb_brightness = std::clamp(brightness, 0, 100);
            active_profile_.rgb_follow_theme = follow_theme;
            if (follow_theme) active_profile_.rgb_effect = "theme";
            else if (active_profile_.rgb_effect == "theme") active_profile_.rgb_effect = "static";
            persist_active_profile_locked();
            sync_telemetry_from_profile_locked();
        }
        post_task([this] {
            apply_rgb_to_hardware();
            broadcast_state();
        });
        return true;
    }

    bool set_rgb_effect(const std::string& effect, const std::string& hex, int brightness, int speed) {
        if (!is_valid_rgb_effect(effect)) return false;
        uint8_t r = 0, g = 0, b = 0;
        const bool hex_ok = parse_hex_color(hex, r, g, b);
        if ((effect == "static" || effect == "breathing") && !hex_ok) return false;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            active_profile_.rgb_effect = effect;
            if (hex_ok) active_profile_.rgb_color = format_hex_color(r, g, b);
            active_profile_.rgb_brightness = std::clamp(brightness, 0, 100);
            active_profile_.rgb_speed = std::clamp(speed, 1, 10);
            active_profile_.rgb_follow_theme = (effect == "theme");
            persist_active_profile_locked();
            sync_telemetry_from_profile_locked();
        }
        post_task([this] {
            apply_rgb_to_hardware();
            broadcast_state();
        });
        return true;
    }

    bool set_eco(bool enabled) {
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            active_profile_.eco_mode = enabled;
            persist_active_profile_locked();
            sync_telemetry_from_profile_locked();
        }
        post_task([this, enabled] {
            if (bragi_.is_open()) bragi_.set_eco_mode(enabled, software_mode_);
            broadcast_state();
        });
        return true;
    }

    bool set_sleep(int minutes) {
        const int clamped = std::clamp(minutes, 0, 120);
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            active_profile_.sleep_minutes = clamped;
            persist_active_profile_locked();
            sync_telemetry_from_profile_locked();
        }
        post_task([this, clamped] {
            if (bragi_.is_open()) bragi_.set_sleep_minutes(clamped, software_mode_);
            broadcast_state();
        });
        return true;
    }

    bool set_sidetone(int level) {
        const int clamped = std::clamp(level, 0, 13);
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            active_profile_.sidetone_level = clamped;
            persist_active_profile_locked();
            sync_telemetry_from_profile_locked();
        }
        audio_.set_sidetone(clamped);
        post_task([this] { broadcast_state(); });
        return true;
    }

    bool test_rumble(int heavy, int light, int duration_ms) {
        const int h = std::clamp(heavy, 0, 255);
        const int l = std::clamp(light, 0, 255);
        const int d = std::clamp(duration_ms, 50, 3000);
        post_task([this, h, l, d] {
            test_rumble_heavy_ = static_cast<uint8_t>(h);
            test_rumble_light_ = static_cast<uint8_t>(l);
            test_rumble_until_ = Clock::now() + std::chrono::milliseconds(d);
        });
        return true;
    }

    bool toggle_mic() {
        audio_.toggle_mic_mute([this](bool muted) {
            post_task([this, muted] {
                {
                    std::lock_guard<std::mutex> lock(state_mu_);
                    telemetry_.mic_muted = muted;
                }
                broadcast_state();
            });
        });
        return true;
    }

    bool toggle_audio() {
        audio_.toggle_audio_mute([this](bool muted) {
            post_task([this, muted] {
                {
                    std::lock_guard<std::mutex> lock(state_mu_);
                    telemetry_.audio_muted = muted;
                }
                broadcast_state();
            });
        });
        return true;
    }

    bool set_live(bool enabled) {
        live_telemetry_.store(enabled);
        return true;
    }

    bool start_cal() {
        calibrating_.store(true);
        post_task([this] {
            cal_session_.start();
            calibrating_.store(true);
            broadcast_state();
        });
        return true;
    }

    bool finish_cal() {
        if (!calibrating_.load()) return false;
        post_task([this] {
            if (!cal_session_.active || cal_session_.center_samples == 0) {
                cal_session_.active = false;
                calibrating_.store(false);
                broadcast_state();
                return;
            }
            StickCalibration base{};
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                base = global_cfg_.calibration;
            }
            auto cal = cal_session_.finish(base);
            calibrating_.store(false);
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                global_cfg_.calibration = cal;
                save_global_config(global_cfg_, config_path_);
            }
            remapper_.set_calibration(cal);
            broadcast_state();
        });
        return true;
    }

    bool reset_cal() {
        post_task([this] {
            cal_session_.active = false;
            calibrating_.store(false);
            StickCalibration neutral{};
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                global_cfg_.calibration = neutral;
                save_global_config(global_cfg_, config_path_);
            }
            remapper_.set_calibration(neutral);
            broadcast_state();
        });
        return true;
    }

    std::string calibration_json() {
        std::lock_guard<std::mutex> lock(state_mu_);
        const auto& c = global_cfg_.calibration;
        json j = {
            {"lx_center", c.lx_center}, {"ly_center", c.ly_center},
            {"rx_center", c.rx_center}, {"ry_center", c.ry_center},
            {"lx_scale_neg", c.lx_scale_neg}, {"lx_scale_pos", c.lx_scale_pos},
            {"ly_scale_neg", c.ly_scale_neg}, {"ly_scale_pos", c.ly_scale_pos},
            {"rx_scale_neg", c.rx_scale_neg}, {"rx_scale_pos", c.rx_scale_pos},
            {"ry_scale_neg", c.ry_scale_neg}, {"ry_scale_pos", c.ry_scale_pos},
            {"lt_min", c.lt_min}, {"lt_max", c.lt_max},
            {"rt_min", c.rt_min}, {"rt_max", c.rt_max},
        };
        return j.dump();
    }

    bool save_calibration_json(const std::string& text) {
        try {
            auto j = json::parse(text);
            if (!j.is_object()) return false;
            StickCalibration c{};
            c.lx_center = j.value("lx_center", int16_t{0});
            c.ly_center = j.value("ly_center", int16_t{0});
            c.rx_center = j.value("rx_center", int16_t{0});
            c.ry_center = j.value("ry_center", int16_t{0});
            c.lx_scale_neg = std::clamp(j.value("lx_scale_neg", 1.0f), 0.75f, 1.45f);
            c.lx_scale_pos = std::clamp(j.value("lx_scale_pos", 1.0f), 0.75f, 1.45f);
            c.ly_scale_neg = std::clamp(j.value("ly_scale_neg", 1.0f), 0.75f, 1.45f);
            c.ly_scale_pos = std::clamp(j.value("ly_scale_pos", 1.0f), 0.75f, 1.45f);
            c.rx_scale_neg = std::clamp(j.value("rx_scale_neg", 1.0f), 0.75f, 1.45f);
            c.rx_scale_pos = std::clamp(j.value("rx_scale_pos", 1.0f), 0.75f, 1.45f);
            c.ry_scale_neg = std::clamp(j.value("ry_scale_neg", 1.0f), 0.75f, 1.45f);
            c.ry_scale_pos = std::clamp(j.value("ry_scale_pos", 1.0f), 0.75f, 1.45f);
            c.lt_min = std::clamp<uint16_t>(j.value("lt_min", uint16_t{0}), 0, 500);
            c.lt_max = std::clamp<uint16_t>(j.value("lt_max", uint16_t{1023}), 200, 1023);
            c.rt_min = std::clamp<uint16_t>(j.value("rt_min", uint16_t{0}), 0, 500);
            c.rt_max = std::clamp<uint16_t>(j.value("rt_max", uint16_t{1023}), 200, 1023);
            post_task([this, c] {
                {
                    std::lock_guard<std::mutex> lock(state_mu_);
                    global_cfg_.calibration = c;
                    save_global_config(global_cfg_, config_path_);
                }
                remapper_.set_calibration(c);
                broadcast_state();
            });
            return true;
        } catch (...) {
            return false;
        }
    }

    bool set_auto_switch(bool enabled) {
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            global_cfg_.auto_switch_profiles = enabled;
            save_global_config(global_cfg_, config_path_);
        }
        post_task([this] { broadcast_state(); });
        return true;
    }

    bool set_passthrough(bool enabled) {
        post_task([this, enabled] {
            passthrough_mode_ = enabled;
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                telemetry_.passthrough_mode = enabled;
            }
            if (enabled) {
                disconnect_controller();
                broadcast_state();
            } else {
                broadcast_state();
                if (!no_hardware_) rescan_hardware();
            }
        });
        return true;
    }

    void cycle_profile() {
        std::string next_name;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            if (profiles_.size() <= 1) return;
            size_t idx = 0;
            for (size_t i = 0; i < profiles_.size(); ++i) {
                if (profiles_[i].name == active_profile_.name) {
                    idx = (i + 1) % profiles_.size();
                    break;
                }
            }
            next_name = profiles_[idx].name;
            select_profile_locked(next_name, true);
        }
        std::cout << "[grip] switched profile -> " << next_name << "\n" << std::flush;
        apply_active_profile_to_hardware();
        broadcast_state();
    }

    void on_active_window(const std::string& exe, const std::string& title) {
        std::string matched;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            if (!global_cfg_.auto_switch_profiles) return;
            for (const auto& profile : profiles_) {
                for (const auto& cls : profile.match_classes) {
                    if (!cls.empty() && exe.find(cls) != std::string::npos) {
                        matched = profile.name;
                        break;
                    }
                }
                if (!matched.empty()) break;
                for (const auto& needle : profile.match_titles) {
                    if (!needle.empty() && title.find(needle) != std::string::npos) {
                        matched = profile.name;
                        break;
                    }
                }
                if (!matched.empty()) break;
            }
            if (matched.empty()) {
                if (manual_profile_override_) return;
                matched = global_cfg_.default_profile;
            }
            if (matched == active_profile_.name) return;
            select_profile_locked(matched, false);
        }
        std::cout << "[grip] auto-switched profile -> " << matched << " (" << exe << ")\n" << std::flush;
        apply_active_profile_to_hardware();
        broadcast_state();
    }

    void rescan_hardware() {
        if (passthrough_mode_ || no_hardware_) return;
        auto snap = discover_win_controllers();
        if (!snap.active) {
            const bool disconnected_now = gamepad_.is_open() || bragi_.is_open();
            if (disconnected_now) disconnect_controller();
            const TransportKind transport =
                snap.dongle_idle_present ? TransportKind::DongleIdle : TransportKind::None;
            bool changed = disconnected_now;
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                if (telemetry_.transport != transport || telemetry_.connected) {
                    telemetry_.connected = false;
                    telemetry_.transport = transport;
                    telemetry_.software_mode = false;
                    changed = true;
                }
            }
            if (changed) broadcast_state();
            return;
        }

        const auto& dev = *snap.active;
        if (gamepad_.is_open() && current_.gamepad_path == dev.gamepad_path && current_.pid == dev.pid) {
            if (!dev.bragi_path.empty() && (!bragi_.is_open() || current_.bragi_path != dev.bragi_path)) {
                current_.bragi_path = dev.bragi_path;
                attach_bragi(dev);
            }
            return;
        }

        const bool had_prev = gamepad_.is_open() || bragi_.is_open();
        disconnect_controller();
        if (!connect_controller(dev) && had_prev) broadcast_state();
    }

    void attach_bragi(const WinControllerPaths& dev) {
        std::string ctrl_fw, dongle_fw;
        int batt_pct = -1;
        ChargeState charge = ChargeState::Unknown;
        if (!dev.bragi_path.empty() && bragi_.open(dev.bragi_path, dev.transport)) {
            if (auto fw = bragi_.read_controller_firmware()) ctrl_fw = *fw;
            if (auto dfw = bragi_.read_dongle_firmware()) dongle_fw = *dfw;
            if (auto battery = bragi_.read_battery()) {
                batt_pct = battery->first;
                charge = battery->second;
            }
            software_mode_ = bragi_.set_software_mode();
        } else {
            software_mode_ = false;
        }
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            telemetry_.controller_firmware = ctrl_fw;
            telemetry_.dongle_firmware = dongle_fw;
            telemetry_.battery_percent = batt_pct;
            telemetry_.charge_state = charge;
            telemetry_.software_mode = software_mode_;
        }
        apply_active_profile_to_hardware();
        broadcast_state();
    }

    bool connect_controller(const WinControllerPaths& dev) {
        if (!gamepad_.open(dev.gamepad_path)) {
            std::cerr << "[grip] failed to open gamepad\n";
            return false;
        }
        current_ = dev;
        decopier_.reset();
        remapper_.reset();
        rumble_mixer_.stop_all();
        soft_extra_buttons_ = 0;
        if (!dev.consumer_path.empty()) consumer_.open(dev.consumer_path);

        if (!vpad_.is_ready()) {
            vpad_.create([this](uint8_t heavy, uint8_t light) {
                {
                    std::lock_guard<std::mutex> lock(rumble_mu_);
                    driver_heavy_ = heavy;
                    driver_light_ = light;
                }
                if (wake_) SetEvent(wake_);
            });
        }

        std::string ctrl_fw, dongle_fw;
        int batt_pct = -1;
        ChargeState charge = ChargeState::Unknown;
        if (!dev.bragi_path.empty() && bragi_.open(dev.bragi_path, dev.transport)) {
            if (auto fw = bragi_.read_controller_firmware()) ctrl_fw = *fw;
            if (auto dfw = bragi_.read_dongle_firmware()) dongle_fw = *dfw;
            if (auto battery = bragi_.read_battery()) {
                batt_pct = battery->first;
                charge = battery->second;
            }
            software_mode_ = bragi_.set_software_mode();
        } else {
            software_mode_ = false;
        }

        bool cloaked = false;
        if (vpad_.is_ready()) cloaked = hidhide_cloak_gamepad(dev.gamepad_instance_id);

        {
            std::lock_guard<std::mutex> lock(state_mu_);
            telemetry_.connected = true;
            telemetry_.transport = dev.transport;
            telemetry_.controller_firmware = ctrl_fw;
            telemetry_.dongle_firmware = dongle_fw;
            telemetry_.battery_percent = batt_pct;
            telemetry_.charge_state = charge;
            telemetry_.software_mode = software_mode_;
            hidhide_active_ = cloaked;
        }

        std::cout << "[grip] connected (" << transport_name(dev.transport) << ") fw=" << ctrl_fw
                  << " batt=" << batt_pct << "% sw=" << (software_mode_ ? "on" : "off")
                  << " vigem=" << (vpad_.is_ready() ? "on" : "off")
                  << " hidhide=" << (cloaked ? "on" : "off") << "\n"
                  << std::flush;

        apply_active_profile_to_hardware();
        if (global_cfg_.unlock_alsa_headset) audio_.unlock_scuf_headset();
        audio_.refresh_mute_states([this](bool audio_muted, bool mic_muted) {
            post_task([this, audio_muted, mic_muted] {
                {
                    std::lock_guard<std::mutex> lock(state_mu_);
                    telemetry_.audio_muted = audio_muted;
                    telemetry_.mic_muted = mic_muted;
                }
                broadcast_state();
            });
        });
        broadcast_state();
        return true;
    }

    void disconnect_controller() {
        const bool was_open = gamepad_.is_open() || bragi_.is_open() || vpad_.is_ready();
        if (gamepad_.is_open()) {
            send_rumble_packet(0, 0);
            gamepad_.close();
        }
        consumer_.close();
        if (bragi_.is_open()) {
            if (software_mode_) bragi_.set_hardware_mode();
            bragi_.close();
        }
        software_mode_ = false;
        soft_extra_buttons_ = 0;
        last_raw_state_ = {};
        last_rumble_heavy_ = 0;
        last_rumble_light_ = 0;
        last_rumble_sent_ = {};
        test_rumble_heavy_ = 0;
        test_rumble_light_ = 0;
        test_rumble_until_ = {};
        {
            std::lock_guard<std::mutex> lock(rumble_mu_);
            driver_heavy_ = 0;
            driver_light_ = 0;
        }
        poll_count_ = 0;
        current_poll_hz_ = 0;
        poll_window_start_ = Clock::now();
        rumble_mixer_.stop_all();
        remapper_.reset();
        decopier_.reset();
        vpad_.destroy();
        vkbd_.release_all();
        hidhide_clear_session();
        current_ = {};
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            telemetry_.connected = false;
            telemetry_.transport = TransportKind::None;
            telemetry_.software_mode = false;
            telemetry_.battery_percent = -1;
            telemetry_.charge_state = ChargeState::Unknown;
            telemetry_.controller_firmware.clear();
            telemetry_.dongle_firmware.clear();
            hidhide_active_ = false;
        }
        if (was_open) std::cout << "[grip] controller disconnected\n" << std::flush;
    }

    void apply_active_profile_to_hardware() {
        Profile profile;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            profile = active_profile_;
        }
        remapper_.set_profile(profile);
        rumble_mixer_.set_gains(profile.rumble_master, profile.rumble_heavy, profile.rumble_light,
                                profile.rumble_min_ms);
        if (bragi_.is_open()) {
            bragi_.set_eco_mode(profile.eco_mode, software_mode_);
            bragi_.set_sleep_minutes(profile.sleep_minutes, software_mode_);
            apply_rgb_to_hardware();
        }
        audio_.set_sidetone(profile.sidetone_level);
    }

    void apply_rgb_to_hardware() {
        if (!bragi_.is_open() || !software_mode_) return;
        std::string hex, effect;
        int brightness = 80;
        bool follow = true;
        int batt = -1;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            hex = active_profile_.rgb_color;
            effect = active_profile_.rgb_effect;
            brightness = active_profile_.rgb_brightness;
            follow = active_profile_.rgb_follow_theme || (effect == "theme");
            batt = telemetry_.battery_percent;
        }
        if (effect == "battery") {
            std::array<std::array<uint8_t, 3>, 9> leds{};
            const int pct = (batt >= 0) ? batt : 100;
            const int lit = std::clamp(static_cast<int>(std::ceil(pct * 9.0 / 100.0)), 1, 9);
            std::array<uint8_t, 3> col = (pct > 50) ? std::array<uint8_t, 3>{60, 220, 110}
                                       : (pct > 20) ? std::array<uint8_t, 3>{240, 180, 50}
                                                    : std::array<uint8_t, 3>{245, 70, 90};
            for (int i = 0; i < 9; ++i) {
                leds[static_cast<size_t>(i)] = (i < lit) ? col : std::array<uint8_t, 3>{4, 4, 6};
            }
            bragi_.write_rgb_leds(leds, brightness, true);
            return;
        }
        if (effect == "breathing" || effect == "rainbow") {
            tick_rgb_effect(Clock::now(), true);
            return;
        }
        if (follow) {
            if (auto accent = read_omarchy_accent_color()) {
                hex = *accent;
                last_theme_accent_ = hex;
                std::lock_guard<std::mutex> lock(state_mu_);
                telemetry_.rgb_color = hex;
            }
        }
        uint8_t r = 122, g = 162, b = 247;
        parse_hex_color(hex, r, g, b);
        bragi_.write_rgb_solid(r, g, b, brightness);
    }

    void tick_rgb_effect(Clock::time_point now, bool set_hw_brightness = false) {
        if (!bragi_.is_open() || !software_mode_) return;
        std::string effect, hex;
        int brightness = 80;
        int speed = 5;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            effect = active_profile_.rgb_effect;
            hex = active_profile_.rgb_color;
            brightness = active_profile_.rgb_brightness;
            speed = active_profile_.rgb_speed;
        }
        if (effect != "breathing" && effect != "rainbow") return;

        const double sec = std::chrono::duration<double>(now.time_since_epoch()).count();
        const double rate = 0.25 + speed * 0.14;
        std::array<std::array<uint8_t, 3>, 9> leds{};
        if (effect == "rainbow") {
            for (int i = 0; i < 9; ++i) {
                const float hue = static_cast<float>(std::fmod(sec * rate * 90.0 + i * 32.0, 360.0));
                leds[static_cast<size_t>(i)] = hsv_to_rgb(hue, 0.92f, 1.0f);
            }
            bragi_.write_rgb_leds(leds, brightness, set_hw_brightness);
        } else {
            uint8_t r = 122, g = 162, b = 247;
            parse_hex_color(hex, r, g, b);
            const float pulse =
                0.18f + 0.82f * static_cast<float>(0.5 + 0.5 * std::sin(sec * rate * 3.14159));
            std::array<uint8_t, 3> col = {
                static_cast<uint8_t>(std::lround(r * pulse)),
                static_cast<uint8_t>(std::lround(g * pulse)),
                static_cast<uint8_t>(std::lround(b * pulse)),
            };
            for (auto& led : leds) led = col;
            bragi_.write_rgb_leds(leds, brightness, set_hw_brightness);
        }
    }

    void maybe_sync_theme_rgb() {
        bool follow = false;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            follow = active_profile_.rgb_follow_theme;
        }
        if (!follow) return;
        auto accent = read_omarchy_accent_color();
        if (accent && *accent != last_theme_accent_) {
            apply_rgb_to_hardware();
            broadcast_state();
        }
    }

    void poll_battery() {
        if (!bragi_.is_open()) return;
        auto battery = bragi_.read_battery();
        if (!battery) return;
        bool changed = false;
        bool battery_effect = false;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            if (telemetry_.battery_percent != battery->first || telemetry_.charge_state != battery->second) {
                telemetry_.battery_percent = battery->first;
                telemetry_.charge_state = battery->second;
                changed = true;
            }
            battery_effect = (active_profile_.rgb_effect == "battery");
        }
        if (changed) {
            if (battery_effect) apply_rgb_to_hardware();
            broadcast_state();
        }
    }

    bool read_gamepad_reports(Clock::time_point now) {
        std::array<uint8_t, 1024> buf{};
        const int first = gamepad_.read_report(buf.data(), buf.size(), 10);
        if (first < 0) {
            disconnect_controller();
            rescan_hardware();
            return false;
        }
        auto handle = [&](int n) {
            if (n <= 0) return;
            auto decoded = decode_gamepad_report(buf.data(), static_cast<size_t>(n));
            if (!decoded) return;
            ++poll_count_;
            const auto elapsed_ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(now - poll_window_start_).count();
            if (elapsed_ms >= 500) {
                current_poll_hz_ = static_cast<int>(std::lround(poll_count_ * 1000.0 / elapsed_ms));
                poll_count_ = 0;
                poll_window_start_ = now;
            }
            RawControllerState state = *decoded;
            if (software_mode_) state.buttons = (state.buttons & ~kSoftExtrasMask) | soft_extra_buttons_;
            else state = decopier_.apply(state);
            last_raw_state_ = state;
            dispatch_raw_state(state, now);
        };
        handle(first);
        while (gamepad_.is_open()) {
            const int more = gamepad_.read_report(buf.data(), buf.size(), 0);
            if (more < 0) {
                disconnect_controller();
                rescan_hardware();
                return false;
            }
            if (more == 0) break;
            handle(more);
        }
        return true;
    }

    void poll_consumer() {
        if (!consumer_.is_open()) return;
        std::array<uint8_t, 64> buf{};
        const int n = consumer_.read_report(buf.data(), buf.size(), 0);
        if (n < 0) {
            consumer_.close();
            return;
        }
        if (n >= 2 && buf[0] == 0x11) handle_consumer(buf[1]);
    }

    void handle_consumer(uint8_t bits) {
        if (bits & 0x01) audio_.adjust_volume(+5);
        if (bits & 0x02) audio_.adjust_volume(-5);
        if (bits & 0x04) toggle_audio();
    }

    void process_queued_bragi_events(Clock::time_point now) {
        for (const auto& pkt : bragi_.take_key_events()) {
            if (auto mask = decode_bragi_key_event(pkt.data(), pkt.size())) {
                if (*mask != soft_extra_buttons_) {
                    soft_extra_buttons_ = *mask;
                    if (software_mode_) {
                        last_raw_state_.buttons = (last_raw_state_.buttons & ~kSoftExtrasMask) | soft_extra_buttons_;
                        dispatch_raw_state(last_raw_state_, now);
                    }
                }
            }
        }
        for (uint8_t consumer : bragi_.take_consumer_events()) handle_consumer(consumer);
    }

    void dispatch_raw_state(const RawControllerState& state, Clock::time_point now) {
        if (cal_session_.active) cal_session_.observe(state);
        auto out = remapper_.process(state, now);
        vpad_.emit_state(out.gamepad);
        vkbd_.set_held_keys(out.held_keys);
        for (auto action : out.actions) {
            switch (action) {
                case DaemonAction::ProfileCycle: cycle_profile(); break;
                case DaemonAction::AudioMute: toggle_audio(); break;
                case DaemonAction::MicMute: toggle_mic(); break;
                case DaemonAction::VolumeUp: audio_.adjust_volume(+5); break;
                case DaemonAction::VolumeDown: audio_.adjust_volume(-5); break;
            }
        }
        if (live_telemetry_.load() && now >= next_live_emit_) {
            next_live_emit_ = now + std::chrono::milliseconds(16);
            json pressed = json::array();
            for (size_t i = 0; i < kButtonCount; ++i) {
                auto button = static_cast<Button>(i);
                if (state.pressed(button)) pressed.push_back(std::string(button_name(button)));
            }
            json frame = {
                {"raw_lx", state.lx}, {"raw_ly", state.ly}, {"raw_rx", state.rx}, {"raw_ry", state.ry},
                {"raw_lt", state.lt}, {"raw_rt", state.rt},
                {"out_lx", out.gamepad.lx}, {"out_ly", out.gamepad.ly},
                {"out_rx", out.gamepad.rx}, {"out_ry", out.gamepad.ry},
                {"out_lt", out.gamepad.lt}, {"out_rt", out.gamepad.rt},
                {"pressed", pressed}, {"shift", out.shift_active}, {"sniper", out.sniper_active},
                {"poll_hz", current_poll_hz_},
            };
            broadcast_frame(frame.dump());
        }
    }

    void note_driver_rumble() {
        uint8_t heavy = 0;
        uint8_t light = 0;
        {
            std::lock_guard<std::mutex> lock(rumble_mu_);
            heavy = driver_heavy_;
            light = driver_light_;
        }
        RumbleEffect effect;
        effect.strong = static_cast<uint16_t>(heavy) * 257;
        effect.weak = static_cast<uint16_t>(light) * 257;
        effect.length_ms = 0;
        rumble_mixer_.upload(kDriverEffectId, effect);
        rumble_mixer_.play(kDriverEffectId, (heavy == 0 && light == 0) ? 0 : 1);
    }

    void update_rumble_output(Clock::time_point now) {
        note_driver_rumble();
        auto [heavy, light] = rumble_mixer_.sample(now);
        if (now < test_rumble_until_) {
            heavy = std::max(heavy, test_rumble_heavy_);
            light = std::max(light, test_rumble_light_);
        }
        const bool running = (heavy > 0 || light > 0);
        const bool changed = (heavy != last_rumble_heavy_ || light != last_rumble_light_);
        const bool refresh_due = running && (now - last_rumble_sent_ >= std::chrono::milliseconds(100));
        if (changed || refresh_due) {
            if (send_rumble_packet(heavy, light)) {
                last_rumble_heavy_ = heavy;
                last_rumble_light_ = light;
                last_rumble_sent_ = now;
            }
        }
    }

    bool send_rumble_packet(uint8_t heavy, uint8_t light) {
        if (!gamepad_.is_open()) return false;
        auto pkt = build_rumble_packet(heavy, light);
        return gamepad_.write_report(pkt.data(), pkt.size());
    }
};

WinEngine::WinEngine(std::filesystem::path config_dir, bool no_hardware)
    : impl_(new Impl(std::move(config_dir), no_hardware)) {}

WinEngine::~WinEngine() {
    if (!impl_) return;
    impl_->stop();
    delete impl_;
    impl_ = nullptr;
}

void WinEngine::start() { impl_->start(); }
void WinEngine::stop() { impl_->stop(); }

void WinEngine::set_status_handler(std::function<void(std::string)> handler) {
    std::function<void(std::string)> stored;
    {
        std::lock_guard<std::mutex> lock(impl_->handler_mu_);
        impl_->status_handler_ = std::move(handler);
        stored = impl_->status_handler_;
    }
    if (stored) stored(impl_->build_status_json());
}

void WinEngine::set_frame_handler(std::function<void(std::string)> handler) {
    std::lock_guard<std::mutex> lock(impl_->handler_mu_);
    impl_->frame_handler_ = std::move(handler);
}

std::string WinEngine::status_json() { return impl_->build_status_json(); }
std::vector<std::string> WinEngine::list_profiles() { return impl_->list_profiles(); }
std::string WinEngine::profile_json(const std::string& name) { return impl_->profile_json(name); }
bool WinEngine::set_active_profile(const std::string& name) { return impl_->set_active_profile(name); }
bool WinEngine::save_profile_json(const std::string& text) { return impl_->save_profile_json(text); }
bool WinEngine::delete_profile(const std::string& name) { return impl_->delete_profile(name); }
bool WinEngine::set_rgb(const std::string& hex, int brightness, bool follow_theme) {
    return impl_->set_rgb(hex, brightness, follow_theme);
}
bool WinEngine::set_rgb_effect(const std::string& effect, const std::string& hex, int brightness, int speed) {
    return impl_->set_rgb_effect(effect, hex, brightness, speed);
}
bool WinEngine::set_eco(bool enabled) { return impl_->set_eco(enabled); }
bool WinEngine::set_sleep(int minutes) { return impl_->set_sleep(minutes); }
bool WinEngine::set_sidetone(int level) { return impl_->set_sidetone(level); }
bool WinEngine::test_rumble(int heavy, int light, int duration_ms) {
    return impl_->test_rumble(heavy, light, duration_ms);
}
bool WinEngine::toggle_mic() { return impl_->toggle_mic(); }
bool WinEngine::toggle_audio() { return impl_->toggle_audio(); }
bool WinEngine::set_live(bool enabled) { return impl_->set_live(enabled); }
bool WinEngine::start_cal() { return impl_->start_cal(); }
bool WinEngine::finish_cal() { return impl_->finish_cal(); }
bool WinEngine::reset_cal() { return impl_->reset_cal(); }
std::string WinEngine::calibration_json() { return impl_->calibration_json(); }
bool WinEngine::save_calibration_json(const std::string& text) { return impl_->save_calibration_json(text); }
bool WinEngine::set_auto_switch(bool enabled) { return impl_->set_auto_switch(enabled); }
bool WinEngine::set_passthrough(bool enabled) { return impl_->set_passthrough(enabled); }

}  // namespace grip

#endif
