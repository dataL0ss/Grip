#pragma once

#include <cstdint>
#include <string_view>

namespace grip {

// Cross-platform Win32 keyboard scan/virtual-key descriptor for a canonical Linux EV_KEY code.
struct WinKeyMapping {
    uint16_t scancode = 0;   // Set 1 hardware scancode (for SendInput KEYEVENTF_SCANCODE)
    uint16_t vk = 0;         // Win32 Virtual-Key fallback (media keys, etc.)
    bool extended = false;   // Requires KEYEVENTF_EXTENDEDKEY
};

// Converts a Linux KEY_* name (e.g. "KEY_SPACE", "KEY_LEFTCTRL", "F12", "KEY_MUTE")
// into its canonical Linux EV_KEY numeric code (identical across Linux and Windows).
// Returns -1 if unknown.
int key_code_from_name(std::string_view name);

// Maps a canonical EV_KEY numeric code to Win32 scancode / virtual-key info.
// Returns true if a valid Windows mapping exists.
bool win32_key_from_code(int evdev_code, WinKeyMapping& out);

}  // namespace grip
