#include "common/keycodes.hpp"

#include <cctype>
#include <string>

namespace grip {

namespace {

struct KeyEntry {
    const char* name;
    int evdev;
    uint16_t scancode;
    uint16_t vk;
    bool extended;
};

// Canonical Linux input-event-codes.h EV_KEY values paired with Win32 Set-1 scancodes & VKs.
constexpr KeyEntry kKeyTable[] = {
    {"KEY_ESC", 1, 0x01, 0x1B, false},
    {"KEY_1", 2, 0x02, '1', false},
    {"KEY_2", 3, 0x03, '2', false},
    {"KEY_3", 4, 0x04, '3', false},
    {"KEY_4", 5, 0x05, '4', false},
    {"KEY_5", 6, 0x06, '5', false},
    {"KEY_6", 7, 0x07, '6', false},
    {"KEY_7", 8, 0x08, '7', false},
    {"KEY_8", 9, 0x09, '8', false},
    {"KEY_9", 10, 0x0A, '9', false},
    {"KEY_0", 11, 0x0B, '0', false},
    {"KEY_MINUS", 12, 0x0C, 0xBD, false},
    {"KEY_EQUAL", 13, 0x0D, 0xBB, false},
    {"KEY_BACKSPACE", 14, 0x0E, 0x08, false},
    {"KEY_TAB", 15, 0x0F, 0x09, false},
    {"KEY_Q", 16, 0x10, 'Q', false},
    {"KEY_W", 17, 0x11, 'W', false},
    {"KEY_E", 18, 0x12, 'E', false},
    {"KEY_R", 19, 0x13, 'R', false},
    {"KEY_T", 20, 0x14, 'T', false},
    {"KEY_Y", 21, 0x15, 'Y', false},
    {"KEY_U", 22, 0x16, 'U', false},
    {"KEY_I", 23, 0x17, 'I', false},
    {"KEY_O", 24, 0x18, 'O', false},
    {"KEY_P", 25, 0x19, 'P', false},
    {"KEY_LEFTBRACE", 26, 0x1A, 0xDB, false},
    {"KEY_RIGHTBRACE", 27, 0x1B, 0xDD, false},
    {"KEY_ENTER", 28, 0x1C, 0x0D, false},
    {"KEY_LEFTCTRL", 29, 0x1D, 0xA2, false},
    {"KEY_A", 30, 0x1E, 'A', false},
    {"KEY_S", 31, 0x1F, 'S', false},
    {"KEY_D", 32, 0x20, 'D', false},
    {"KEY_F", 33, 0x21, 'F', false},
    {"KEY_G", 34, 0x22, 'G', false},
    {"KEY_H", 35, 0x23, 'H', false},
    {"KEY_J", 36, 0x24, 'J', false},
    {"KEY_K", 37, 0x25, 'K', false},
    {"KEY_L", 38, 0x26, 'L', false},
    {"KEY_SEMICOLON", 39, 0x27, 0xBA, false},
    {"KEY_APOSTROPHE", 40, 0x28, 0xDE, false},
    {"KEY_GRAVE", 41, 0x29, 0xC0, false},
    {"KEY_LEFTSHIFT", 42, 0x2A, 0xA0, false},
    {"KEY_BACKSLASH", 43, 0x2B, 0xDC, false},
    {"KEY_Z", 44, 0x2C, 'Z', false},
    {"KEY_X", 45, 0x2D, 'X', false},
    {"KEY_C", 46, 0x2E, 'C', false},
    {"KEY_V", 47, 0x2F, 'V', false},
    {"KEY_B", 48, 0x30, 'B', false},
    {"KEY_N", 49, 0x31, 'N', false},
    {"KEY_M", 50, 0x32, 'M', false},
    {"KEY_COMMA", 51, 0x33, 0xBC, false},
    {"KEY_DOT", 52, 0x34, 0xBE, false},
    {"KEY_SLASH", 53, 0x35, 0xBF, false},
    {"KEY_RIGHTSHIFT", 54, 0x36, 0xA1, false},
    {"KEY_KPASTERISK", 55, 0x37, 0x6A, false},
    {"KEY_LEFTALT", 56, 0x38, 0xA4, false},
    {"KEY_SPACE", 57, 0x39, 0x20, false},
    {"KEY_CAPSLOCK", 58, 0x3A, 0x14, false},
    {"KEY_F1", 59, 0x3B, 0x70, false},
    {"KEY_F2", 60, 0x3C, 0x71, false},
    {"KEY_F3", 61, 0x3D, 0x72, false},
    {"KEY_F4", 62, 0x3E, 0x73, false},
    {"KEY_F5", 63, 0x3F, 0x74, false},
    {"KEY_F6", 64, 0x40, 0x75, false},
    {"KEY_F7", 65, 0x41, 0x76, false},
    {"KEY_F8", 66, 0x42, 0x77, false},
    {"KEY_F9", 67, 0x43, 0x78, false},
    {"KEY_F10", 68, 0x44, 0x79, false},
    {"KEY_NUMLOCK", 69, 0x45, 0x90, true},
    {"KEY_SCROLLLOCK", 70, 0x46, 0x91, false},
    {"KEY_KP7", 71, 0x47, 0x67, false},
    {"KEY_KP8", 72, 0x48, 0x68, false},
    {"KEY_KP9", 73, 0x49, 0x69, false},
    {"KEY_KPMINUS", 74, 0x4A, 0x6D, false},
    {"KEY_KP4", 75, 0x4B, 0x64, false},
    {"KEY_KP5", 76, 0x4C, 0x65, false},
    {"KEY_KP6", 77, 0x4D, 0x66, false},
    {"KEY_KPPLUS", 78, 0x4E, 0x6B, false},
    {"KEY_KP1", 79, 0x4F, 0x61, false},
    {"KEY_KP2", 80, 0x50, 0x62, false},
    {"KEY_KP3", 81, 0x51, 0x63, false},
    {"KEY_KP0", 82, 0x52, 0x60, false},
    {"KEY_KPDOT", 83, 0x53, 0x6E, false},
    {"KEY_F11", 87, 0x57, 0x7A, false},
    {"KEY_F12", 88, 0x58, 0x7B, false},
    {"KEY_KPENTER", 96, 0x1C, 0x0D, true},
    {"KEY_RIGHTCTRL", 97, 0x1D, 0xA3, true},
    {"KEY_KPSLASH", 98, 0x35, 0x6F, true},
    {"KEY_SYSRQ", 99, 0x37, 0x2C, true},
    {"KEY_PRINT", 210, 0x37, 0x2C, true},
    {"KEY_RIGHTALT", 100, 0x38, 0xA5, true},
    {"KEY_HOME", 102, 0x47, 0x24, true},
    {"KEY_UP", 103, 0x48, 0x26, true},
    {"KEY_PAGEUP", 104, 0x49, 0x21, true},
    {"KEY_LEFT", 105, 0x4B, 0x25, true},
    {"KEY_RIGHT", 106, 0x4D, 0x27, true},
    {"KEY_END", 107, 0x4F, 0x23, true},
    {"KEY_DOWN", 108, 0x50, 0x28, true},
    {"KEY_PAGEDOWN", 109, 0x51, 0x22, true},
    {"KEY_INSERT", 110, 0x52, 0x2D, true},
    {"KEY_DELETE", 111, 0x53, 0x2E, true},
    {"KEY_MUTE", 113, 0x00, 0xAD, true},
    {"KEY_VOLUMEDOWN", 114, 0x00, 0xAE, true},
    {"KEY_VOLUMEUP", 115, 0x00, 0xAF, true},
    {"KEY_PAUSE", 119, 0x45, 0x13, false},
    {"KEY_LEFTMETA", 125, 0x5B, 0x5B, true},
    {"KEY_RIGHTMETA", 126, 0x5C, 0x5C, true},
    {"KEY_COMPOSE", 127, 0x5D, 0x5D, true},
    {"KEY_NEXTSONG", 163, 0x00, 0xB0, true},
    {"KEY_PLAYPAUSE", 164, 0x00, 0xB3, true},
    {"KEY_PREVIOUSSONG", 165, 0x00, 0xB1, true},
    {"KEY_STOPCD", 166, 0x00, 0xB2, true},
    {"KEY_F13", 183, 0x64, 0x7C, false},
    {"KEY_F14", 184, 0x65, 0x7D, false},
    {"KEY_F15", 185, 0x66, 0x7E, false},
    {"KEY_F16", 186, 0x67, 0x7F, false},
    {"KEY_F17", 187, 0x68, 0x80, false},
    {"KEY_F18", 188, 0x69, 0x81, false},
    {"KEY_F19", 189, 0x6A, 0x82, false},
    {"KEY_F20", 190, 0x6B, 0x83, false},
    {"KEY_F21", 191, 0x6C, 0x84, false},
    {"KEY_F22", 192, 0x6D, 0x85, false},
    {"KEY_F23", 193, 0x6E, 0x86, false},
    {"KEY_F24", 194, 0x76, 0x87, false},
};

}  // namespace

int key_code_from_name(std::string_view name) {
    std::string upper;
    upper.reserve(name.size() + 4);
    for (char c : name) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            upper.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (upper.empty()) return -1;
    if (upper.rfind("KEY_", 0) != 0 && upper.rfind("BTN_", 0) != 0) {
        upper = "KEY_" + upper;
    }
    for (const auto& entry : kKeyTable) {
        if (upper == entry.name) return entry.evdev;
    }
    return -1;
}

bool win32_key_from_code(int evdev_code, WinKeyMapping& out) {
    for (const auto& entry : kKeyTable) {
        if (entry.evdev == evdev_code) {
            out.scancode = entry.scancode;
            out.vk = entry.vk;
            out.extended = entry.extended;
            return true;
        }
    }
    return false;
}

}  // namespace grip
