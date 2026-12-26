# Grip

Native, zero-bloat Omarchy Linux stack for the **SCUF Envision Pro V2 (Hall Effect)** controller (`1b1c:3a05` wired) and **Slipstream Wireless USB Receiver V2** (`1b1c:3a08` active / `1b1c:3a09` idle).

## Components

- **`gripd`** — Lightweight (~1–2 MB RSS) rootless C++20 `systemd --user` daemon:
  - Seamless wired (`1b1c:3a05`) ↔ Slipstream wireless (`1b1c:3a08`/`3a09`) hotplug
  - Clean virtual Xbox 360 gamepad (`/dev/uinput`) with `FF_RUMBLE` force feedback + broken raw kernel pad hidden via udev
  - Full remapping for `P1–P4`, `S1–S2`, `G1–G5`, `Profile`, Base + Shift layers, Sniper sensitivity scaling, keyboard/media combos, and macros
  - Hall Effect stick calibration, radial/axial deadzones, 6-point response curves (`Linear`, `Dynamic`, `Precision`, `Aggressive`, `Custom`), and trigger hair-trigger snap
  - Corsair Bragi Software Mode control: 9-LED RGB lightbar (with live Omarchy theme accent sync), Eco Mode, Sleep Timer, battery & charging telemetry, and read-only Controller & Dongle firmware versions
  - Hyprland `.socket2.sock` automatic per-game profile switching (zero polling)
  - Automatic 3.5mm headset ALSA volume unlock (`16,16` → `32,32` / 0 dB), hardware ALSA mic sidetone (`0–13`), and PipeWire audio/mic mute controls
- **`gripctl`** — Scriptable CLI over session D-Bus (`org.omarchy.Grip`)
- **`grip-app`** — Native C++20 + Qt6 Quick desktop configurator and 60Hz live Hall Effect tester following Omarchy's active theme live
- **`datal0ss.grip`** — Omarchy Quickshell bar widget & popup card (`~/.config/omarchy/plugins/datal0ss.grip`)
- **`grip-fw-vm`** — Zero-brick-risk on-demand QEMU/KVM Windows USB-passthrough helper (`docs/firmware-vm.md`) for official dongle/controller firmware updates and Slipstream re-pairing (with optional `usbmon` capture)

## Dependencies (Arch / Omarchy)

```bash
sudo pacman -S --needed cmake base-devel pkgconf hidapi sdbus-c++ nlohmann-json qt6-base qt6-declarative qt6-svg gtest
```

## Build, Test & Install

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j
ctest --test-dir build --output-on-failure

# User binaries, systemd user unit, WirePlumber rule, desktop entry, bar plugin
./packaging/install.sh

# One-time system udev rules (rootless uaccess + hide broken raw pad + disable USB autosuspend)
sudo install -Dm644 packaging/udev/70-grip.rules /etc/udev/rules.d/70-grip.rules
sudo install -Dm644 packaging/udev/71-grip-hide.rules /etc/udev/rules.d/71-grip-hide.rules
sudo udevadm control --reload-rules && sudo udevadm trigger

systemctl --user daemon-reload
systemctl --user enable --now gripd.service
```

## Credits & Acknowledgments

Built by **dataL0ss**. Grip stands on the shoulders of these open-source projects:

- **[Omarchy](https://omarchy.org)**, **[Hyprland](https://hyprland.org)**, and **[Quickshell](https://quickshell.outfoxxed.me)** — desktop shell, compositor, and bar plugin platform
- **[Qt 6](https://www.qt.io)** — Qt Quick / QML desktop interface
- **[hidapi](https://github.com/libusb/hidapi)**, **[sdbus-c++](https://github.com/Kistler-Group/sdbus-cpp)**, **[nlohmann/json](https://github.com/nlohmann/json)**, and **[GoogleTest](https://github.com/google/googletest)** — C++20 HID, D-Bus, JSON, and test libraries
- **[Nefarius ViGEmClient](https://github.com/nefarius/ViGEmClient)** — virtual Xbox 360 gamepad interface for the Windows 11 port

## License & Disclaimer

Released under the [MIT License](LICENSE).

Grip is an independent, unofficial open-source project and is not affiliated with or endorsed by Corsair Memory, Inc., SCUF Gaming, or Microsoft Corporation. "SCUF", "Envision", "Corsair", "Slipstream", and "iCUE" are trademarks of Corsair Memory, Inc.; "Xbox" is a trademark of Microsoft Corporation. All product names are used strictly to identify hardware compatibility.
