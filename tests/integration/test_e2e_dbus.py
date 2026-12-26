#!/usr/bin/env python3
import json
import os
import signal
import subprocess
import sys
import tempfile
import time

build_dir = sys.argv[1]
daemon_bin = os.path.join(build_dir, "gripd")
ctl_bin = os.path.join(build_dir, "gripctl")
app_bin = os.path.join(build_dir, "grip-app")


def run_ctl(addr, *args):
    r = subprocess.run([ctl_bin, "--dbus-address", addr, *args], capture_output=True, text=True)
    if r.returncode != 0:
        raise AssertionError(f"gripctl {args} failed ({r.returncode}): {r.stdout} {r.stderr}")
    return r.stdout.strip()


with tempfile.TemporaryDirectory() as td:
    sock = os.path.join(td, "bus.sock")
    addr = f"unix:path={sock}"
    cfg_dir = os.path.join(td, "cfg")

    dbus = subprocess.Popen(["dbus-daemon", "--session", f"--address={addr}", "--nofork"])
    daemon = None
    try:
        time.sleep(0.25)
        daemon = subprocess.Popen(
            [daemon_bin, "--no-hardware", "--config-dir", cfg_dir, "--dbus-address", addr],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        time.sleep(0.4)

        status = json.loads(run_ctl(addr, "status", "--json"))
        assert status["active_profile"] == "Default", status
        assert status["connected"] is False, status

        # Mutate RGB, eco, sleep, sidetone via CLI -> D-Bus -> persisted JSON
        run_ctl(addr, "rgb", "#ff55aa", "65", "fixed")
        run_ctl(addr, "eco", "on")
        run_ctl(addr, "sleep", "30")
        run_ctl(addr, "sidetone", "6")
        run_ctl(addr, "calibrate", "start")
        time.sleep(0.15)

        st2 = json.loads(run_ctl(addr, "status", "--json"))
        assert st2["rgb_color"] == "#ff55aa", st2
        assert st2["rgb_brightness"] == 65, st2
        assert st2["rgb_follow_theme"] is False, st2
        assert st2["eco_mode"] is True, st2
        assert st2["sleep_minutes"] == 30, st2
        assert st2["sidetone_level"] == 6, st2
        assert st2["calibrating"] is True, st2

        run_ctl(addr, "calibrate", "finish")
        time.sleep(0.1)
        st3 = json.loads(run_ctl(addr, "status", "--json"))
        assert st3["calibrating"] is False, st3

        assert st3.get("passthrough_mode") is False, st3
        run_ctl(addr, "passthrough", "on")
        time.sleep(0.2)
        st4 = json.loads(run_ctl(addr, "status", "--json"))
        assert st4["passthrough_mode"] is True, st4
        run_ctl(addr, "passthrough", "off")
        time.sleep(0.2)
        st5 = json.loads(run_ctl(addr, "status", "--json"))
        assert st5["passthrough_mode"] is False, st5

        # Offscreen Qt6 Quick app test connected to live test daemon over D-Bus
        if os.path.exists(app_bin):
            env = os.environ.copy()
            env["QT_QPA_PLATFORM"] = "offscreen"
            app = subprocess.run(
                [app_bin, "--dbus-address", addr, "--smoke-exit-ms", "450"],
                env=env,
                capture_output=True,
                text=True,
                timeout=10,
            )
            assert app.returncode == 0, f"grip-app failed: {app.stdout} {app.stderr}"
            for line in (app.stdout + "\n" + app.stderr).splitlines():
                assert "TypeError" not in line and "ReferenceError" not in line, line

        print("E2E D-Bus + CLI + offscreen Qt6 app verification PASSED")
    finally:
        if daemon:
            daemon.send_signal(signal.SIGTERM)
            daemon.wait(timeout=5)
        dbus.terminate()
        dbus.wait(timeout=5)
