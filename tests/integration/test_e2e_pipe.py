#!/usr/bin/env python3
"""Windows named-pipe round trip. Runs Grip.exe --no-hardware --headless."""

import json
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def status(ctl: Path) -> dict:
    run = subprocess.run([str(ctl), "status", "--json"], capture_output=True, text=True)
    if run.returncode != 0 or not run.stdout.strip():
        raise RuntimeError(run.stdout + run.stderr)
    return json.loads(run.stdout)


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: test_e2e_pipe.py <Grip.exe> <gripctl.exe>", file=sys.stderr)
        return 2
    app = Path(sys.argv[1])
    ctl = Path(sys.argv[2])
    if not app.exists() or not ctl.exists():
        print(f"missing binary: {app} {ctl}", file=sys.stderr)
        return 2

    with tempfile.TemporaryDirectory(prefix="grip-e2e-") as tmp:
        proc = subprocess.Popen([str(app), "--no-hardware", "--headless", "--config-dir", tmp])
        try:
            snapshot = None
            last_error = ""
            for _ in range(50):
                if proc.poll() is not None:
                    print(f"engine exited early ({proc.returncode})", file=sys.stderr)
                    return 1
                try:
                    snapshot = status(ctl)
                    break
                except Exception as exc:
                    last_error = str(exc)
                    time.sleep(0.2)
            if snapshot is None:
                print(f"pipe status failed:\n{last_error}", file=sys.stderr)
                return 1
            assert snapshot.get("passthrough_mode") is False, snapshot
            assert snapshot.get("connected") is False, snapshot

            profiles = subprocess.run([str(ctl), "profiles"], capture_output=True, text=True, check=True)
            assert "Default" in profiles.stdout.splitlines(), profiles.stdout

            subprocess.run([str(ctl), "passthrough", "on"], check=True)
            time.sleep(0.3)
            enabled = status(ctl)
            assert enabled.get("passthrough_mode") is True, enabled

            subprocess.run([str(ctl), "passthrough", "off"], check=True)
            time.sleep(0.3)
            disabled = status(ctl)
            assert disabled.get("passthrough_mode") is False, disabled
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=5)
    print("pipe e2e ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
