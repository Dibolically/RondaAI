import json
import pathlib
import urllib.error
import urllib.parse
import urllib.request

BASE = "http://127.0.0.1:8443/v2/devices/4553502d4952495301001c2904d12436"
ROOT = pathlib.Path(r"c:\Users\thech\Claude Video\ronda-ai\hardware\esp-mosaico\vibe-skill")


def mkdir(rel_path: str):
    payload = json.dumps({"volume": "nand", "path": rel_path}).encode("utf-8")
    req = urllib.request.Request(
        f"{BASE}/directories",
        data=payload,
        method="POST",
        headers={"Content-Type": "application/json"},
    )
    try:
        with urllib.request.urlopen(req, timeout=15) as r:
            print(f"MKDIR {rel_path} -> HTTP {r.status}")
    except urllib.error.HTTPError as e:
        print(f"MKDIR {rel_path} -> HTTP {e.code}: {e.read().decode(errors='ignore')[:160]}")


def put_file(local_path: pathlib.Path, rel_path: str):
    q = urllib.parse.urlencode({"volume": "nand", "path": rel_path})
    data = local_path.read_bytes()
    req = urllib.request.Request(
        f"{BASE}/file?{q}",
        data=data,
        method="PUT",
        headers={"Content-Type": "application/octet-stream"},
    )
    with urllib.request.urlopen(req, timeout=15) as r:
        print(f"PUT {rel_path} ({len(data)} bytes) -> HTTP {r.status}")


mkdir("skills/ronda_ai")
mkdir("skills/ronda_ai/scripts")
put_file(ROOT / "SKILL.md", "skills/ronda_ai/SKILL.md")
put_file(ROOT / "scripts" / "ronda_inspect.lua", "skills/ronda_ai/scripts/ronda_inspect.lua")

print("=== VERIFY ON ESP-MOSAICO NAND ===")
print(urllib.request.urlopen(f"{BASE}/files?volume=nand&path=skills%2Fronda_ai").read().decode(errors="ignore"))
print(urllib.request.urlopen(f"{BASE}/files?volume=nand&path=skills%2Fronda_ai%2Fscripts").read().decode(errors="ignore"))
