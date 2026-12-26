#include "daemon/uinput_output.hpp"

#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <array>
#include <cstring>

namespace grip {

namespace {

constexpr std::array<std::pair<uint32_t, uint16_t>, 11> kXboxEvdevBtns = {{
    {1u << 0, BTN_SOUTH},   // A
    {1u << 1, BTN_EAST},    // B
    {1u << 2, BTN_NORTH},   // X
    {1u << 3, BTN_WEST},    // Y
    {1u << 4, BTN_TL},      // LB
    {1u << 5, BTN_TR},      // RB
    {1u << 6, BTN_SELECT},  // View
    {1u << 7, BTN_START},   // Menu
    {1u << 8, BTN_MODE},    // Home
    {1u << 9, BTN_THUMBL},  // LS
    {1u << 10, BTN_THUMBR}, // RS
}};

void setup_abs(int fd, uint16_t code, int32_t min_v, int32_t max_v, int32_t fuzz, int32_t flat) {
    ::ioctl(fd, UI_SET_ABSBIT, code);
    uinput_abs_setup abs{};
    abs.code = code;
    abs.absinfo.minimum = min_v;
    abs.absinfo.maximum = max_v;
    abs.absinfo.fuzz = fuzz;
    abs.absinfo.flat = flat;
    ::ioctl(fd, UI_ABS_SETUP, &abs);
}

}  // namespace

VirtualXboxPad::~VirtualXboxPad() {
    destroy();
}

bool VirtualXboxPad::create() {
    destroy();
    fd_ = ::open("/dev/uinput", O_RDWR | O_NONBLOCK);
    if (fd_ < 0) return false;

    ::ioctl(fd_, UI_SET_EVBIT, EV_KEY);
    ::ioctl(fd_, UI_SET_EVBIT, EV_ABS);
    ::ioctl(fd_, UI_SET_EVBIT, EV_FF);
    ::ioctl(fd_, UI_SET_FFBIT, FF_RUMBLE);

    for (auto [_, code] : kXboxEvdevBtns) {
        ::ioctl(fd_, UI_SET_KEYBIT, code);
    }

    setup_abs(fd_, ABS_X, -32768, 32767, 16, 0);
    setup_abs(fd_, ABS_Y, -32768, 32767, 16, 0);
    setup_abs(fd_, ABS_RX, -32768, 32767, 16, 0);
    setup_abs(fd_, ABS_RY, -32768, 32767, 16, 0);
    setup_abs(fd_, ABS_Z, 0, 255, 0, 0);
    setup_abs(fd_, ABS_RZ, 0, 255, 0, 0);
    setup_abs(fd_, ABS_HAT0X, -1, 1, 0, 0);
    setup_abs(fd_, ABS_HAT0Y, -1, 1, 0, 0);

    uinput_setup setup{};
    std::strncpy(setup.name, "Grip Virtual Xbox 360 Controller", UINPUT_MAX_NAME_SIZE - 1);
    setup.id.bustype = BUS_USB;
    setup.id.vendor = 0x045e;   // Microsoft Xbox 360 Controller — universal SDL/Steam/Proton support
    setup.id.product = 0x028e;
    setup.id.version = 0x0114;
    setup.ff_effects_max = 16;

    if (::ioctl(fd_, UI_DEV_SETUP, &setup) < 0 || ::ioctl(fd_, UI_DEV_CREATE) < 0) {
        ::close(fd_);
        fd_ = -1;
        return false;
    }
    has_last_ = false;
    last_ = {};
    return true;
}

void VirtualXboxPad::destroy() {
    if (fd_ >= 0) {
        ::ioctl(fd_, UI_DEV_DESTROY);
        ::close(fd_);
        fd_ = -1;
    }
    has_last_ = false;
}

void VirtualXboxPad::write_event(uint16_t type, uint16_t code, int32_t value) {
    input_event ev{};
    ev.type = type;
    ev.code = code;
    ev.value = value;
    [[maybe_unused]] ssize_t ignored = ::write(fd_, &ev, sizeof(ev));
}

void VirtualXboxPad::emit_state(const VirtualGamepadState& s) {
    if (fd_ < 0) return;
    bool changed = false;

    auto emit_abs = [&](uint16_t code, int32_t cur, int32_t prev) {
        if (!has_last_ || cur != prev) {
            write_event(EV_ABS, code, cur);
            changed = true;
        }
    };

    emit_abs(ABS_X, s.lx, last_.lx);
    emit_abs(ABS_Y, s.ly, last_.ly);
    emit_abs(ABS_RX, s.rx, last_.rx);
    emit_abs(ABS_RY, s.ry, last_.ry);
    emit_abs(ABS_Z, s.lt, last_.lt);
    emit_abs(ABS_RZ, s.rt, last_.rt);
    emit_abs(ABS_HAT0X, s.hat_x, last_.hat_x);
    emit_abs(ABS_HAT0Y, s.hat_y, last_.hat_y);

    for (auto [mask, code] : kXboxEvdevBtns) {
        int cur = (s.xbox_buttons & mask) ? 1 : 0;
        int prev = (last_.xbox_buttons & mask) ? 1 : 0;
        if (!has_last_ || cur != prev) {
            write_event(EV_KEY, code, cur);
            changed = true;
        }
    }

    if (changed) {
        write_event(EV_SYN, SYN_REPORT, 0);
        last_ = s;
        has_last_ = true;
    }
}

void VirtualXboxPad::handle_ff_events(RumbleMixer& mixer) {
    if (fd_ < 0) return;
    input_event ev{};
    while (::read(fd_, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
        if (ev.type == EV_UINPUT) {
            if (ev.code == UI_FF_UPLOAD) {
                uinput_ff_upload upload{};
                upload.request_id = static_cast<uint32_t>(ev.value);
                if (::ioctl(fd_, UI_BEGIN_FF_UPLOAD, &upload) == 0) {
                    if (upload.effect.type == FF_RUMBLE) {
                        RumbleEffect eff;
                        eff.strong = upload.effect.u.rumble.strong_magnitude;
                        eff.weak = upload.effect.u.rumble.weak_magnitude;
                        eff.length_ms = upload.effect.replay.length;
                        mixer.upload(upload.effect.id, eff);
                    }
                    upload.retval = 0;
                    ::ioctl(fd_, UI_END_FF_UPLOAD, &upload);
                }
            } else if (ev.code == UI_FF_ERASE) {
                uinput_ff_erase erase{};
                erase.request_id = static_cast<uint32_t>(ev.value);
                if (::ioctl(fd_, UI_BEGIN_FF_ERASE, &erase) == 0) {
                    mixer.erase(static_cast<int>(erase.effect_id));
                    erase.retval = 0;
                    ::ioctl(fd_, UI_END_FF_ERASE, &erase);
                }
            }
        } else if (ev.type == EV_FF) {
            mixer.play(ev.code, ev.value);
        }
    }
}

VirtualKeyboard::~VirtualKeyboard() {
    destroy();
}

bool VirtualKeyboard::create() {
    destroy();
    fd_ = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd_ < 0) return false;

    ::ioctl(fd_, UI_SET_EVBIT, EV_KEY);
    // Register standard keyboard + media keys (1..255 + key ranges up to KEY_MICMUTE)
    for (int k = 1; k <= 255; ++k) {
        ::ioctl(fd_, UI_SET_KEYBIT, k);
    }

    uinput_setup setup{};
    std::strncpy(setup.name, "Grip Virtual Keyboard", UINPUT_MAX_NAME_SIZE - 1);
    setup.id.bustype = BUS_USB;
    setup.id.vendor = 0x1b1c;
    setup.id.product = 0xfeed;
    setup.id.version = 0x0001;

    if (::ioctl(fd_, UI_DEV_SETUP, &setup) < 0 || ::ioctl(fd_, UI_DEV_CREATE) < 0) {
        ::close(fd_);
        fd_ = -1;
        return false;
    }
    held_.clear();
    return true;
}

void VirtualKeyboard::destroy() {
    if (fd_ >= 0) {
        release_all();
        ::ioctl(fd_, UI_DEV_DESTROY);
        ::close(fd_);
        fd_ = -1;
    }
}

void VirtualKeyboard::write_event(uint16_t type, uint16_t code, int32_t value) {
    input_event ev{};
    ev.type = type;
    ev.code = code;
    ev.value = value;
    [[maybe_unused]] ssize_t ignored = ::write(fd_, &ev, sizeof(ev));
}

void VirtualKeyboard::set_held_keys(const std::set<int>& keys) {
    if (fd_ < 0 || keys == held_) return;
    bool changed = false;
    for (int k : held_) {
        if (keys.find(k) == keys.end()) {
            write_event(EV_KEY, static_cast<uint16_t>(k), 0);
            changed = true;
        }
    }
    for (int k : keys) {
        if (held_.find(k) == held_.end()) {
            write_event(EV_KEY, static_cast<uint16_t>(k), 1);
            changed = true;
        }
    }
    if (changed) {
        write_event(EV_SYN, SYN_REPORT, 0);
        held_ = keys;
    }
}

void VirtualKeyboard::release_all() {
    set_held_keys({});
}

}  // namespace grip
