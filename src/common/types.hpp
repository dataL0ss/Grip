#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace grip {

enum class Button : uint8_t {
    A = 0,
    B,
    X,
    Y,
    LB,
    RB,
    View,
    Menu,
    LS,
    RS,
    Home,
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
    P1,       // Back paddle outer left
    P2,       // Back paddle inner left
    P3,       // Back paddle inner right
    P4,       // Back paddle outer right
    S1,       // Side action (SAX) left
    S2,       // Side action (SAX) right
    G1,
    G2,
    G3,
    G4,
    G5,
    Profile,
    AudioMute,
    MicMute,
    Count
};

constexpr size_t kButtonCount = static_cast<size_t>(Button::Count);

constexpr uint64_t button_bit(Button b) {
    return uint64_t{1} << static_cast<uint8_t>(b);
}

constexpr bool is_extra_button(Button b) {
    return b == Button::P1 || b == Button::P2 || b == Button::P3 || b == Button::P4 ||
           b == Button::S1 || b == Button::S2 || b == Button::G1 || b == Button::G2 ||
           b == Button::G3 || b == Button::G4 || b == Button::G5;
}

constexpr bool is_paddle_or_sax(Button b) {
    return b == Button::P1 || b == Button::P2 || b == Button::P3 || b == Button::P4 ||
           b == Button::S1 || b == Button::S2;
}

std::string_view button_name(Button b);
bool button_from_name(std::string_view name, Button& out);

enum class TransportKind : uint8_t {
    None = 0,
    Wired,
    Wireless,
    DongleIdle,
};

std::string_view transport_name(TransportKind t);

enum class ChargeState : uint8_t {
    Unknown = 0,
    Charging = 1,
    Discharging = 2,
    Full = 3,
};

std::string_view charge_state_name(ChargeState c);

enum class DeadzoneMode : uint8_t {
    Radial = 0,
    Axial = 1,
};

struct CurvePoint {
    float x = 0.0f;  // 0.0 .. 1.0
    float y = 0.0f;  // 0.0 .. 1.0
};

struct StickTuning {
    float inner_deadzone = 0.04f;  // 0.0 .. 0.45 (Hall Effect defaults tight)
    float outer_deadzone = 0.02f;  // 0.0 .. 0.30
    DeadzoneMode mode = DeadzoneMode::Radial;
    bool invert_y = false;
    std::string preset = "linear";
    std::array<CurvePoint, 6> curve = {{
        {0.0f, 0.0f},
        {0.2f, 0.2f},
        {0.4f, 0.4f},
        {0.6f, 0.6f},
        {0.8f, 0.8f},
        {1.0f, 1.0f},
    }};
};

struct TriggerTuning {
    float inner_deadzone = 0.02f;
    float outer_deadzone = 0.02f;
    bool hair_trigger = false;
    float hair_threshold = 0.08f;  // 0.02 .. 0.80
};

struct StickCalibration {
    int16_t lx_center = 0;
    int16_t ly_center = 0;
    int16_t rx_center = 0;
    int16_t ry_center = 0;
    float lx_scale_neg = 1.0f;
    float lx_scale_pos = 1.0f;
    float ly_scale_neg = 1.0f;
    float ly_scale_pos = 1.0f;
    float rx_scale_neg = 1.0f;
    float rx_scale_pos = 1.0f;
    float ry_scale_neg = 1.0f;
    float ry_scale_pos = 1.0f;
    uint16_t lt_min = 0;
    uint16_t lt_max = 1023;
    uint16_t rt_min = 0;
    uint16_t rt_max = 1023;
};

struct RawControllerState {
    int16_t lx = 0;
    int16_t ly = 0;
    int16_t rx = 0;
    int16_t ry = 0;
    uint16_t lt = 0;  // 0..1023
    uint16_t rt = 0;  // 0..1023
    uint64_t buttons = 0;

    bool pressed(Button b) const { return (buttons & button_bit(b)) != 0; }
    void set(Button b, bool v = true) {
        if (v) buttons |= button_bit(b);
        else buttons &= ~button_bit(b);
    }
};

struct VirtualGamepadState {
    int16_t lx = 0;
    int16_t ly = 0;
    int16_t rx = 0;
    int16_t ry = 0;
    uint8_t lt = 0;   // 0..255 (standard Xbox 360 ABS_Z / ABS_RZ)
    uint8_t rt = 0;   // 0..255
    int8_t hat_x = 0; // -1, 0, +1
    int8_t hat_y = 0; // -1, 0, +1
    uint32_t xbox_buttons = 0;
};

struct DeviceTelemetry {
    bool connected = false;
    TransportKind transport = TransportKind::None;
    int battery_percent = -1;
    ChargeState charge_state = ChargeState::Unknown;
    std::string controller_firmware;
    std::string dongle_firmware;
    std::string active_profile = "Default";
    bool eco_mode = false;
    int sleep_minutes = 15;
    std::string rgb_color = "#7aa2f7";
    int rgb_brightness = 80;
    bool rgb_follow_theme = true;
    std::string rgb_effect = "theme";  // theme, static, breathing, rainbow, battery
    int rgb_speed = 5;                 // 1..10
    bool mic_muted = false;
    bool audio_muted = false;
    int sidetone_level = 0;
    bool software_mode = false;
    bool passthrough_mode = false;
};

}  // namespace grip
