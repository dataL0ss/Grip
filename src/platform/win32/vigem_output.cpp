#include "platform/win32/vigem_output.hpp"

#ifdef _WIN32

#include "common/analog_math.hpp"
#include "common/keycodes.hpp"

#include <algorithm>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>

#include <ViGEm/Client.h>

namespace grip {
namespace {

constexpr DWORD kHidHideType = 32769;
constexpr DWORD kIoctlGetWhitelist = CTL_CODE(kHidHideType, 2048, METHOD_BUFFERED, FILE_READ_DATA);
constexpr DWORD kIoctlSetWhitelist = CTL_CODE(kHidHideType, 2049, METHOD_BUFFERED, FILE_READ_DATA);
constexpr DWORD kIoctlAddSession = CTL_CODE(kHidHideType, 2056, METHOD_BUFFERED, FILE_READ_DATA);
constexpr DWORD kIoctlClearSession = CTL_CODE(kHidHideType, 2057, METHOD_BUFFERED, FILE_READ_DATA);

VOID CALLBACK on_x360_notify(PVIGEM_CLIENT, PVIGEM_TARGET, UCHAR large, UCHAR small, UCHAR, LPVOID user) {
    auto* fn = static_cast<std::function<void(uint8_t, uint8_t)>*>(user);
    if (fn && *fn) (*fn)(large, small);
}

USHORT x360_buttons(const VirtualGamepadState& state) {
    USHORT w = 0;
    if (state.hat_y < 0) w |= XUSB_GAMEPAD_DPAD_UP;
    if (state.hat_y > 0) w |= XUSB_GAMEPAD_DPAD_DOWN;
    if (state.hat_x < 0) w |= XUSB_GAMEPAD_DPAD_LEFT;
    if (state.hat_x > 0) w |= XUSB_GAMEPAD_DPAD_RIGHT;
    if (state.xbox_buttons & (1u << 0)) w |= XUSB_GAMEPAD_A;
    if (state.xbox_buttons & (1u << 1)) w |= XUSB_GAMEPAD_B;
    if (state.xbox_buttons & (1u << 2)) w |= XUSB_GAMEPAD_X;
    if (state.xbox_buttons & (1u << 3)) w |= XUSB_GAMEPAD_Y;
    if (state.xbox_buttons & (1u << 4)) w |= XUSB_GAMEPAD_LEFT_SHOULDER;
    if (state.xbox_buttons & (1u << 5)) w |= XUSB_GAMEPAD_RIGHT_SHOULDER;
    if (state.xbox_buttons & (1u << 6)) w |= XUSB_GAMEPAD_BACK;
    if (state.xbox_buttons & (1u << 7)) w |= XUSB_GAMEPAD_START;
    if (state.xbox_buttons & (1u << 8)) w |= XUSB_GAMEPAD_GUIDE;
    if (state.xbox_buttons & (1u << 9)) w |= XUSB_GAMEPAD_LEFT_THUMB;
    if (state.xbox_buttons & (1u << 10)) w |= XUSB_GAMEPAD_RIGHT_THUMB;
    return w;
}

std::wstring dos_device_path(const std::wstring& path) {
    if (path.size() < 3 || path[1] != L':') return path;
    wchar_t drive[3] = {path[0], L':', L'\0'};
    wchar_t device[512] = {};
    if (QueryDosDeviceW(drive, device, 512) == 0) return path;
    return std::wstring(device) + path.substr(2);
}

std::vector<wchar_t> multi_sz(const std::vector<std::wstring>& items) {
    std::vector<wchar_t> out;
    for (const auto& item : items) {
        out.insert(out.end(), item.begin(), item.end());
        out.push_back(L'\0');
    }
    out.push_back(L'\0');
    return out;
}

HANDLE open_hidhide() {
    return CreateFileW(L"\\\\.\\HidHide", GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
}

}  // namespace

VigemXboxPad::~VigemXboxPad() { destroy(); }

bool VigemXboxPad::create(std::function<void(uint8_t, uint8_t)> on_rumble) {
    destroy();
    on_rumble_ = std::move(on_rumble);
    PVIGEM_CLIENT client = vigem_alloc();
    if (!client) return false;
    if (!VIGEM_SUCCESS(vigem_connect(client))) {
        vigem_free(client);
        return false;
    }
    PVIGEM_TARGET target = vigem_target_x360_alloc();
    if (!target || !VIGEM_SUCCESS(vigem_target_add(client, target))) {
        if (target) vigem_target_free(target);
        vigem_disconnect(client);
        vigem_free(client);
        return false;
    }
    vigem_target_x360_register_notification(client, target, on_x360_notify, &on_rumble_);
    client_ = client;
    target_ = target;
    ready_ = true;
    return true;
}

void VigemXboxPad::destroy() {
    auto* client = static_cast<PVIGEM_CLIENT>(client_);
    auto* target = static_cast<PVIGEM_TARGET>(target_);
    if (client && target) {
        vigem_target_x360_unregister_notification(client, target);
        vigem_target_remove(client, target);
    }
    if (target) vigem_target_free(target);
    if (client) {
        vigem_disconnect(client);
        vigem_free(client);
    }
    client_ = nullptr;
    target_ = nullptr;
    ready_ = false;
    on_rumble_ = nullptr;
}

void VigemXboxPad::emit_state(const VirtualGamepadState& state) {
    if (!ready_) return;
    XUSB_REPORT report;
    XUSB_REPORT_INIT(&report);
    report.wButtons = x360_buttons(state);
    report.bLeftTrigger = state.lt;
    report.bRightTrigger = state.rt;
    report.sThumbLX = state.lx;
    report.sThumbLY = xinput_thumb_y_from_hid(state.ly);
    report.sThumbRX = state.rx;
    report.sThumbRY = xinput_thumb_y_from_hid(state.ry);
    vigem_target_x360_update(static_cast<PVIGEM_CLIENT>(client_), static_cast<PVIGEM_TARGET>(target_), report);
}

void WinVirtualKeyboard::send_key(int evdev_code, bool down) {
    WinKeyMapping map{};
    if (!win32_key_from_code(evdev_code, map)) return;
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    if (map.scancode != 0) {
        input.ki.wScan = map.scancode;
        input.ki.dwFlags = KEYEVENTF_SCANCODE;
        if (map.extended) input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        if (!down) input.ki.dwFlags |= KEYEVENTF_KEYUP;
    } else {
        input.ki.wVk = map.vk;
        if (!down) input.ki.dwFlags = KEYEVENTF_KEYUP;
    }
    SendInput(1, &input, sizeof(input));
}

void WinVirtualKeyboard::set_held_keys(const std::set<int>& keys) {
    for (int code : held_) {
        if (!keys.contains(code)) send_key(code, false);
    }
    for (int code : keys) {
        if (!held_.contains(code)) send_key(code, true);
    }
    held_ = keys;
}

void WinVirtualKeyboard::release_all() {
    for (int code : held_) send_key(code, false);
    held_.clear();
}

bool vigem_bus_present() {
    PVIGEM_CLIENT client = vigem_alloc();
    if (!client) return false;
    const bool ok = VIGEM_SUCCESS(vigem_connect(client));
    if (ok) vigem_disconnect(client);
    vigem_free(client);
    return ok;
}

bool hidhide_driver_present() {
    HANDLE handle = open_hidhide();
    if (handle == INVALID_HANDLE_VALUE) return false;
    CloseHandle(handle);
    return true;
}

bool hidhide_cloak_gamepad(const std::string& instance_id) {
    if (instance_id.empty()) return false;
    HANDLE handle = open_hidhide();
    if (handle == INVALID_HANDLE_VALUE) return false;

    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::wstring dos = dos_device_path(exe);

    std::vector<wchar_t> current(32 * 1024);
    DWORD got = 0;
    const BOOL listed = DeviceIoControl(handle, kIoctlGetWhitelist, nullptr, 0, current.data(),
                                        static_cast<DWORD>(current.size() * sizeof(wchar_t)), &got, nullptr);
    DWORD returned = 0;
    if (listed) {
        std::vector<std::wstring> allow{dos};
        const wchar_t* cursor = current.data();
        const wchar_t* end = current.data() + current.size();
        while (cursor < end && *cursor) {
            allow.emplace_back(cursor);
            cursor += wcslen(cursor) + 1;
        }
        std::sort(allow.begin(), allow.end());
        allow.erase(std::unique(allow.begin(), allow.end()), allow.end());
        auto whitelist = multi_sz(allow);
        DeviceIoControl(handle, kIoctlSetWhitelist, whitelist.data(),
                        static_cast<DWORD>(whitelist.size() * sizeof(wchar_t)), nullptr, 0, &returned, nullptr);
    }

    const int chars = MultiByteToWideChar(CP_UTF8, 0, instance_id.c_str(), -1, nullptr, 0);
    std::wstring instance(static_cast<size_t>(std::max(chars, 1)), L'\0');
    if (chars > 0) MultiByteToWideChar(CP_UTF8, 0, instance_id.c_str(), -1, instance.data(), chars);
    if (!instance.empty() && instance.back() == L'\0') instance.pop_back();
    auto session = multi_sz({instance});
    const BOOL ok = DeviceIoControl(handle, kIoctlAddSession, session.data(),
                                    static_cast<DWORD>(session.size() * sizeof(wchar_t)), nullptr, 0, &returned,
                                    nullptr);
    CloseHandle(handle);
    return ok == TRUE;
}

void hidhide_clear_session() {
    HANDLE handle = open_hidhide();
    if (handle == INVALID_HANDLE_VALUE) return;
    DWORD returned = 0;
    DeviceIoControl(handle, kIoctlClearSession, nullptr, 0, nullptr, 0, &returned, nullptr);
    CloseHandle(handle);
}

}  // namespace grip

#endif
