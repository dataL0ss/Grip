#pragma once

#include "common/types.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace grip {

enum class BindingKind : uint8_t {
    None = 0,
    Gamepad,        // Standard Xbox button (e.g., "A", "B", "LB", "DUP")
    Keyboard,       // Linux evdev key names (e.g., "KEY_F12", "KEY_LEFTCTRL+KEY_C")
    Macro,          // Timed sequence of keyboard/gamepad steps
    ShiftModifier,  // Hold to activate shift_bindings layer
    SniperMode,     // Hold to scale right stick by sniper_scale
    ProfileCycle,   // Switch to next profile
    AudioMute,      // Toggle PipeWire default sink mute
    MicMute,        // Toggle PipeWire default source mute
    VolumeUp,
    VolumeDown,
};

struct MacroStep {
    std::string key;      // Linux KEY_* name or gamepad button name
    bool press = true;
    uint32_t delay_ms = 20;
};

struct Binding {
    BindingKind kind = BindingKind::None;
    std::string target;  // Gamepad button name or "+"-joined KEY_* combo
    std::vector<MacroStep> macro;
};

struct Profile {
    std::string name = "Default";
    std::vector<std::string> match_classes;  // Hyprland window classes or steam_app_<id>
    std::vector<std::string> match_titles;   // Substring match against Hyprland window title

    StickTuning left_stick;
    StickTuning right_stick;
    TriggerTuning left_trigger;
    TriggerTuning right_trigger;

    float sniper_scale = 0.40f;

    float rumble_master = 1.0f;  // 0.0 .. 2.0
    float rumble_heavy = 1.0f;   // 0.0 .. 2.0
    float rumble_light = 1.0f;   // 0.0 .. 2.0
    uint16_t rumble_min_ms = 25;

    std::string rgb_color = "#7aa2f7";
    int rgb_brightness = 80;       // 0..100
    bool rgb_follow_theme = true;  // Sync to ~/.config/omarchy/current/theme/colors.toml
    std::string rgb_effect = "theme";  // theme, static, breathing, rainbow, battery
    int rgb_speed = 5;                 // 1..10
    bool eco_mode = false;
    int sleep_minutes = 15;        // 0 = disabled
    int sidetone_level = 0;        // 0 = off, 1..13 hardware ALSA sidetone

    // Keyed by grip::Button name ("P1", "P2", "P3", "P4", "S1", "S2", "G1".."G5", etc.)
    std::map<std::string, Binding> bindings;
    std::map<std::string, Binding> shift_bindings;
};

struct GlobalConfig {
    std::string default_profile = "Default";
    bool auto_switch_profiles = true;
    bool unlock_alsa_headset = true;
    StickCalibration calibration;
};

Profile make_default_profile();

std::filesystem::path config_root_dir();
std::filesystem::path profiles_dir();
std::filesystem::path global_config_path();

std::string profile_to_json(const Profile& p);
std::optional<Profile> profile_from_json(const std::string& json_text);

bool save_profile_file(const Profile& p, const std::filesystem::path& dir = profiles_dir());
std::vector<Profile> load_all_profiles(const std::filesystem::path& dir = profiles_dir());
bool delete_profile_file(const std::string& name, const std::filesystem::path& dir = profiles_dir());

GlobalConfig load_global_config(const std::filesystem::path& path = global_config_path());
bool save_global_config(const GlobalConfig& cfg, const std::filesystem::path& path = global_config_path());

// Reads the active Omarchy theme accent hex color (e.g. "#7aa2f7") if available.
std::optional<std::string> read_omarchy_accent_color();

// Parses "#RRGGBB" into (r, g, b).
bool parse_hex_color(const std::string& hex, uint8_t& r, uint8_t& g, uint8_t& b);

// Converts a Linux KEY_* name (e.g. "KEY_SPACE", "KEY_LEFTCTRL", "KEY_MUTE") to evdev keycode.
int evdev_key_from_name(std::string_view name);

}  // namespace grip
