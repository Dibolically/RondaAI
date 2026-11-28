---
{
  "name": "ronda_ai",
  "description": "RondaAI Malaysian City Council (DBKL/PBT) shop inspection skill: captures real evidence photos with the onboard ESP-Mosaico camera, renders the RondaAI 480x480 HUD, and syncs findings with the RondaAI Command Portal and Agora voice channel.",
  "author": "RondaAI Team",
  "metadata": {
    "category": ["inspection", "civic", "camera"],
    "tags": ["ronda", "dbkl", "pbt", "licence", "signboard", "hygiene", "camera"],
    "cap_groups": ["cap_lua", "cap_http_request"]
  }
}
---

# RondaAI — Hands-Free PBT Shop Inspection Badge

Use this skill whenever the officer asks to inspect a shop, snap a licence, signboard, or hygiene photo, log a violation finding, check inspection completeness, or show the RondaAI HUD on the ESP-Mosaico screen.

Run `scripts/ronda_inspect.lua` with `lua_run_script`.

## Script Args Schema

```json
{
  "type": "object",
  "properties": {
    "action": {
      "type": "string",
      "enum": ["capture", "log_finding", "status", "hud"],
      "description": "Action to perform: capture (snap real camera JPEG), log_finding, status, or hud"
    },
    "category": {
      "type": "string",
      "enum": ["LICENCE", "SIGNBOARD", "HYGIENE"],
      "description": "Inspection category"
    },
    "summary": {
      "type": "string",
      "description": "Optional officer finding summary"
    },
    "api_base": {
      "type": "string",
      "description": "Optional RondaAI server URL override"
    }
  }
}
```
