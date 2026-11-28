"""
RondaAI — ESP-Mosaico USB-C Serial / HTTP Companion Bridge
----------------------------------------------------------
Optional helper if your ESP-Mosaico (running mosaico-BotStation or ESP-IDF)
prints JSON sensor lines or saves JPEG snapshots locally over USB-C Serial.
Forwards telemetry & frames directly to Next.js `http://localhost:3000/api/device`.

Usage:
  python hardware/esp-mosaico/mosaico_bridge.py --server http://localhost:3000 --demo-heartbeat
"""

import argparse
import base64
import json
import pathlib
import time
import urllib.request


def post_json(url: str, payload: dict) -> dict:
    data = json.dumps(payload).encode("utf-8")
    req = urllib.request.Request(
        url,
        data=data,
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=10) as resp:
        return json.loads(resp.read().decode("utf-8"))


def push_jpeg_snapshot(
    server: str,
    jpeg_path: str | None,
    pitch_deg: float,
    compass_deg: float,
    gyro_rms: float,
    category: str | None = None,
) -> dict:
    payload: dict = {
        "pitch_deg": pitch_deg,
        "compass_deg": compass_deg,
        "gyro_rms": gyro_rms,
        "trigger_capture": True,
    }
    if category:
        payload["expected_category"] = category
    if jpeg_path:
        raw = pathlib.Path(jpeg_path).read_bytes()
        payload["image_base64"] = base64.b64encode(raw).decode("ascii")

    return post_json(f"{server.rstrip('/')}/api/device", payload)


def main() -> None:
    parser = argparse.ArgumentParser(description="RondaAI ESP-Mosaico Bridge")
    parser.add_argument("--server", default="http://localhost:3000")
    parser.add_argument("--snap", help="Optional path to JPEG file to upload immediately")
    parser.add_argument("--pitch", type=float, default=4.0)
    parser.add_argument("--compass", type=float, default=48.0)
    parser.add_argument("--gyro", type=float, default=0.12)
    parser.add_argument("--category", choices=["LICENCE", "SIGNBOARD", "HYGIENE"])
    parser.add_argument(
        "--demo-heartbeat",
        action="store_true",
        help="Poll /api/device every 1s to print live 480x480 AMOLED state",
    )
    args = parser.parse_args()

    if args.snap or args.category:
        result = push_jpeg_snapshot(
            args.server,
            args.snap,
            args.pitch,
            args.compass,
            args.gyro,
            args.category,
        )
        print("[RondaAI Snap Result]:", json.dumps(result, indent=2))
        return

    if args.demo_heartbeat:
        print(f"[RondaAI Bridge] Polling {args.server}/api/device (Ctrl+C to stop)...")
        while True:
            try:
                with urllib.request.urlopen(
                    f"{args.server.rstrip('/')}/api/device", timeout=5
                ) as r:
                    state = json.loads(r.read().decode("utf-8"))
                print(
                    f"HUD={state['hud_state']} | Banner='{state['banner']}' | "
                    f"Haptic={state['haptic']} | Checklist={state['checklist']}"
                )
            except Exception as exc:
                print("[Bridge Warning]:", exc)
            time.sleep(1.0)


if __name__ == "__main__":
    main()
