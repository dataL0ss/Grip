#include "common/profile.hpp"
#include "common/analog_math.hpp"
#include "common/keycodes.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#endif

namespace grip {

using json = nlohmann::json;

namespace {

std::string binding_kind_to_str(BindingKind k) {
    switch (k) {
        case BindingKind::None: return "none";
        case BindingKind::Gamepad: return "gamepad";
        case BindingKind::Keyboard: return "keyboard";
        case BindingKind::Macro: return "macro";
        case BindingKind::ShiftModifier: return "shift";
        case BindingKind::SniperMode: return "sniper";
        case BindingKind::ProfileCycle: return "profile_cycle";
        case BindingKind::AudioMute: return "audio_mute";
        case BindingKind::MicMute: return "mic_mute";
        case BindingKind::VolumeUp: return "volume_up";
        case BindingKind::VolumeDown: return "volume_down";
    }
    return "none";
}

BindingKind binding_kind_from_str(const std::string& s) {
    if (s == "gamepad") return BindingKind::Gamepad;
    if (s == "keyboard") return BindingKind::Keyboard;
    if (s == "macro") return BindingKind::Macro;
    if (s == "shift") return BindingKind::ShiftModifier;
    if (s == "sniper") return BindingKind::SniperMode;
    if (s == "profile_cycle") return BindingKind::ProfileCycle;
    if (s == "audio_mute") return BindingKind::AudioMute;
    if (s == "mic_mute") return BindingKind::MicMute;
    if (s == "volume_up") return BindingKind::VolumeUp;
    if (s == "volume_down") return BindingKind::VolumeDown;
    return BindingKind::None;
}

json stick_to_json(const StickTuning& s) {
    json pts = json::array();
    for (const auto& pt : s.curve) {
        pts.push_back({{"x", pt.x}, {"y", pt.y}});
    }
    return {
        {"inner_deadzone", s.inner_deadzone},
        {"outer_deadzone", s.outer_deadzone},
        {"mode", s.mode == DeadzoneMode::Axial ? "axial" : "radial"},
        {"invert_y", s.invert_y},
        {"preset", s.preset},
        {"curve", pts},
    };
}

StickTuning stick_from_json(const json& j) {
    StickTuning s;
    s.inner_deadzone = j.value("inner_deadzone", s.inner_deadzone);
    s.outer_deadzone = j.value("outer_deadzone", s.outer_deadzone);
    s.mode = (j.value("mode", "radial") == "axial") ? DeadzoneMode::Axial : DeadzoneMode::Radial;
    s.invert_y = j.value("invert_y", false);
    s.preset = j.value("preset", "linear");
    if (j.contains("curve") && j["curve"].is_array() && j["curve"].size() == 6) {
        for (size_t i = 0; i < 6; ++i) {
            s.curve[i].x = j["curve"][i].value("x", s.curve[i].x);
            s.curve[i].y = j["curve"][i].value("y", s.curve[i].y);
        }
    } else {
        s.curve = curve_for_preset(s.preset);
    }
    return s;
}

json trigger_to_json(const TriggerTuning& t) {
    return {
        {"inner_deadzone", t.inner_deadzone},
        {"outer_deadzone", t.outer_deadzone},
        {"hair_trigger", t.hair_trigger},
        {"hair_threshold", t.hair_threshold},
    };
}

TriggerTuning trigger_from_json(const json& j) {
    TriggerTuning t;
    t.inner_deadzone = j.value("inner_deadzone", t.inner_deadzone);
    t.outer_deadzone = j.value("outer_deadzone", t.outer_deadzone);
    t.hair_trigger = j.value("hair_trigger", t.hair_trigger);
    t.hair_threshold = j.value("hair_threshold", t.hair_threshold);
    return t;
}

json binding_to_json(const Binding& b) {
    json j = {
        {"kind", binding_kind_to_str(b.kind)},
        {"target", b.target},
    };
    if (!b.macro.empty()) {
        json arr = json::array();
        for (const auto& step : b.macro) {
            arr.push_back({{"key", step.key}, {"press", step.press}, {"delay_ms", step.delay_ms}});
        }
        j["macro"] = arr;
    }
    return j;
}

Binding binding_from_json(const json& j) {
    Binding b;
    b.kind = binding_kind_from_str(j.value("kind", "none"));
    b.target = j.value("target", "");
    if (j.contains("macro") && j["macro"].is_array()) {
        for (const auto& item : j["macro"]) {
            MacroStep step;
            step.key = item.value("key", "");
            step.press = item.value("press", true);
            step.delay_ms = item.value("delay_ms", 20u);
            b.macro.push_back(step);
        }
    }
    return b;
}

std::string sanitize_filename(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') {
            out.push_back(c);
        } else if (c == ' ') {
            out.push_back('_');
        }
    }
    return out.empty() ? "profile" : out;
}

bool is_blank_string(const std::string& s) {
    return std::all_of(s.begin(), s.end(),
                       [](unsigned char c) { return std::isspace(c) != 0; });
}

std::string fnv1a_hex(const std::string& s) {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) {
        h ^= c;
        h *= 16777619u;
    }
    char buf[9];
    std::snprintf(buf, sizeof(buf), "%08x", h);
    return std::string(buf);
}

std::optional<std::filesystem::path> find_profile_file_by_name(const std::filesystem::path& dir,
                                                               const std::string& name) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) return std::nullopt;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
        std::ifstream in(entry.path());
        if (!in) continue;
        try {
            json j = json::parse(in);
            if (j.is_object() && j.value("name", "") == name) {
                return entry.path();
            }
        } catch (...) {
        }
    }
    return std::nullopt;
}

}  // namespace

Profile make_default_profile() {
    Profile p;
    p.name = "Default";
    // Ergonomic SCUF Envision defaults: paddles -> ABXY, SAX -> LB/RB, G-keys -> media/utility
    p.bindings["P1"] = {BindingKind::Gamepad, "A", {}};
    p.bindings["P2"] = {BindingKind::Gamepad, "X", {}};
    p.bindings["P3"] = {BindingKind::Gamepad, "Y", {}};
    p.bindings["P4"] = {BindingKind::Gamepad, "B", {}};
    p.bindings["S1"] = {BindingKind::SniperMode, "", {}};
    p.bindings["S2"] = {BindingKind::ShiftModifier, "", {}};
    p.bindings["G1"] = {BindingKind::VolumeDown, "", {}};
    p.bindings["G2"] = {BindingKind::VolumeUp, "", {}};
    p.bindings["G3"] = {BindingKind::AudioMute, "", {}};
    p.bindings["G4"] = {BindingKind::MicMute, "", {}};
    p.bindings["G5"] = {BindingKind::ProfileCycle, "", {}};
    p.bindings["PROFILE"] = {BindingKind::ProfileCycle, "", {}};

    // Shift layer example bindings (hold S2 + paddle/G-key)
    p.shift_bindings["P1"] = {BindingKind::Gamepad, "LS", {}};
    p.shift_bindings["P4"] = {BindingKind::Gamepad, "RS", {}};
    p.shift_bindings["G1"] = {BindingKind::Keyboard, "KEY_F12", {}};
    return p;
}

std::filesystem::path config_root_dir() {
#ifdef _WIN32
    PWSTR appdata = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata)) && appdata) {
        std::filesystem::path p(appdata);
        CoTaskMemFree(appdata);
        return p / "Grip";
    }
    if (const char* env = std::getenv("APPDATA"); env && *env) {
        return std::filesystem::path(env) / "Grip";
    }
    return std::filesystem::temp_directory_path() / "Grip";
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / "grip";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".config" / "grip";
    }
    return "/tmp/grip";
#endif
}

std::filesystem::path profiles_dir() {
    return config_root_dir() / "profiles";
}

std::filesystem::path global_config_path() {
    return config_root_dir() / "config.json";
}

std::string profile_to_json(const Profile& p) {
    json j = {
        {"name", p.name},
        {"match_classes", p.match_classes},
        {"match_titles", p.match_titles},
        {"left_stick", stick_to_json(p.left_stick)},
        {"right_stick", stick_to_json(p.right_stick)},
        {"left_trigger", trigger_to_json(p.left_trigger)},
        {"right_trigger", trigger_to_json(p.right_trigger)},
        {"sniper_scale", p.sniper_scale},
        {"rumble_master", p.rumble_master},
        {"rumble_heavy", p.rumble_heavy},
        {"rumble_light", p.rumble_light},
        {"rumble_min_ms", p.rumble_min_ms},
        {"rgb_color", p.rgb_color},
        {"rgb_brightness", p.rgb_brightness},
        {"rgb_follow_theme", p.rgb_follow_theme},
        {"rgb_effect", p.rgb_effect},
        {"rgb_speed", p.rgb_speed},
        {"eco_mode", p.eco_mode},
        {"sleep_minutes", p.sleep_minutes},
        {"sidetone_level", p.sidetone_level},
        {"bindings", json::object()},
        {"shift_bindings", json::object()},
    };
    for (const auto& [k, v] : p.bindings) {
        j["bindings"][k] = binding_to_json(v);
    }
    for (const auto& [k, v] : p.shift_bindings) {
        j["shift_bindings"][k] = binding_to_json(v);
    }
    return j.dump(2);
}

std::optional<Profile> profile_from_json(const std::string& json_text) {
    try {
        json j = json::parse(json_text);
        if (!j.is_object()) return std::nullopt;
        Profile p;
        p.name = j.value("name", "Default");
        if (is_blank_string(p.name)) return std::nullopt;
        if (j.contains("match_classes") && j["match_classes"].is_array()) {
            p.match_classes = j["match_classes"].get<std::vector<std::string>>();
        }
        if (j.contains("match_titles") && j["match_titles"].is_array()) {
            p.match_titles = j["match_titles"].get<std::vector<std::string>>();
        }
        if (j.contains("left_stick") && j["left_stick"].is_object()) {
            p.left_stick = stick_from_json(j["left_stick"]);
        }
        if (j.contains("right_stick") && j["right_stick"].is_object()) {
            p.right_stick = stick_from_json(j["right_stick"]);
        }
        if (j.contains("left_trigger") && j["left_trigger"].is_object()) {
            p.left_trigger = trigger_from_json(j["left_trigger"]);
        }
        if (j.contains("right_trigger") && j["right_trigger"].is_object()) {
            p.right_trigger = trigger_from_json(j["right_trigger"]);
        }
        p.sniper_scale = j.value("sniper_scale", p.sniper_scale);
        p.rumble_master = j.value("rumble_master", p.rumble_master);
        p.rumble_heavy = j.value("rumble_heavy", p.rumble_heavy);
        p.rumble_light = j.value("rumble_light", p.rumble_light);
        p.rumble_min_ms = j.value("rumble_min_ms", p.rumble_min_ms);
        p.rgb_color = j.value("rgb_color", p.rgb_color);
        p.rgb_brightness = std::clamp(j.value("rgb_brightness", p.rgb_brightness), 0, 100);
        p.rgb_follow_theme = j.value("rgb_follow_theme", p.rgb_follow_theme);
        p.rgb_effect = j.value("rgb_effect", p.rgb_follow_theme ? "theme" : "static");
        p.rgb_speed = std::clamp(j.value("rgb_speed", p.rgb_speed), 1, 10);
        p.eco_mode = j.value("eco_mode", p.eco_mode);
        p.sleep_minutes = std::clamp(j.value("sleep_minutes", p.sleep_minutes), 0, 120);
        p.sidetone_level = std::clamp(j.value("sidetone_level", p.sidetone_level), 0, 13);

        if (j.contains("bindings") && j["bindings"].is_object()) {
            for (auto& [k, v] : j["bindings"].items()) {
                p.bindings[k] = binding_from_json(v);
            }
        }
        if (j.contains("shift_bindings") && j["shift_bindings"].is_object()) {
            for (auto& [k, v] : j["shift_bindings"].items()) {
                p.shift_bindings[k] = binding_from_json(v);
            }
        }
        return p;
    } catch (...) {
        return std::nullopt;
    }
}

bool save_profile_file(const Profile& p, const std::filesystem::path& dir) {
    if (is_blank_string(p.name)) return false;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::filesystem::path path;
    if (auto existing = find_profile_file_by_name(dir, p.name)) {
        path = *existing;
    } else {
        const std::string base = sanitize_filename(p.name);
        path = dir / (base + ".json");
        if (std::filesystem::exists(path, ec)) {
            const std::string h = fnv1a_hex(p.name);
            path = dir / (base + "_" + h + ".json");
            for (int n = 1; std::filesystem::exists(path, ec); ++n) {
                path = dir / (base + "_" + h + "_" + std::to_string(n) + ".json");
            }
        }
    }
    std::ofstream out(path);
    if (!out) return false;
    out << profile_to_json(p) << "\n";
    return out.good();
}

std::vector<Profile> load_all_profiles(const std::filesystem::path& dir) {
    std::vector<Profile> result;
    std::error_code ec;
    if (std::filesystem::exists(dir, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
            std::ifstream in(entry.path());
            if (!in) continue;
            std::ostringstream ss;
            ss << in.rdbuf();
            if (auto prof = profile_from_json(ss.str())) {
                result.push_back(std::move(*prof));
            }
        }
    }
    std::sort(result.begin(), result.end(), [](const Profile& a, const Profile& b) {
        const bool a_def = (a.name == "Default");
        const bool b_def = (b.name == "Default");
        if (a_def != b_def) return a_def;
        return a.name < b.name;
    });
    if (result.empty()) {
        Profile def = make_default_profile();
        save_profile_file(def, dir);
        result.push_back(std::move(def));
    }
    return result;
}

bool delete_profile_file(const std::string& name, const std::filesystem::path& dir) {
    if (name == "Default") return false;
    auto path = find_profile_file_by_name(dir, name);
    if (!path) return false;
    std::error_code ec;
    return std::filesystem::remove(*path, ec);
}

GlobalConfig load_global_config(const std::filesystem::path& path) {
    GlobalConfig cfg;
    std::ifstream in(path);
    if (!in) return cfg;
    try {
        json j = json::parse(in);
        cfg.default_profile = j.value("default_profile", cfg.default_profile);
        cfg.auto_switch_profiles = j.value("auto_switch_profiles", cfg.auto_switch_profiles);
        cfg.unlock_alsa_headset = j.value("unlock_alsa_headset", cfg.unlock_alsa_headset);
        if (j.contains("calibration") && j["calibration"].is_object()) {
            const auto& c = j["calibration"];
            cfg.calibration.lx_center = c.value("lx_center", int16_t{0});
            cfg.calibration.ly_center = c.value("ly_center", int16_t{0});
            cfg.calibration.rx_center = c.value("rx_center", int16_t{0});
            cfg.calibration.ry_center = c.value("ry_center", int16_t{0});
            cfg.calibration.lx_scale_neg = c.value("lx_scale_neg", 1.0f);
            cfg.calibration.lx_scale_pos = c.value("lx_scale_pos", 1.0f);
            cfg.calibration.ly_scale_neg = c.value("ly_scale_neg", 1.0f);
            cfg.calibration.ly_scale_pos = c.value("ly_scale_pos", 1.0f);
            cfg.calibration.rx_scale_neg = c.value("rx_scale_neg", 1.0f);
            cfg.calibration.rx_scale_pos = c.value("rx_scale_pos", 1.0f);
            cfg.calibration.ry_scale_neg = c.value("ry_scale_neg", 1.0f);
            cfg.calibration.ry_scale_pos = c.value("ry_scale_pos", 1.0f);
            cfg.calibration.lt_min = c.value("lt_min", uint16_t{0});
            cfg.calibration.lt_max = c.value("lt_max", uint16_t{1023});
            cfg.calibration.rt_min = c.value("rt_min", uint16_t{0});
            cfg.calibration.rt_max = c.value("rt_max", uint16_t{1023});
        }
    } catch (...) {
    }
    return cfg;
}

bool save_global_config(const GlobalConfig& cfg, const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    json j = {
        {"default_profile", cfg.default_profile},
        {"auto_switch_profiles", cfg.auto_switch_profiles},
        {"unlock_alsa_headset", cfg.unlock_alsa_headset},
        {"calibration", {
            {"lx_center", cfg.calibration.lx_center},
            {"ly_center", cfg.calibration.ly_center},
            {"rx_center", cfg.calibration.rx_center},
            {"ry_center", cfg.calibration.ry_center},
            {"lx_scale_neg", cfg.calibration.lx_scale_neg},
            {"lx_scale_pos", cfg.calibration.lx_scale_pos},
            {"ly_scale_neg", cfg.calibration.ly_scale_neg},
            {"ly_scale_pos", cfg.calibration.ly_scale_pos},
            {"rx_scale_neg", cfg.calibration.rx_scale_neg},
            {"rx_scale_pos", cfg.calibration.rx_scale_pos},
            {"ry_scale_neg", cfg.calibration.ry_scale_neg},
            {"ry_scale_pos", cfg.calibration.ry_scale_pos},
            {"lt_min", cfg.calibration.lt_min},
            {"lt_max", cfg.calibration.lt_max},
            {"rt_min", cfg.calibration.rt_min},
            {"rt_max", cfg.calibration.rt_max},
        }},
    };
    std::ofstream out(path);
    if (!out) return false;
    out << j.dump(2) << "\n";
    return out.good();
}

std::optional<std::string> read_omarchy_accent_color() {
#ifdef _WIN32
    DWORD val = 0;
    DWORD sz = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor",
                     RRF_RT_REG_DWORD, nullptr, &val, &sz) == ERROR_SUCCESS) {
        unsigned r = val & 0xFFu;
        unsigned g = (val >> 8) & 0xFFu;
        unsigned b = (val >> 16) & 0xFFu;
        char buf[8];
        std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", r, g, b);
        return std::string(buf);
    }
    return std::nullopt;
#else
    const char* home = std::getenv("HOME");
    if (!home || !*home) return std::nullopt;
    std::filesystem::path colors_toml =
        std::filesystem::path(home) / ".config" / "omarchy" / "current" / "theme" / "colors.toml";
    std::ifstream in(colors_toml);
    if (!in) return std::nullopt;
    std::string line;
    std::regex accent_re(R"(^\s*accent\s*=\s*["'](#[0-9a-fA-F]{6})["'])");
    std::smatch m;
    while (std::getline(in, line)) {
        if (std::regex_search(line, m, accent_re)) {
            return m[1].str();
        }
    }
    return std::nullopt;
#endif
}

bool parse_hex_color(const std::string& hex, uint8_t& r, uint8_t& g, uint8_t& b) {
    std::string s = hex;
    if (!s.empty() && s[0] == '#') s.erase(s.begin());
    if (s.size() != 6) return false;
    if (!std::all_of(s.begin(), s.end(),
                     [](unsigned char c) { return std::isxdigit(c) != 0; })) {
        return false;
    }
    try {
        unsigned long val = std::stoul(s, nullptr, 16);
        r = static_cast<uint8_t>((val >> 16) & 0xFF);
        g = static_cast<uint8_t>((val >> 8) & 0xFF);
        b = static_cast<uint8_t>(val & 0xFF);
        return true;
    } catch (...) {
        return false;
    }
}

int evdev_key_from_name(std::string_view name) {
    return key_code_from_name(name);
}

}  // namespace grip
