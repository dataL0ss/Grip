#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$ROOT/build"

mkdir -p "$HOME/.local/bin" \
         "$HOME/.config/systemd/user" \
         "$HOME/.config/wireplumber/wireplumber.conf.d" \
         "$HOME/.local/share/applications" \
         "$HOME/.config/omarchy/plugins"

install -Dm755 "$BUILD/gripd" "$HOME/.local/bin/gripd"
install -Dm755 "$BUILD/gripctl" "$HOME/.local/bin/gripctl"
install -Dm755 "$BUILD/grip-app" "$HOME/.local/bin/grip-app"
install -Dm755 "$BUILD/grip-probe" "$HOME/.local/bin/grip-probe"
install -Dm755 "$ROOT/tools/fw-vm/grip-fw-vm" "$HOME/.local/bin/grip-fw-vm"

install -Dm644 "$ROOT/packaging/systemd/gripd.service" "$HOME/.config/systemd/user/gripd.service"
install -Dm644 "$ROOT/packaging/wireplumber/51-scuf-envision-audio.conf" "$HOME/.config/wireplumber/wireplumber.conf.d/51-scuf-envision-audio.conf"
awk -v bin="$HOME/.local/bin/grip-app" '
    $0 == "Exec=grip-app" { print "Exec=" (bin ~ / / ? "\"" bin "\"" : bin); next }
    { print }
' "$ROOT/packaging/desktop/org.omarchy.Grip.desktop" \
    > "$HOME/.local/share/applications/org.omarchy.Grip.desktop"
chmod 644 "$HOME/.local/share/applications/org.omarchy.Grip.desktop"

systemctl --user daemon-reload 2>/dev/null || true

rm -rf "$HOME/.config/omarchy/plugins/datal0ss.grip"
if [[ "${1:-}" == "--link" ]]; then
    ln -s "$ROOT/plugin/datal0ss.grip" "$HOME/.config/omarchy/plugins/datal0ss.grip"
else
    cp -a "$ROOT/plugin/datal0ss.grip" "$HOME/.config/omarchy/plugins/datal0ss.grip"
fi

echo "Installed Grip user binaries, systemd user service, WirePlumber rule, desktop entry, and Omarchy plugin."
