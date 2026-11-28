"""
RondaAI <-> ESP-Mosaico Live USB Camera Bridge (via ESP-Iris Gateway)
Watches nand/photos/ on the connected ESP-Mosaico over USB Highspeed.
The instant the officer snaps a photo on the ESP-Mosaico's built-in camera app,
this bridge pulls the real JPEG bytes off the board and POSTs them to RondaAI
(/api/device) for live 9Router Gemini 3.8 Flash Vision inspection!
"""
import json
import sys
import time
import urllib.parse
import urllib.request

IRIS_BASE = "http://127.0.0.1:8443"
RONDA_DEVICE_URL = "http://127.0.0.1:3000/api/device"
POLL_INTERVAL_SEC = 1.5


def get_json(url: str):
    with urllib.request.urlopen(url, timeout=10) as resp:
        return json.loads(resp.read().decode("utf-8"))


def get_bytes(url: str) -> bytes:
    with urllib.request.urlopen(url, timeout=20) as resp:
        return resp.read()


def find_device_id() -> str | None:
    try:
        data = get_json(f"{IRIS_BASE}/v2/devices")
        for d in data.get("devices", []):
            if d.get("connected") and d.get("device_id"):
                return d["device_id"]
    except Exception:
        pass
    return None


def list_photos(device_id: str) -> list[dict]:
    url = f"{IRIS_BASE}/v2/devices/{device_id}/files?volume=nand&path=photos"
    data = get_json(url)
    return [
        e for e in data.get("entries", [])
        if e.get("kind") == "file" and e.get("name", "").lower().endswith((".jpg", ".jpeg"))
    ]


def push_jpeg_to_ronda(jpeg_bytes: bytes, filename: str):
    req = urllib.request.Request(
        RONDA_DEVICE_URL,
        data=jpeg_bytes,
        headers={
            "Content-Type": "image/jpeg",
            "X-Filename": filename,
        },
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=45) as resp:
        body = resp.read().decode("utf-8", errors="ignore")
        return resp.status, body


def main():
    print("[RondaAI Bridge] Waiting for ESP-Mosaico on ESP-Iris Gateway (127.0.0.1:8443)...", flush=True)
    device_id = None
    while not device_id:
        device_id = find_device_id()
        if not device_id:
            time.sleep(2)

    print(f"[RondaAI Bridge] Connected to ESP-Mosaico device_id={device_id}", flush=True)

    seen = {}
    try:
        for e in list_photos(device_id):
            seen[e["name"]] = (e.get("size"), e.get("etag"))
        print(f"[RondaAI Bridge] Ignoring {len(seen)} existing photo(s): {list(seen.keys())}", flush=True)
    except Exception as exc:
        print(f"[RondaAI Bridge] Initial list warning: {exc}", flush=True)

    print("[RondaAI Bridge] READY! Snap any photo on your ESP-Mosaico Camera App now...", flush=True)

    while True:
        try:
            entries = list_photos(device_id)
            for e in entries:
                name = e["name"]
                sig = (e.get("size"), e.get("etag"))
                if name not in seen or seen[name] != sig:
                    if (e.get("size") or 0) < 1024:
                        continue
                    seen[name] = sig
                    rel = urllib.parse.quote(f"photos/{name}", safe="")
                    dl_url = f"{IRIS_BASE}/v2/devices/{device_id}/file?volume=nand&path={rel}"
                    print(f"[RondaAI Bridge] New ESP-Mosaico photo detected: {name} ({e.get('size')} bytes) — downloading...", flush=True)
                    jpeg = get_bytes(dl_url)
                    status, resp_text = push_jpeg_to_ronda(jpeg, name)
                    print(f"[RondaAI Bridge] Sent to RondaAI -> HTTP {status}: {resp_text[:240]}", flush=True)
        except Exception as exc:
            print(f"[RondaAI Bridge] Poll note: {exc}", flush=True)
            new_id = find_device_id()
            if new_id:
                device_id = new_id
        time.sleep(POLL_INTERVAL_SEC)


if __name__ == "__main__":
    main()
