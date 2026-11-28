"""
RondaAI <-> Physical ESP-Mosaico Live Tap Sync Bridge
Reads live USB console/log stream from the ESP-Mosaico running `ronda_ai.irisfw`.
Every time the officer taps "Snap Evidence" on the physical 480x480 AMOLED screen,
this bridge immediately triggers a live capture on http://localhost:3000/api/device!
"""
import json
import re
import time
import urllib.request
import serial
import serial.tools.list_ports

RONDA_DEVICE_URL = "http://127.0.0.1:3000/api/device"
CATEGORIES = ["LICENCE", "SIGNBOARD", "HYGIENE"]
PITCHES = {"LICENCE": 4, "SIGNBOARD": 36, "HYGIENE": -38}
COMPASSES = {"LICENCE": 48, "SIGNBOARD": 184, "HYGIENE": 92}


def find_mosaico_console_port() -> str | None:
    ports = list(serial.tools.list_ports.comports())
    esp_ports = [p for p in ports if (p.vid == 0x303A) or ("303A" in (p.hwid or "").upper())]
    esp_ports.sort(key=lambda p: p.device)
    if esp_ports:
        return esp_ports[0].device  # MI_00 console (COM4)
    return None


def trigger_ronda_capture(count: int):
    cat = CATEGORIES[(count - 1) % len(CATEGORIES)]
    payload = json.dumps({
        "expected_category": cat,
        "preset_hint": cat,
        "pitch_deg": PITCHES[cat],
        "compass_deg": COMPASSES[cat],
        "gyro_rms": 0.11,
        "trigger_capture": True,
    }).encode("utf-8")
    req = urllib.request.Request(
        RONDA_DEVICE_URL,
        data=payload,
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=30) as resp:
        body = resp.read().decode("utf-8", errors="ignore")
        print(f"[RondaAI Sync] Physical OLED tap #{count} -> {cat} synced! HTTP {resp.status}: {body[:180]}", flush=True)


def main():
    print("[RondaAI Sync] Watching physical ESP-Mosaico for 'Snap Evidence' taps...", flush=True)
    while True:
        port = find_mosaico_console_port()
        if not port:
            time.sleep(1.5)
            continue
        try:
            print(f"[RondaAI Sync] Attached to ESP-Mosaico console on {port}", flush=True)
            with serial.Serial(port, 115200, timeout=1.0) as ser:
                while True:
                    raw = ser.readline()
                    if not raw:
                        continue
                    line = raw.decode("utf-8", errors="ignore").strip()
                    m = re.search(r"RONDA_SNAP\s+count=(\d+)", line)
                    if m:
                        count = int(m.group(1))
                        try:
                            trigger_ronda_capture(count)
                        except Exception as exc:
                            print(f"[RondaAI Sync] HTTP sync error: {exc}", flush=True)
        except Exception as exc:
            print(f"[RondaAI Sync] Serial reconnecting ({exc})...", flush=True)
            time.sleep(2.0)


if __name__ == "__main__":
    main()
