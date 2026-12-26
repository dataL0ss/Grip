#include "common/report_decoder.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace grip {

namespace {

constexpr std::array<std::string_view, kButtonCount> kButtonNames = {
    "A",      "B",      "X",       "Y",        "LB",        "RB",      "VIEW",
    "MENU",   "LS",     "RS",      "HOME",     "DUP",       "DDOWN",   "DLEFT",
    "DRIGHT", "P1",     "P2",      "P3",       "P4",        "S1",      "S2",
    "G1",     "G2",     "G3",      "G4",       "G5",        "PROFILE", "AUDIO_MUTE",
    "MIC_MUTE",
};

uint32_t read_bits_le(const uint8_t* payload, size_t start_bit, size_t count) {
    uint32_t out = 0;
    for (size_t i = 0; i < count; ++i) {
        size_t bit_idx = start_bit + i;
        size_t byte_idx = bit_idx / 8;
        size_t bit_off = bit_idx % 8;
        if ((payload[byte_idx] >> bit_off) & 1u) {
            out |= (1u << i);
        }
    }
    return out;
}

int16_t read_s16_le(const uint8_t* p) {
    uint16_t u = static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
    return static_cast<int16_t>(u);
}

uint32_t read_u32_le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

std::string_view button_name(Button b) {
    auto idx = static_cast<size_t>(b);
    if (idx < kButtonNames.size()) return kButtonNames[idx];
    return "UNKNOWN";
}

bool button_from_name(std::string_view name, Button& out) {
    std::string upper;
    upper.reserve(name.size());
    for (char c : name) upper.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    // Aliases for ergonomic config authoring
    if (upper == "PADDLE_L1") upper = "P1";
    else if (upper == "PADDLE_L2") upper = "P2";
    else if (upper == "PADDLE_R1") upper = "P3";
    else if (upper == "PADDLE_R2") upper = "P4";
    else if (upper == "SAX_L") upper = "S1";
    else if (upper == "SAX_R") upper = "S2";
    else if (upper == "BACK" || upper == "SELECT") upper = "VIEW";
    else if (upper == "START") upper = "MENU";
    else if (upper == "GUIDE") upper = "HOME";
    else if (upper == "L3") upper = "LS";
    else if (upper == "R3") upper = "RS";

    for (size_t i = 0; i < kButtonNames.size(); ++i) {
        if (kButtonNames[i] == upper) {
            out = static_cast<Button>(i);
            return true;
        }
    }
    return false;
}

std::string_view transport_name(TransportKind t) {
    switch (t) {
        case TransportKind::None: return "disconnected";
        case TransportKind::Wired: return "wired";
        case TransportKind::Wireless: return "wireless";
        case TransportKind::DongleIdle: return "dongle_idle";
    }
    return "disconnected";
}

std::string_view charge_state_name(ChargeState c) {
    switch (c) {
        case ChargeState::Unknown: return "unknown";
        case ChargeState::Charging: return "charging";
        case ChargeState::Discharging: return "discharging";
        case ChargeState::Full: return "full";
    }
    return "unknown";
}

std::optional<RawControllerState> decode_gamepad_report(const uint8_t* data, size_t len) {
    if (!data || len < kGamepadReportLen || data[0] != kGamepadReportId) {
        return std::nullopt;
    }

    const uint8_t* p = data + 1;  // 15 bytes after Report ID 0x06
    RawControllerState st{};
    st.lx = read_s16_le(p + 0);
    st.ly = read_s16_le(p + 2);
    st.rx = read_s16_le(p + 4);
    st.ry = read_s16_le(p + 6);
    st.lt = static_cast<uint16_t>(read_bits_le(p, 64, 10));
    st.rt = static_cast<uint16_t>(read_bits_le(p, 74, 10));

    // D-pad hat (bits 84..87): 0=U, 1=UR, 2=R, 3=DR, 4=D, 5=DL, 6=L, 7=UL, >=8=center
    uint32_t hat = read_bits_le(p, 84, 4);
    switch (hat) {
        case 0: st.set(Button::DpadUp); break;
        case 1: st.set(Button::DpadUp); st.set(Button::DpadRight); break;
        case 2: st.set(Button::DpadRight); break;
        case 3: st.set(Button::DpadDown); st.set(Button::DpadRight); break;
        case 4: st.set(Button::DpadDown); break;
        case 5: st.set(Button::DpadDown); st.set(Button::DpadLeft); break;
        case 6: st.set(Button::DpadLeft); break;
        case 7: st.set(Button::DpadUp); st.set(Button::DpadLeft); break;
        default: break;
    }

    // 19 standard/HID buttons (bits 88..106)
    uint32_t btns = read_bits_le(p, 88, 19);
    constexpr std::array<std::pair<uint8_t, Button>, 17> kHidBtnMap = {{
        {0, Button::A},
        {1, Button::B},
        {2, Button::X},
        {3, Button::Y},
        {4, Button::LB},
        {5, Button::RB},
        {6, Button::View},
        {7, Button::Menu},
        {8, Button::LS},
        {9, Button::RS},
        {10, Button::Home},
        {11, Button::G1},
        {12, Button::G2},
        {13, Button::G3},
        {14, Button::G4},
        {15, Button::G5},
        {16, Button::Profile},
    }};
    for (auto [bit, btn] : kHidBtnMap) {
        if ((btns >> bit) & 1u) st.set(btn);
    }

    // 13 vendor bits (bits 107..119): paddles & SAX in hardware mode
    uint32_t vendor = read_bits_le(p, 107, 13);
    constexpr std::array<std::pair<uint8_t, Button>, 6> kVendorMap = {{
        {0, Button::P1},
        {1, Button::P2},
        {2, Button::P3},
        {3, Button::P4},
        {4, Button::S1},
        {5, Button::S2},
    }};
    for (auto [bit, btn] : kVendorMap) {
        if ((vendor >> bit) & 1u) st.set(btn);
    }

    return st;
}

std::optional<uint64_t> decode_bragi_key_event(const uint8_t* data, size_t len) {
    if (!data || len < 7 || data[0] != kBragiEventReportId || data[2] != kBragiKeyEventType) {
        return std::nullopt;
    }
    uint32_t raw_mask = read_u32_le(data + 3);
    uint64_t out = 0;
    constexpr std::array<std::pair<uint8_t, Button>, 12> kSoftMap = {{
        {18, Button::P1},
        {19, Button::P2},
        {20, Button::P3},
        {21, Button::P4},
        {22, Button::S1},
        {23, Button::S2},
        {26, Button::G1},
        {27, Button::G2},
        {28, Button::G3},
        {29, Button::G4},
        {30, Button::G5},
        {31, Button::Profile},
    }};
    for (auto [bit, btn] : kSoftMap) {
        if ((raw_mask >> bit) & 1u) out |= button_bit(btn);
    }
    return out;
}

RawControllerState HardwareDecopier::apply(const RawControllerState& raw) {
    const uint64_t now = raw.buttons;
    const uint64_t newly_pressed = now & ~prev_buttons_;

    constexpr uint64_t kExtraMask = button_bit(Button::P1) | button_bit(Button::P2) |
                                    button_bit(Button::P3) | button_bit(Button::P4) |
                                    button_bit(Button::S1) | button_bit(Button::S2);

    const uint64_t new_extras = newly_pressed & kExtraMask;
    const uint64_t new_normals = newly_pressed & ~kExtraMask;

    if (new_extras != 0) {
        for (size_t i = 0; i < kButtonCount; ++i) {
            if ((new_extras >> i) & 1u) {
                copied_masks_[i] = new_normals;
            }
        }
    }

    uint64_t hidden = 0;
    for (size_t i = 0; i < kButtonCount; ++i) {
        if (((now >> i) & 1u) == 0) {
            copied_masks_[i] = 0;
        } else {
            hidden |= copied_masks_[i];
        }
    }

    prev_buttons_ = now;
    RawControllerState out = raw;
    out.buttons = now & ~hidden;
    return out;
}

void HardwareDecopier::reset() {
    prev_buttons_ = 0;
    copied_masks_.fill(0);
}

}  // namespace grip
