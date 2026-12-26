# Safe Firmware Updates & Dongle Pairing (`grip-fw-vm`)

Because Corsair does not publish SCUF Envision Pro V2 (`1b1c:3a05`) or Slipstream Receiver V2 (`1b1c:3a08`) firmware to LVFS (`fwupd`) or its WebHID updater, the safest zero-brick-risk way to update firmware or re-pair a dongle on Omarchy is an on-demand **QEMU/KVM Windows VM** with **physical USB port passthrough**.

## Why Physical Port (`hostbus`/`hostport`) Passthrough Matters

During firmware flashing or Slipstream pairing, both the dongle and controller reboot and re-enumerate under different USB Product IDs (`3a08 ↔ 3a09 ↔ bootloader`, `3a05 ↔ 3a06 ↔ bootloader`). `grip-fw-vm` passes the **physical USB port** (`hostbus`, `hostport`) rather than a single PID, so the Windows VM never loses the device mid-flash.

It also:
- Runs **100% rootless** via `70-grip.rules` (`SUBSYSTEM=="usb", ATTR{idVendor}=="1b1c", TAG+="uaccess"`).
- Automatically pauses `gripd.service` before starting QEMU and automatically restarts `gripd.service` when the VM exits.
- Uses zero background daemons (`libvirtd` is not needed) and thin-provisioned qcow2 storage.

## One-Time Setup

1. Initialize the VM disk and UEFI/TPM state:
   ```bash
   grip-fw-vm init
   ```
2. Download an official **Windows 11 x64 ISO** from Microsoft (`https://www.microsoft.com/software-download/windows11`).
3. Boot the installer once:
   ```bash
   grip-fw-vm run --iso ~/Downloads/Win11_English_x64.iso
   ```
   - Uses standard SATA (`ahci`) + Intel `e1000e` networking, so Windows 11 installs and connects to the internet with **zero** extra VirtIO drivers.
   - Install **CORSAIR iCUE v5** inside the VM solely for firmware updates & dongle pairing, then shut Windows down.

## Updating Dongle & Controller Firmware

1. Plug in **both**:
   - The **Slipstream Wireless Receiver V2** (`1b1c:3a08` / `3a09`), and
   - The **SCUF Envision Pro V2** over USB-C with the back switch set to **Wired / USB** (`1b1c:3a05`).
2. Verify both ports are detected rootless:
   ```bash
   grip-fw-vm ports
   ```
3. Launch the VM (add `--capture` if you want to record a `usbmon` `.pcap` of the official update traffic in `~/.local/state/grip/captures/`):
   ```bash
   grip-fw-vm run
   ```
4. Inside Windows iCUE:
   - Open **Device Settings** for the Slipstream Receiver and Controller → **Check for Updates**.
   - If you ever need to re-pair a dongle: Receiver → **Connections** → **USB Wireless Receiver Pairing** → **Pair**.
   - Shut down Windows cleanly.
5. `gripd.service` automatically resumes on Omarchy—confirm updated versions with:
   ```bash
   gripctl status
   ```
