# RondaAI — Hands-Free Spatial Evidence Badge for City Council (*PBT*) Shop Inspections

**Track Selected:** 🗣️ **Track 3 — Best Human-AI Experience**  
**Event:** Physical AI Hackathon Malaysia 2026 (Agora × Espressif Systems × AWS × GEMOK)

---

## 1. Problem & Solution Overview

During daily enforcement rounds (*rondaan*), city council officers (**DBKL / MBPJ / MBSA**) inspect dozens of shops for **premises licences (*lesen premis*), overhead signboards (*papan tanda*), and kitchen hygiene**. Because their hands are occupied opening chillers, checking grease traps, and navigating tight kitchens, officers take 30–50 unlabelled phone photos and write their reports **hours later from memory**:
- Crucial field details are forgotten.
- Violations lose their supporting photo link—rendering municipal compound notices unenforceable.
- Subtle document anomalies (e.g., operating a hot restaurant kitchen under a *Kedai Runcit / Sundry* licence) are missed on-site.

**RondaAI** transforms the **Espressif ESP-Mosaico (`ESP32-S31`)** into a clip-on **Smart Enforcement Badge** connected to **Agora Conversational AI & RTC** and a live **PBT Command Portal**. It enforces a **Bidirectional Photo ↔ Finding Lock** so **zero findings leave the shop without verified photo proof, and zero photos go unlabelled**.

| Workflow Mode | What Happens On-Site | Why It Matters |
| :--- | :--- | :--- |
| **1. Snap-First (Proactive Vision Check)** | Officer taps `SNAP` (or says *"Snap licence"*). `BMI270` IMU verifies steady hand (`< 0.85 rad/s`), `BMM150` stamps compass & pitch angle, and Vision AI inspects the frame in ~1.2s—speaking back via Agora: *"Licence valid, but registered as Sundry Retail, not Restaurant. Log Class B violation?"* | Catches regulatory mismatches **while the officer is still inside the shop**. |
| **2. Speak-First (Amber Missing-Photo Guardrail)** | Officer speaks a hazard *before* taking a photo (*"Uncovered raw chicken beside clogged back sink"*). RondaAI logs a `PENDING_PHOTO` record, pulses the `480×480` AMOLED **Amber (`SNAP PHOTO TO LOCK`)**, and prompts by voice until supporting visual proof is snapped and cryptographically bound. | Eliminates unbacked claims that get municipal notices thrown out. |
| **3. Standard 6-Point Malaysian PBT Checklist** | Interactive statutory inspection checklist synced live between the ESP-Mosaico OLED and PBT Portal: *Premise Licence, Signboard/Banners/Ads, Food Hygiene, Drainage & Grease Trap, Staff Attire & TY2, and Fire & Five-Foot Way Obstruction*. Vision AI auto-flags matching items on capture. | Matches real DBKL/MBPJ field forms with zero manual double-entry. |
| **4. Live Multi-Party Agora Escalation & 4-Language Owner Readout** | Disputed violation or shopkeeper not fluent in Malay? One command (*"Patch in Senior Officer"*) brings an HQ supervisor directly into the **same live Agora RTC voice channel**, or triggers **4-language AI Readout (`Bahasa Melayu`, `English`, `中文 Mandarin`, `தமிழ் Tamil`)** explaining the exact violations and 14-day rectification steps. | Resolves shopfront disputes clearly and fairly on the spot, then exports a signed PDF dossier in 1 click. |

---

## 2. System Architecture

```mermaid
flowchart LR
    subgraph Edge["Physical Edge: ESP-Mosaico (ESP32-S31)"]
        MIC["MEMS Mic + 3W Speaker"]
        CAM["Left H2 Camera (OV3640 JPEG)"]
        IMU["BMI270 IMU (Anti-Blur + Pitch) + BMM150 Compass"]
        HUD["480x480 AMOLED Touch + Haptic Motor"]
    end

    subgraph Agora["Agora Real-Time Network (SDRTN)"]
        RTC["Agora RTC Channel (WebRTC Audio + AINS + AEC)"]
        CAI["Agora Conversational AI Engine (Deepgram Nova-3 -> LLM -> MiniMax TTS)"]
        RTM["Agora RTM + Live Event Sync"]
    end

    subgraph Backend["RondaAI Next.js + Agora Agents SDK Server"]
        TOOLS["Synchronous Custom Tool Webhooks (/api/tools/*)"]
        VLM["Municipal Bylaw Vision Inspector (GPT-4o / Gemini Flash)"]
        STORE["Bidirectional Photo <-> Finding State Engine"]
    end

    subgraph Portal["PBT Enforcement Command Portal (Web)"]
        GRAPH["Live Chain-of-Custody Evidence Cards"]
        SUP["1-Click HQ Supervisor Multi-Party RTC Join"]
        PDF["Official Signed PBT Dossier Exporter (/report)"]
    end

    MIC <-->|"Low-Latency WebRTC"| RTC
    RTC <--> CAI
    CAI <-->|"enable_tools: sync POST"| TOOLS
    CAM -->|"POST /api/device"| VLM
    IMU -->|"Gyro Blur Gate + Compass/Pitch"| STORE
    VLM --> STORE
    TOOLS <--> STORE
    STORE -->|"Sub-100ms State Push"| RTM
    RTM --> HUD
    RTM --> GRAPH
    SUP <-->|"Joins Same Agora Channel"| RTC
    STORE --> PDF
```

---

## 3. How & Why Agora Technologies Are Central

RondaAI relies on **four core Agora capabilities** working together (`src/lib/agora-agent.ts` & `src/components/AgoraRtcBar.tsx`):

1. **Agora Conversational AI Engine (`agora-agents` v2.15):** Orchestrates the real-time `Deepgram Nova-3 STT → LLM → MiniMax Speech-2.6-Turbo TTS` voice loop over **Agora SDRTN (`Area.AP`)** with **VAD Smart Turn Detection (`interrupt_duration_ms: 160`)** so officers can barge in and confirm findings in <1 second without touching a screen.
2. **Agora AI Noise Suppression (AINS) & Acoustic Echo Cancellation (AEC):** Essential for physical enforcement inside 85 dB commercial restaurant kitchens, exhaust hoods, and roadside stalls where standard voice dictation fails.
3. **Agora Synchronous Custom Tool Calling (`withTools(true)` + `/api/tools/[toolName]`):** Connects natural speech directly to hardware & compliance actions:
   - `capture_and_inspect_photo`
   - `log_finding`
   - `check_inspection_completeness`
   - `request_supervisor_escalation`
   *(Also includes an OpenAI-compatible SSE Custom LLM endpoint at `/api/llm/chat/completions` for zero-hop tool execution.)*
4. **Native Multi-Party Agora RTC Supervisor Escalation (`agora-rtc-sdk-ng` + `agora-token`):** Because the ESP-Mosaico badge and Conversational AI agent already inhabit an **Agora RTC Channel**, an HQ Senior Officer on the Command Portal can click **Join Live Officer Channel (HQ RTC)** to enter the **exact same live audio session** instantaneously—something standalone WebSocket voice APIs cannot do natively.

---

## 4. Physical AI Multi-Sensor Execution (`ESP-Mosaico`)

- **Camera (`OV3640` in Left `H2` `2×10P` Slot):** Captures premises licences, overhead signboards, and kitchen prep hazards for immediate Vision LLM OCR & bylaw cross-checking.
- **6-Axis IMU (`BMI270`):**
  1. **Anti-Blur Gate:** Rejects captures when `gyro_rms > 0.85 rad/s`, pulsing a double haptic warning (`HOLD STEADY`) so officers never walk away with blurry, unreadable licence photos.
  2. **Pitch Vector Proof:** Distinguishes overhead signboard shots (`+36°`), eye-level wall licences (`+4°`), and floor-level grease traps (`-38°`).
- **Dual 3-Axis Magnetometers (`BMM150`):** Embeds compass cardinal heading (`48° NE`, `184° S`) into every `EvidenceRecord` hash signature.
- **On-Device IoT `.irisfw` & Vibe Mode Skill (`hardware/esp-mosaico/`):**
  - Wi-Fi IoT sync with the RondaAI Command Portal (`/api/device`) + Streamable HTTP MCP server (`/api/mcp`) for Agora Agent Studio / BotStation.
  - Physical **AI Button** toggles cleanly between **Settings** (*Wi-Fi, real hardware Volume, Owner Language `EN/BM/ZH/TA`, Device About*) and the **Main Menu** (*Snap Evidence live camera viewfinder, Agora AI Assistant toggle, 6-Point Checklist, Owner Readout*).
- **`480×480` Square AMOLED + Haptics (White + International Orange `#FF4C01` Glassmorphism):** Glanceable inspection ring, live camera preview mirrored to the web portal, color-coded **Amber** (`PENDING_PHOTO`) vs. **Emerald** (`LOCKED`), tactile confirmation buzzes, and 4-language shop-owner explainability (`BM` / `EN` / `中文` / `தமிழ்`).
- **30-Second Problem Hook Video:** Included at [`demo/ronda_ai_hook_30s.mp4`](demo/ronda_ai_hook_30s.mp4).

---

## 5. Quickstart (Run in 60 Seconds)

```bash
cd ronda-ai
cp .env.example .env.local
# Paste AGORA_APP_ID, AGORA_APP_CERTIFICATE, and optional OPENAI_API_KEY / GEMINI_API_KEY
npm install
npm run dev
```

Open:
- **`http://localhost:3000`** — **PBT Enforcement Command Portal** (Live `480×480` ESP-Mosaico twin, Agora ConvoAI + Multi-Party Supervisor RTC bar, webcam/prop switcher, and Bidirectional Evidence Graph)
- **`http://localhost:3000/badge`** — **Standalone Mobile/Wearable Badge View** (uses real rear camera, hardware IMU/compass, and haptic vibration)
- **`http://localhost:3000/props`** — **3 Print-Ready A4 Booth Props** (*DBKL Lesen Premis*, *Overhead Signboard*, *Kitchen Hygiene Station*)
- **`http://localhost:3000/report`** — **Official Print-to-PDF PBT Inspection & Compound Dossier**

### Optional: Expose Local Tool Webhooks to Agora Cloud
```bash
npx cloudflared tunnel --url http://localhost:3000
```
Paste the `https://*.trycloudflare.com` URL into `.env.local` (`PUBLIC_WEBHOOK_URL=...`) or into the **⚙️ Webhook** input in the top bar before clicking **Start Agora ConvoAI**.
