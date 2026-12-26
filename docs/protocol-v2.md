# SCUF Envision Pro V2 (Hall Effect) — Verified Wire Protocol Spec

Captured and verified against live hardware on Omarchy (`Linux 7.3.6-17-omarchy`):
- **Wired Controller**: `1b1c:3a05` (Corsair VID, SCUF Envision Pro V2)
- **Wired Charging-Only (Switch on Wireless)**: `1b1c:3a06` (no gamepad interface; ignored)
- **Slipstream Receiver V2 (Controller Linked)**: `1b1c:3a08` (FW `0.12.53`, child controller FW `0.28.133`)
- **Slipstream Receiver V2 (Controller Off / Sleeping)**: `1b1c:3a09` (single HID interface; no gamepad/audio)

## USB Interfaces (`1b1c:3a08` & `1b1c:3a05`)

1. **Interfaces 0–2 (USB Audio)**:
   - ALSA `Headset Playback Volume,index=1` (stereo, `0..32`): defaults to `16,16` (`-32 dB`). Unlock to `32,32` (`0 dB`) on connect.
   - ALSA `Headset Playback Volume` (index 0, mono, `0..13`) + `Headset Playback Switch`: hardware mic sidetone.
   - ALSA `Headset Capture Volume` (`0..36`) + `Headset Capture Switch`: headset microphone.
2. **Interface 3 (Gamepad + Rumble — Usage Page `0x01:0x05` & `0xFF58:0x01`)**:
   - **Input Report `0x06` (16 bytes total, bit offsets after byte 0 `0x06`)**:
     - `0..15`: `lx` (`int16_t` LE)
     - `16..31`: `ly` (`int16_t` LE)
     - `32..47`: `rx` (`int16_t` LE)
     - `48..63`: `ry` (`int16_t` LE)
     - `64..73`: `lt` (`uint10` LE, `0..1023`)
     - `74..83`: `rt` (`uint10` LE, `0..1023`)
     - `84..87`: D-Pad Hat (`0=U, 1=UR, 2=R, 3=DR, 4=D, 5=DL, 6=L, 7=UL, >=8=center`)
     - `88..106`: 19 buttons (`1=A, 2=B, 3=X, 4=Y, 5=LB, 6=RB, 7=VIEW, 8=MENU, 9=LS, 10=RS, 11=HOME, 12=G1, 13=G2, 14=G3, 15=G4, 16=G5, 17=PROFILE, 18=B18, 19=B19`)
     - `107..119`: 13 vendor bits (`bit 0=P1, 1=P2, 2=P3, 3=P4, 4=S1, 5=S2` in hardware mode)
   - **Output Report `0x09` (13 bytes total — Rumble)**:
     - `09 00 6a 09 00 03 00 00 <heavy:0-255> <light:0-255> 10 00 eb`
     - Repeat every 100 ms while active; always send `(0, 0)` on stop.
     - Disabled in hardware whenever Eco Mode (`prop 0x0b`) is `1`.
3. **Interface 4 (Corsair Bragi `0xFF42` + Consumer Control `0x0C:0x01`)**:
   - **Output Report `0x02` (64 bytes)**: `[0x02, link, cmd, data...]`
     - `link`: `0x08` (wired controller OR Slipstream dongle itself), `0x09` (wireless controller via dongle)
     - Commands: `0x01` SET_PROPERTY, `0x02` GET_PROPERTY, `0x06` WRITE_HANDLE, `0x0d` OPEN_HANDLE, `0x12` KEEPALIVE
   - **Input Report `0x01` (64 bytes)**: `[0x01, channel, cmd_echo, status, data...]` (`status == 0x00` OK, `0x09` refused in HW mode)
   - **Input Report `0x03` (64 bytes — Async Software-Mode Events)**:
     - When `pkt[0] == 0x03 && pkt[2] == 0x02`, `uint32_t LE` at `pkt[3..6]` carries extra buttons:
       - `18=P1, 19=P2, 20=P3, 21=P4, 22=S1, 23=S2, 26=G1, 27=G2, 28=G3, 29=G4, 30=G5, 31=PROFILE`
   - **Input Report `0x11` (2 bytes — Consumer Control)**: bit 0 Vol+, bit 1 Vol-, bit 2 Mute.
   - **Verified Safe Bragi Properties** (never probe `0x00`, which soft-reboots the V2 dongle):
     - `0x02`: Brightness (`uint16 LE`, `0..1000`)
     - `0x03`: Mode (`1` = Hardware, `2` = Software)
     - `0x0b`: Eco Mode (`0` = Off, `1` = On / disables rumble)
     - `0x0d`: Sleep Timer Enable (`0` / `1`)
     - `0x0e`: Sleep Timer Timeout (`uint32 LE` ms)
     - `0x0f`: Battery Level (`uint16 LE`, tenths of a percent, `0..1000`)
     - `0x10`: Battery Status (`1` = Charging, `2` = Discharging, `3` = Full)
     - `0x11` / `0x12`: Vendor ID / Product ID (`uint16 LE`)
     - `0x13`: Firmware Version (`byte[4].byte[5].byte[6]`)
     - `0x36`: Dongle Subdevice Bitmap (`bit 1` = child `0x09` linked)
   - **Direct RGB Control (Software Mode only)**:
     - Open handle: `[0x0d, 0x00, 0x01]` (status `0x00` or `0x03` already open)
     - Write 9 LEDs: `[0x06, 0x00, 27, 0, 0, 0, R0..R8, G0..G8, B0..B8]` (clamp each channel to `>= 1` because `0` leaves channel unchanged; use brightness or mode off for full dark)
