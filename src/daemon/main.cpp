#include "common/analog_math.hpp"
#include "common/profile.hpp"
#include "common/remapper.hpp"
#include "common/report_decoder.hpp"
#include "common/rumble_mixer.hpp"
#include "daemon/audio_controller.hpp"
#include "daemon/bragi_client.hpp"
#include "daemon/dbus_server.hpp"
#include "daemon/device_discovery.hpp"
#include "daemon/hyprland_watcher.hpp"
#include "daemon/uinput_output.hpp"

#include <fcntl.h>
#include <libudev.h>
#include <nlohmann/json.hpp>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <mutex>
#include <queue>
#include <string>
#include <vector>

namespace {

using json = nlohmann::json;
using Clock = std::chrono::steady_clock;

std::atomic<bool> g_stop{false};

void on_signal(int) {
    g_stop.store(true);
}

constexpr uint64_t kSoftExtrasMask =
    grip::button_bit(grip::Button::P1) |
    grip::button_bit(grip::Button::P2) |
    grip::button_bit(grip::Button::P3) |
    grip::button_bit(grip::Button::P4) |
    grip::button_bit(grip::Button::S1) |
    grip::button_bit(grip::Button::S2) |
    grip::button_bit(grip::Button::G1) |
    grip::button_bit(grip::Button::G2) |
    grip::button_bit(grip::Button::G3) |
    grip::button_bit(grip::Button::G4) |
    grip::button_bit(grip::Button::G5) |
    grip::button_bit(grip::Button::Profile);

bool is_valid_rgb_effect(const std::string& effect) {
    return effect == "theme" || effect == "static" || effect == "breathing" ||
           effect == "rainbow" || effect == "battery";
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

    void observe(const grip::RawControllerState& st) {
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

    grip::StickCalibration finish(const grip::StickCalibration& base) {
        grip::StickCalibration cal = base;
        if (center_samples > 0) {
            cal.lx_center = static_cast<int16_t>(sum_lx / center_samples);
            cal.ly_center = static_cast<int16_t>(sum_ly / center_samples);
            cal.rx_center = static_cast<int16_t>(sum_rx / center_samples);
            cal.ry_center = static_cast<int16_t>(sum_ry / center_samples);
        }
        auto compute_scale = [](int32_t span, float full) -> float {
            if (span < 12000) return 1.0f;  // User didn't sweep this axis fully; keep neutral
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

class GripDaemon {
public:
    GripDaemon(std::filesystem::path config_dir, bool no_hardware, std::string bus_addr)
        : config_dir_(std::move(config_dir)),
          profiles_dir_(config_dir_ / "profiles"),
          config_path_(config_dir_ / "config.json"),
          no_hardware_(no_hardware),
          bus_addr_(std::move(bus_addr)) {}

    ~GripDaemon() {
        dbus_.stop();
        audio_.stop();
        shutdown_hardware();
        if (udev_mon_) udev_monitor_unref(udev_mon_);
        if (udev_) udev_unref(udev_);
        if (wake_fd_ >= 0) {
            ::close(wake_fd_);
            wake_fd_ = -1;
        }
    }

    int run() {
        wake_fd_ = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        if (wake_fd_ < 0) return 1;

        global_cfg_ = grip::load_global_config(config_path_);
        profiles_ = grip::load_all_profiles(profiles_dir_);
        select_profile_locked(global_cfg_.default_profile, false);
        remapper_.set_calibration(global_cfg_.calibration);

        if (!no_hardware_) {
            udev_ = udev_new();
            if (udev_) {
                udev_mon_ = udev_monitor_new_from_netlink(udev_, "udev");
                if (udev_mon_) {
                    udev_monitor_filter_add_match_subsystem_devtype(udev_mon_, "hidraw", nullptr);
                    udev_monitor_enable_receiving(udev_mon_);
                }
            }
            hypr_.connect();
        }

        if (!start_dbus()) {
            std::cerr << "[gripd] warning: failed to claim session D-Bus "
                      << grip::kDbusServiceName << "\n";
        } else {
            std::cout << "[gripd] D-Bus ready on " << grip::kDbusServiceName << "\n"
                      << std::flush;
        }

        if (!no_hardware_) {
            rescan_hardware();
        }

        auto next_keepalive = Clock::now() + std::chrono::seconds(15);
        auto next_battery = Clock::now() + std::chrono::seconds(30);
        auto next_theme_check = Clock::now() + std::chrono::seconds(5);
        auto next_rgb_tick = Clock::now() + std::chrono::milliseconds(70);
        auto next_rescan = Clock::now() + std::chrono::seconds(2);
        auto next_hypr_retry = Clock::now() + std::chrono::seconds(5);

        while (!g_stop.load()) {
            drain_tasks();
            if (bragi_.is_open() && bragi_.has_queued_events()) {
                process_queued_bragi_events(Clock::now());
            }

            std::vector<pollfd> pfds;
            pfds.push_back({wake_fd_, POLLIN, 0});

            int udev_fd = udev_mon_ ? udev_monitor_get_fd(udev_mon_) : -1;
            if (udev_fd >= 0) pfds.push_back({udev_fd, POLLIN, 0});
            if (gamepad_fd_ >= 0) pfds.push_back({gamepad_fd_, POLLIN, 0});
            if (bragi_.is_open()) pfds.push_back({bragi_.fd(), POLLIN, 0});
            if (vpad_.is_open()) pfds.push_back({vpad_.fd(), POLLIN, 0});
            if (hypr_.fd() >= 0) pfds.push_back({hypr_.fd(), POLLIN, 0});

            int timeout_ms = (gamepad_fd_ >= 0) ? 10 : 200;
            int rc = ::poll(pfds.data(), pfds.size(), timeout_ms);
            auto now = Clock::now();

            if (rc > 0) {
                for (const auto& pfd : pfds) {
                    if (!(pfd.revents & (POLLIN | POLLHUP | POLLERR))) continue;
                    if (pfd.fd == wake_fd_) {
                        uint64_t val = 0;
                        [[maybe_unused]] ssize_t n = ::read(wake_fd_, &val, sizeof(val));
                    } else if (pfd.fd == udev_fd) {
                        while (udev_device* dev = udev_monitor_receive_device(udev_mon_)) {
                            udev_device_unref(dev);
                        }
                        rescan_hardware();
                        break;
                    } else if (pfd.fd == gamepad_fd_) {
                        if (pfd.revents & (POLLHUP | POLLERR)) {
                            disconnect_controller();
                            rescan_hardware();
                            break;
                        }
                        if (!read_gamepad_reports(now)) break;
                    } else if (bragi_.is_open() && pfd.fd == bragi_.fd()) {
                        if (pfd.revents & (POLLHUP | POLLERR)) {
                            disconnect_controller();
                            rescan_hardware();
                            break;
                        }
                        read_bragi_async(now);
                    } else if (vpad_.is_open() && pfd.fd == vpad_.fd()) {
                        vpad_.handle_ff_events(rumble_mixer_);
                    } else if (hypr_.fd() >= 0 && pfd.fd == hypr_.fd()) {
                        hypr_.handle_readable([this](const std::string& cls, const std::string& title) {
                            on_active_window(cls, title);
                        });
                    }
                }
            }

            if (!no_hardware_ && hypr_.fd() < 0 && now >= next_hypr_retry) {
                hypr_.connect();
                next_hypr_retry = now + std::chrono::seconds(5);
            }

            if (gamepad_fd_ >= 0) {
                auto out = remapper_.tick_macros(now);
                vpad_.emit_state(out.gamepad);
                vkbd_.set_held_keys(out.held_keys);
                update_rumble_output(now);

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
                    maybe_sync_omarchy_theme_rgb();
                    next_theme_check = now + std::chrono::seconds(5);
                }
                if (now >= next_rgb_tick) {
                    tick_rgb_effect(now);
                    next_rgb_tick = now + std::chrono::milliseconds(70);
                }
                if (bragi_.is_open() && bragi_.has_queued_events()) {
                    process_queued_bragi_events(Clock::now());
                }
            } else if (!no_hardware_ && now >= next_rescan) {
                rescan_hardware();
                next_rescan = now + std::chrono::seconds(2);
            }
        }

        std::cout << "[gripd] shutting down cleanly...\n" << std::flush;
        shutdown_hardware();
        return 0;
    }

private:
    void post_task(std::function<void()> fn) {
        {
            std::lock_guard<std::mutex> lock(task_mu_);
            tasks_.push(std::move(fn));
        }
        if (wake_fd_ >= 0) {
            uint64_t one = 1;
            [[maybe_unused]] ssize_t n = ::write(wake_fd_, &one, sizeof(one));
        }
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

    std::string build_status_json() {
        std::lock_guard<std::mutex> lock(state_mu_);
        json j = {
            {"connected", telemetry_.connected},
            {"transport", std::string(grip::transport_name(telemetry_.transport))},
            {"battery_percent", telemetry_.battery_percent},
            {"charge_state", std::string(grip::charge_state_name(telemetry_.charge_state))},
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
        };
        return j.dump();
    }

    void broadcast_state() {
        dbus_.emit_state_changed(build_status_json());
    }

    bool start_dbus() {
        grip::DaemonCallbacks cb;
        cb.get_status_json = [this] { return build_status_json(); };
        cb.list_profiles = [this] {
            std::lock_guard<std::mutex> lock(state_mu_);
            std::vector<std::string> names;
            for (const auto& p : profiles_) names.push_back(p.name);
            return names;
        };
        cb.get_profile_json = [this](const std::string& name) {
            std::lock_guard<std::mutex> lock(state_mu_);
            for (const auto& p : profiles_) {
                if (p.name == name) return grip::profile_to_json(p);
            }
            return grip::profile_to_json(active_profile_);
        };
        cb.set_active_profile = [this](const std::string& name) {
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
        };
        cb.save_profile_json = [this](const std::string& text) {
            auto parsed = grip::profile_from_json(text);
            if (!parsed) return false;
            if (!grip::save_profile_file(*parsed, profiles_dir_)) return false;
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                bool replaced = false;
                for (auto& p : profiles_) {
                    if (p.name == parsed->name) {
                        p = *parsed;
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
        };
        cb.delete_profile = [this](const std::string& name) {
            if (name == "Default") return false;
            bool ok = grip::delete_profile_file(name, profiles_dir_);
            if (!ok) return false;
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                profiles_.erase(
                    std::remove_if(profiles_.begin(), profiles_.end(),
                                   [&](const grip::Profile& p) { return p.name == name; }),
                    profiles_.end());
                if (active_profile_.name == name) {
                    select_profile_locked("Default", false);
                }
            }
            post_task([this] {
                apply_active_profile_to_hardware();
                broadcast_state();
            });
            return true;
        };
        cb.set_rgb = [this](const std::string& hex, int brightness, bool follow_theme) {
            uint8_t r = 0, g = 0, b = 0;
            bool hex_ok = grip::parse_hex_color(hex, r, g, b);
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
        };
        cb.set_rgb_effect = [this](const std::string& effect, const std::string& hex,
                                   int brightness, int speed) {
            if (!is_valid_rgb_effect(effect)) return false;
            uint8_t r = 0, g = 0, b = 0;
            bool hex_ok = grip::parse_hex_color(hex, r, g, b);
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
        };
        cb.set_eco_mode = [this](bool enabled) {
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                active_profile_.eco_mode = enabled;
                persist_active_profile_locked();
                sync_telemetry_from_profile_locked();
            }
            post_task([this, enabled] {
                if (bragi_.is_open()) {
                    bragi_.set_eco_mode(enabled, software_mode_);
                }
                broadcast_state();
            });
            return true;
        };
        cb.set_sleep_minutes = [this](int mins) {
            int clamped = std::clamp(mins, 0, 120);
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                active_profile_.sleep_minutes = clamped;
                persist_active_profile_locked();
                sync_telemetry_from_profile_locked();
            }
            post_task([this, clamped] {
                if (bragi_.is_open()) {
                    bragi_.set_sleep_minutes(clamped, software_mode_);
                }
                broadcast_state();
            });
            return true;
        };
        cb.set_sidetone = [this](int level) {
            int clamped = std::clamp(level, 0, 13);
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                active_profile_.sidetone_level = clamped;
                persist_active_profile_locked();
                sync_telemetry_from_profile_locked();
            }
            audio_.set_sidetone(clamped);
            post_task([this] { broadcast_state(); });
            return true;
        };
        cb.test_rumble = [this](int heavy, int light, int duration_ms) {
            int h = std::clamp(heavy, 0, 255);
            int l = std::clamp(light, 0, 255);
            int d = std::clamp(duration_ms, 50, 3000);
            post_task([this, h, l, d] {
                test_rumble_heavy_ = static_cast<uint8_t>(h);
                test_rumble_light_ = static_cast<uint8_t>(l);
                test_rumble_until_ = Clock::now() + std::chrono::milliseconds(d);
            });
            return true;
        };
        cb.toggle_mic_mute = [this] {
            trigger_mic_mute();
            return true;
        };
        cb.toggle_audio_mute = [this] {
            trigger_audio_mute();
            return true;
        };
        cb.set_live_telemetry = [this](bool enabled) {
            live_telemetry_.store(enabled);
            return true;
        };
        cb.start_calibration = [this] {
            calibrating_.store(true);
            post_task([this] {
                cal_session_.start();
                calibrating_.store(true);
                broadcast_state();
            });
            return true;
        };
        cb.finish_calibration = [this] {
            if (!calibrating_.load()) return false;
            post_task([this] {
                if (!cal_session_.active) {
                    calibrating_.store(false);
                    broadcast_state();
                    return;
                }
                if (cal_session_.center_samples == 0) {
                    cal_session_.active = false;
                    calibrating_.store(false);
                    broadcast_state();
                    return;
                }
                grip::StickCalibration base{};
                {
                    std::lock_guard<std::mutex> lock(state_mu_);
                    base = global_cfg_.calibration;
                }
                auto cal = cal_session_.finish(base);
                calibrating_.store(false);
                {
                    std::lock_guard<std::mutex> lock(state_mu_);
                    global_cfg_.calibration = cal;
                    grip::save_global_config(global_cfg_, config_path_);
                }
                remapper_.set_calibration(cal);
                broadcast_state();
            });
            return true;
        };
        cb.reset_calibration = [this] {
            post_task([this] {
                cal_session_.active = false;
                calibrating_.store(false);
                grip::StickCalibration neutral{};
                {
                    std::lock_guard<std::mutex> lock(state_mu_);
                    global_cfg_.calibration = neutral;
                    grip::save_global_config(global_cfg_, config_path_);
                }
                remapper_.set_calibration(neutral);
                broadcast_state();
            });
            return true;
        };
        cb.get_calibration_json = [this] {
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
        };
        cb.save_calibration_json = [this](const std::string& text) {
            try {
                auto j = json::parse(text);
                if (!j.is_object()) return false;
                grip::StickCalibration c{};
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
                        grip::save_global_config(global_cfg_, config_path_);
                    }
                    remapper_.set_calibration(c);
                    broadcast_state();
                });
                return true;
            } catch (...) {
                return false;
            }
        };
        cb.set_auto_switch = [this](bool enabled) {
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                global_cfg_.auto_switch_profiles = enabled;
                grip::save_global_config(global_cfg_, config_path_);
            }
            post_task([this] { broadcast_state(); });
            return true;
        };
        cb.set_passthrough_mode = [this](bool enabled) {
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
        };
        return dbus_.start(std::move(cb), bus_addr_);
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
        for (auto& p : profiles_) {
            if (p.name == active_profile_.name) {
                p = active_profile_;
                break;
            }
        }
        grip::save_profile_file(active_profile_, profiles_dir_);
    }

    bool select_profile_locked(const std::string& name, bool manual) {
        for (const auto& p : profiles_) {
            if (p.name == name) {
                active_profile_ = p;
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
        std::cout << "[gripd] switched profile -> " << next_name << "\n" << std::flush;
        apply_active_profile_to_hardware();
        broadcast_state();
    }

    void on_active_window(const std::string& win_class, const std::string& title) {
        std::string matched;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            if (!global_cfg_.auto_switch_profiles) return;
            for (const auto& p : profiles_) {
                for (const auto& cls : p.match_classes) {
                    if (!cls.empty() && win_class.find(cls) != std::string::npos) {
                        matched = p.name;
                        break;
                    }
                }
                if (!matched.empty()) break;
                for (const auto& t : p.match_titles) {
                    if (!t.empty() && title.find(t) != std::string::npos) {
                        matched = p.name;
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
        std::cout << "[gripd] auto-switched profile -> " << matched << " (" << win_class
                  << ")\n"
                  << std::flush;
        apply_active_profile_to_hardware();
        broadcast_state();
    }

    void rescan_hardware() {
        if (passthrough_mode_) return;
        auto snap = grip::discover_scuf_v2();
        if (!snap.active) {
            bool disconnected_now = (gamepad_fd_ >= 0 || bragi_.is_open());
            if (disconnected_now) {
                disconnect_controller();
            }
            grip::TransportKind t = snap.dongle_idle_present ? grip::TransportKind::DongleIdle
                                                                 : grip::TransportKind::None;
            bool changed = disconnected_now;
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                if (telemetry_.transport != t || telemetry_.connected) {
                    telemetry_.connected = false;
                    telemetry_.transport = t;
                    telemetry_.software_mode = false;
                    changed = true;
                }
            }
            if (changed) {
                broadcast_state();
            }
            return;
        }

        const auto& dev = *snap.active;
        if (gamepad_fd_ >= 0 && current_dev_.gamepad_hidraw == dev.gamepad_hidraw &&
            current_dev_.pid == dev.pid) {
            // Attach Bragi in-place if Interface 4 arrived after Interface 3
            if (!dev.bragi_hidraw.empty() &&
                (!bragi_.is_open() || current_dev_.bragi_hidraw != dev.bragi_hidraw)) {
                current_dev_.bragi_hidraw = dev.bragi_hidraw;
                attach_bragi(dev);
            }
            return;
        }

        bool had_prev = (gamepad_fd_ >= 0 || bragi_.is_open());
        disconnect_controller();
        if (!connect_controller(dev) && had_prev) {
            broadcast_state();
        }
    }

    void attach_bragi(const grip::DiscoveredController& dev) {
        std::string ctrl_fw, dongle_fw;
        int batt_pct = -1;
        grip::ChargeState charge = grip::ChargeState::Unknown;

        if (!dev.bragi_hidraw.empty() && bragi_.open(dev.bragi_hidraw, dev.transport)) {
            if (auto fw = bragi_.read_controller_firmware()) ctrl_fw = *fw;
            if (auto dfw = bragi_.read_dongle_firmware()) dongle_fw = *dfw;
            if (auto b = bragi_.read_battery()) {
                batt_pct = b->first;
                charge = b->second;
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

        std::cout << "[gripd] bragi attached (" << dev.bragi_hidraw << ") ctrl_fw=" << ctrl_fw
                  << (dongle_fw.empty() ? "" : (" dongle_fw=" + dongle_fw))
                  << " batt=" << batt_pct << "% sw_mode=" << (software_mode_ ? "on" : "off")
                  << "\n"
                  << std::flush;

        apply_active_profile_to_hardware();
        broadcast_state();
    }

    bool connect_controller(const grip::DiscoveredController& dev) {
        gamepad_fd_ = ::open(dev.gamepad_hidraw.c_str(), O_RDWR | O_NONBLOCK);
        if (gamepad_fd_ < 0) {
            std::cerr << "[gripd] failed to open " << dev.gamepad_hidraw << ": "
                      << std::strerror(errno) << "\n";
            return false;
        }
        current_dev_ = dev;
        decopier_.reset();
        remapper_.reset();
        rumble_mixer_.stop_all();
        soft_extra_buttons_ = 0;

        if (!vpad_.is_open() && !vpad_.create()) {
            std::cerr << "[gripd] failed to create /dev/uinput Xbox gamepad: "
                      << std::strerror(errno) << "\n";
        }
        if (!vkbd_.is_open() && !vkbd_.create()) {
            std::cerr << "[gripd] warning: failed to create /dev/uinput keyboard\n";
        }

        std::string ctrl_fw, dongle_fw;
        int batt_pct = -1;
        grip::ChargeState charge = grip::ChargeState::Unknown;

        if (!dev.bragi_hidraw.empty() && bragi_.open(dev.bragi_hidraw, dev.transport)) {
            if (auto fw = bragi_.read_controller_firmware()) ctrl_fw = *fw;
            if (auto dfw = bragi_.read_dongle_firmware()) dongle_fw = *dfw;
            if (auto b = bragi_.read_battery()) {
                batt_pct = b->first;
                charge = b->second;
            }
            // Enter Software Mode for clean P1-P4/S1-S2/G1-G5 events (zero hardware copy noise)
            // and direct 9-LED RGB lightbar control.
            software_mode_ = bragi_.set_software_mode();
        } else {
            software_mode_ = false;
        }

        {
            std::lock_guard<std::mutex> lock(state_mu_);
            telemetry_.connected = true;
            telemetry_.transport = dev.transport;
            telemetry_.controller_firmware = ctrl_fw;
            telemetry_.dongle_firmware = dongle_fw;
            telemetry_.battery_percent = batt_pct;
            telemetry_.charge_state = charge;
            telemetry_.software_mode = software_mode_;
        }

        std::cout << "[gripd] connected (" << grip::transport_name(dev.transport)
                  << ") gamepad=" << dev.gamepad_hidraw << " bragi=" << dev.bragi_hidraw
                  << " ctrl_fw=" << ctrl_fw
                  << (dongle_fw.empty() ? "" : (" dongle_fw=" + dongle_fw))
                  << " batt=" << batt_pct << "% sw_mode=" << (software_mode_ ? "on" : "off")
                  << "\n"
                  << std::flush;

        apply_active_profile_to_hardware();

        if (global_cfg_.unlock_alsa_headset) {
            audio_.unlock_scuf_headset_volume();
        }
        audio_.refresh_mute_states([this](bool a, bool m) {
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                telemetry_.audio_muted = a;
                telemetry_.mic_muted = m;
            }
            post_task([this] { broadcast_state(); });
        });

        broadcast_state();
        return true;
    }

    void disconnect_controller() {
        bool was_open = (gamepad_fd_ >= 0) || bragi_.is_open() || vpad_.is_open();
        if (gamepad_fd_ >= 0) {
            send_rumble_packet(0, 0);
            ::close(gamepad_fd_);
            gamepad_fd_ = -1;
        }
        if (bragi_.is_open()) {
            if (software_mode_) {
                bragi_.set_hardware_mode();
            }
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
        poll_count_ = 0;
        current_poll_hz_ = 0;
        poll_window_start_ = Clock::now();
        rumble_mixer_.stop_all();
        remapper_.reset();
        decopier_.reset();
        vpad_.destroy();
        vkbd_.destroy();
        current_dev_ = {};
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            telemetry_.connected = false;
            telemetry_.transport = grip::TransportKind::None;
            telemetry_.software_mode = false;
            telemetry_.battery_percent = -1;
            telemetry_.charge_state = grip::ChargeState::Unknown;
            telemetry_.controller_firmware.clear();
            telemetry_.dongle_firmware.clear();
        }
        if (was_open) {
            std::cout << "[gripd] controller disconnected\n" << std::flush;
        }
    }

    void shutdown_hardware() {
        disconnect_controller();
    }

    void apply_active_profile_to_hardware() {
        grip::Profile prof;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            prof = active_profile_;
        }
        remapper_.set_profile(prof);
        rumble_mixer_.set_gains(prof.rumble_master, prof.rumble_heavy, prof.rumble_light,
                                prof.rumble_min_ms);
        if (bragi_.is_open()) {
            bragi_.set_eco_mode(prof.eco_mode, software_mode_);
            bragi_.set_sleep_minutes(prof.sleep_minutes, software_mode_);
            apply_rgb_to_hardware();
        }
        audio_.set_sidetone(prof.sidetone_level);
    }

    static std::array<uint8_t, 3> hsv_to_rgb(float h, float s, float v) {
        float c = v * s;
        float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
        float m = v - c;
        float r = 0, g = 0, b = 0;
        if (h < 60) { r = c; g = x; }
        else if (h < 120) { r = x; g = c; }
        else if (h < 180) { g = c; b = x; }
        else if (h < 240) { g = x; b = c; }
        else if (h < 300) { r = x; b = c; }
        else { r = c; b = x; }
        return {
            static_cast<uint8_t>(std::clamp<int>(static_cast<int>((r + m) * 255.0f), 0, 255)),
            static_cast<uint8_t>(std::clamp<int>(static_cast<int>((g + m) * 255.0f), 0, 255)),
            static_cast<uint8_t>(std::clamp<int>(static_cast<int>((b + m) * 255.0f), 0, 255)),
        };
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
            int pct = (batt >= 0) ? batt : 100;
            int lit = std::clamp(static_cast<int>(std::ceil(pct * 9.0 / 100.0)), 1, 9);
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
            if (auto accent = grip::read_omarchy_accent_color()) {
                hex = *accent;
                last_theme_accent_ = hex;
                std::lock_guard<std::mutex> lock(state_mu_);
                telemetry_.rgb_color = hex;
            }
        }
        uint8_t r = 122, g = 162, b = 247;
        grip::parse_hex_color(hex, r, g, b);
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

        double sec = std::chrono::duration<double>(now.time_since_epoch()).count();
        double rate = 0.25 + speed * 0.14;
        std::array<std::array<uint8_t, 3>, 9> leds{};

        if (effect == "rainbow") {
            for (int i = 0; i < 9; ++i) {
                float hue = static_cast<float>(std::fmod(sec * rate * 90.0 + i * 32.0, 360.0));
                leds[static_cast<size_t>(i)] = hsv_to_rgb(hue, 0.92f, 1.0f);
            }
            bragi_.write_rgb_leds(leds, brightness, set_hw_brightness);
        } else {
            uint8_t r = 122, g = 162, b = 247;
            grip::parse_hex_color(hex, r, g, b);
            float pulse = 0.18f + 0.82f * static_cast<float>(0.5 + 0.5 * std::sin(sec * rate * 3.14159));
            std::array<uint8_t, 3> col = {
                static_cast<uint8_t>(std::lround(r * pulse)),
                static_cast<uint8_t>(std::lround(g * pulse)),
                static_cast<uint8_t>(std::lround(b * pulse)),
            };
            for (auto& c : leds) c = col;
            bragi_.write_rgb_leds(leds, brightness, set_hw_brightness);
        }
    }

    void maybe_sync_omarchy_theme_rgb() {
        bool follow = false;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            follow = active_profile_.rgb_follow_theme;
        }
        if (!follow) return;
        auto accent = grip::read_omarchy_accent_color();
        if (accent && *accent != last_theme_accent_) {
            apply_rgb_to_hardware();
            broadcast_state();
        }
    }

    void poll_battery() {
        if (!bragi_.is_open()) return;
        auto b = bragi_.read_battery();
        if (!b) return;
        bool changed = false;
        bool battery_effect = false;
        {
            std::lock_guard<std::mutex> lock(state_mu_);
            if (telemetry_.battery_percent != b->first || telemetry_.charge_state != b->second) {
                telemetry_.battery_percent = b->first;
                telemetry_.charge_state = b->second;
                changed = true;
            }
            battery_effect = (active_profile_.rgb_effect == "battery");
        }
        if (changed) {
            if (battery_effect) {
                apply_rgb_to_hardware();
            }
            broadcast_state();
        }
    }

    bool read_gamepad_reports(Clock::time_point now) {
        std::array<uint8_t, 64> buf{};
        while (true) {
            ssize_t n = ::read(gamepad_fd_, buf.data(), buf.size());
            if (n < 0) {
                if (errno == EINTR) continue;
                if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                disconnect_controller();
                rescan_hardware();
                return false;
            }
            if (n == 0) break;
            auto decoded = grip::decode_gamepad_report(buf.data(), static_cast<size_t>(n));
            if (!decoded) continue;

            // Track live report rate (Hz) over rolling 500ms windows
            ++poll_count_;
            auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - poll_window_start_).count();
            if (elapsed_ms >= 500) {
                current_poll_hz_ = static_cast<int>(std::lround(poll_count_ * 1000.0 / elapsed_ms));
                poll_count_ = 0;
                poll_window_start_ = now;
            }

            grip::RawControllerState state = *decoded;
            if (software_mode_) {
                // Replace extra bits with clean Bragi Report 0x03 events
                state.buttons = (state.buttons & ~kSoftExtrasMask) | soft_extra_buttons_;
            } else {
                state = decopier_.apply(state);
            }

            last_raw_state_ = state;
            dispatch_raw_state(state, now);
        }
        return true;
    }

    void read_bragi_async(Clock::time_point now) {
        bragi_.poll_async_events();
        process_queued_bragi_events(now);
    }

    void process_queued_bragi_events(Clock::time_point now) {
        for (const auto& pkt : bragi_.take_key_events()) {
            if (auto mask = grip::decode_bragi_key_event(pkt.data(), pkt.size())) {
                if (*mask != soft_extra_buttons_) {
                    soft_extra_buttons_ = *mask;
                    if (software_mode_) {
                        last_raw_state_.buttons =
                            (last_raw_state_.buttons & ~kSoftExtrasMask) | soft_extra_buttons_;
                        dispatch_raw_state(last_raw_state_, now);
                    }
                }
            }
        }
        for (uint8_t consumer : bragi_.take_consumer_events()) {
            if (consumer & 0x01) audio_.adjust_volume(+5);
            if (consumer & 0x02) audio_.adjust_volume(-5);
            if (consumer & 0x04) trigger_audio_mute();
        }
    }

    void dispatch_raw_state(const grip::RawControllerState& state, Clock::time_point now) {
        if (cal_session_.active) {
            cal_session_.observe(state);
        }
        auto out = remapper_.process(state, now);
        vpad_.emit_state(out.gamepad);
        vkbd_.set_held_keys(out.held_keys);

        for (auto act : out.actions) {
            switch (act) {
                case grip::DaemonAction::ProfileCycle: cycle_profile(); break;
                case grip::DaemonAction::AudioMute: trigger_audio_mute(); break;
                case grip::DaemonAction::MicMute: trigger_mic_mute(); break;
                case grip::DaemonAction::VolumeUp: audio_.adjust_volume(+5); break;
                case grip::DaemonAction::VolumeDown: audio_.adjust_volume(-5); break;
            }
        }

        if (live_telemetry_.load() && now >= next_live_emit_) {
            next_live_emit_ = now + std::chrono::milliseconds(16);  // ~60 Hz UI visualizer
            json pressed = json::array();
            for (size_t i = 0; i < grip::kButtonCount; ++i) {
                auto b = static_cast<grip::Button>(i);
                if (state.pressed(b)) pressed.push_back(std::string(grip::button_name(b)));
            }
            json frame = {
                {"raw_lx", state.lx},
                {"raw_ly", state.ly},
                {"raw_rx", state.rx},
                {"raw_ry", state.ry},
                {"raw_lt", state.lt},
                {"raw_rt", state.rt},
                {"out_lx", out.gamepad.lx},
                {"out_ly", out.gamepad.ly},
                {"out_rx", out.gamepad.rx},
                {"out_ry", out.gamepad.ry},
                {"out_lt", out.gamepad.lt},
                {"out_rt", out.gamepad.rt},
                {"pressed", pressed},
                {"shift", out.shift_active},
                {"sniper", out.sniper_active},
                {"poll_hz", current_poll_hz_},
            };
            dbus_.emit_live_frame(frame.dump());
        }
    }

    void trigger_mic_mute() {
        audio_.toggle_mic_mute([this](bool muted) {
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                telemetry_.mic_muted = muted;
            }
            post_task([this] { broadcast_state(); });
        });
    }

    void trigger_audio_mute() {
        audio_.toggle_audio_mute([this](bool muted) {
            {
                std::lock_guard<std::mutex> lock(state_mu_);
                telemetry_.audio_muted = muted;
            }
            post_task([this] { broadcast_state(); });
        });
    }

    void update_rumble_output(Clock::time_point now) {
        auto [heavy, light] = rumble_mixer_.sample(now);
        if (now < test_rumble_until_) {
            heavy = std::max(heavy, test_rumble_heavy_);
            light = std::max(light, test_rumble_light_);
        }
        bool running = (heavy > 0 || light > 0);
        bool changed = (heavy != last_rumble_heavy_ || light != last_rumble_light_);
        bool refresh_due = running && (now - last_rumble_sent_ >= std::chrono::milliseconds(100));
        if (changed || refresh_due) {
            if (send_rumble_packet(heavy, light) || (errno != EAGAIN && errno != EWOULDBLOCK)) {
                last_rumble_heavy_ = heavy;
                last_rumble_light_ = light;
                last_rumble_sent_ = now;
            }
        }
    }

    bool send_rumble_packet(uint8_t heavy, uint8_t light) {
        if (gamepad_fd_ < 0) return false;
        auto pkt = grip::build_rumble_packet(heavy, light);
        ssize_t n = -1;
        do {
            n = ::write(gamepad_fd_, pkt.data(), pkt.size());
        } while (n < 0 && errno == EINTR);
        return n == static_cast<ssize_t>(pkt.size());
    }

    std::filesystem::path config_dir_;
    std::filesystem::path profiles_dir_;
    std::filesystem::path config_path_;
    bool no_hardware_ = false;
    std::string bus_addr_;

    int wake_fd_ = -1;
    udev* udev_ = nullptr;
    udev_monitor* udev_mon_ = nullptr;

    std::mutex state_mu_;
    grip::GlobalConfig global_cfg_;
    std::vector<grip::Profile> profiles_;
    grip::Profile active_profile_ = grip::make_default_profile();
    bool manual_profile_override_ = false;
    grip::DeviceTelemetry telemetry_;

    std::mutex task_mu_;
    std::queue<std::function<void()>> tasks_;

    std::atomic<bool> live_telemetry_{false};
    std::atomic<bool> calibrating_{false};

    int gamepad_fd_ = -1;
    grip::DiscoveredController current_dev_{};
    grip::BragiClient bragi_;
    grip::VirtualXboxPad vpad_;
    grip::VirtualKeyboard vkbd_;
    grip::HardwareDecopier decopier_;
    grip::RemapEngine remapper_;
    grip::RumbleMixer rumble_mixer_;
    grip::HyprlandWatcher hypr_;

    bool software_mode_ = false;
    bool passthrough_mode_ = false;
    uint64_t soft_extra_buttons_ = 0;
    grip::RawControllerState last_raw_state_{};
    std::string last_theme_accent_;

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

    // Thread-owning members declared last so they are destroyed before state/mutexes/wake_fd_
    grip::AudioController audio_;
    grip::DbusServer dbus_;
};

}  // namespace

int main(int argc, char** argv) {
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    std::signal(SIGPIPE, SIG_IGN);

    std::filesystem::path cfg_dir = grip::config_root_dir();
    bool no_hardware = false;
    std::string bus_addr;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--no-hardware") {
            no_hardware = true;
        } else if (arg == "--config-dir" && i + 1 < argc) {
            cfg_dir = argv[++i];
        } else if (arg == "--dbus-address" && i + 1 < argc) {
            bus_addr = argv[++i];
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: gripd [--config-dir PATH] [--no-hardware] [--dbus-address ADDR]\n";
            return 0;
        }
    }

    GripDaemon daemon(cfg_dir, no_hardware, bus_addr);
    return daemon.run();
}
