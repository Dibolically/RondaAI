import { NextResponse, connection } from "next/server";
import {
  startAgoraConvoAiAgent,
  stopAgoraConvoAiAgent,
} from "@/lib/agora-agent";
import {
  addActivity,
  captureAndInspectEvidence,
  generateOwnerExplanation,
  getChecklistCounts,
  getSession,
  normalizeOwnerLanguage,
  toggleStandardChecklistItem,
  touchDeviceHeartbeat,
  updateDeviceSettings,
  updateLivePreview,
  updateSensorTelemetry,
} from "@/lib/store";
import type {
  InspectionCategory,
  StandardChecklistStatus,
} from "@/lib/types";

const CORS_HEADERS: Record<string, string> = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
  "Access-Control-Allow-Headers":
    "Content-Type, X-Category, X-Pitch, X-Compass, X-Gyro, X-Preview, X-Device-IP, X-Device-SSID, X-Device-Firmware",
};

function jsonResponse(payload: unknown, status = 200) {
  return NextResponse.json(payload, { status, headers: CORS_HEADERS });
}

export async function OPTIONS() {
  return new Response(null, {
    status: 204,
    headers: CORS_HEADERS,
  });
}

/**
 * Compact flat JSON payload polled by ESP-Mosaico Wi-Fi firmware (minimal RAM footprint)
 */
export async function GET(req: Request) {
  await connection();

  const url = new URL(req.url);
  const ua = (req.headers.get("user-agent") || "").toLowerCase();
  const deviceIp = req.headers.get("x-device-ip") || undefined;
  const deviceSsid = req.headers.get("x-device-ssid") || undefined;

  if (
    url.searchParams.get("device") === "1" ||
    Boolean(deviceIp) ||
    /esp|mosaico|arduino|httpclient|lwip|esp-idf/.test(ua)
  ) {
    touchDeviceHeartbeat({ ip: deviceIp, ssid: deviceSsid });
  }

  const s = getSession();
  const counts = getChecklistCounts();

  return jsonResponse({
    ai_online: s.agoraAgentRunning,
    owner_lang: s.deviceInfo.language,
    banner: s.badgeBanner,
    subtext: s.badgeSubtext,
    ev_count: s.evidence.length,
    checklist_done: counts.checklistDone,
    checklist_pass: counts.checklistPass,
    checklist_violations: counts.checklistViolation,
    checklist_total: counts.checklistTotal,
    checklist: s.standardChecklist.map((item) => ({
      id: item.id,
      short: item.shortTitle,
      status: item.status,
    })),
    last_readout: s.lastOwnerReadout?.text ?? "",
    last_readout_lang: s.lastOwnerReadout?.language ?? s.deviceInfo.language,
    last_readout_ts: s.lastOwnerReadout?.timestamp ?? 0,
    hud_state: s.badgeHud,
    haptic: s.lastHaptic,
    haptic_ts: s.lastHapticAt,
    supervisor_live: s.supervisorConnected,
    session_id: s.sessionId,
    channel: s.channelName,
  });
}

/**
 * Receives ESP-Mosaico Wi-Fi traffic:
 * 1. Live camera preview frames (`?preview=1` or `X-Preview: 1` + raw `image/jpeg`) -> SSE broadcast only
 * 2. Inspection JPEG captures (raw `image/jpeg` or `multipart/form-data`) -> 9Router VLM + checklist sync
 * 3. JSON IoT control actions (`ai_toggle`, `toggle_checklist`, `explain_owner`, `device_settings`)
 */
export async function POST(req: Request) {
  try {
    const url = new URL(req.url);
    const contentType = (req.headers.get("content-type") || "").toLowerCase();
    const isPreview =
      url.searchParams.get("preview") === "1" ||
      req.headers.get("x-preview") === "1";

    const deviceMeta = {
      ip: req.headers.get("x-device-ip") || undefined,
      ssid: req.headers.get("x-device-ssid") || undefined,
      firmware: req.headers.get("x-device-firmware") || undefined,
    };

    const isRawBinary =
      contentType.includes("image/jpeg") ||
      contentType.includes("image/jpg") ||
      contentType.includes("application/octet-stream");

    // 1. Live Wi-Fi Camera Preview stream (fast path, no VLM!)
    if (isPreview && isRawBinary) {
      const buf = Buffer.from(await req.arrayBuffer());
      if (buf.length === 0) {
        return jsonResponse({ ok: false, error: "Empty preview frame" }, 400);
      }
      const previewUrl = `data:image/jpeg;base64,${buf.toString("base64")}`;
      const res = updateLivePreview(previewUrl, deviceMeta);
      return jsonResponse({ ok: true, preview: true, ts: res.previewAt });
    }

    let body: Record<string, unknown> = {};
    let photoDataUrl: string | undefined;
    let fromHardwareDevice = false;

    if (isRawBinary) {
      fromHardwareDevice = true;
      const buf = Buffer.from(await req.arrayBuffer());
      if (buf.length > 0) {
        photoDataUrl = `data:image/jpeg;base64,${buf.toString("base64")}`;
      }
      touchDeviceHeartbeat(deviceMeta);

      const catHdr = req.headers.get("x-category")?.toUpperCase();
      if (catHdr === "LICENCE" || catHdr === "SIGNBOARD" || catHdr === "HYGIENE") {
        body.expected_category = catHdr;
      }
      const pitchStr = req.headers.get("x-pitch");
      if (pitchStr !== null && pitchStr !== "") {
        const pitchHdr = Number(pitchStr);
        if (!Number.isNaN(pitchHdr)) body.pitch_deg = pitchHdr;
      }
      const compStr = req.headers.get("x-compass");
      if (compStr !== null && compStr !== "") {
        const compHdr = Number(compStr);
        if (!Number.isNaN(compHdr)) body.compass_deg = compHdr;
      }
      const gyroStr = req.headers.get("x-gyro");
      if (gyroStr !== null && gyroStr !== "") {
        const gyroHdr = Number(gyroStr);
        if (!Number.isNaN(gyroHdr)) body.gyro_rms = gyroHdr;
      }
    } else if (contentType.includes("multipart/form-data")) {
      fromHardwareDevice = true;
      touchDeviceHeartbeat(deviceMeta);
      const form = await req.formData();
      const file = form.get("photo") || form.get("image") || form.get("file");
      if (file && typeof file !== "string") {
        const buf = Buffer.from(await file.arrayBuffer());
        if (buf.length > 0) {
          photoDataUrl = `data:image/jpeg;base64,${buf.toString("base64")}`;
        }
      }
      if (isPreview && photoDataUrl) {
        const res = updateLivePreview(photoDataUrl, deviceMeta);
        return jsonResponse({ ok: true, preview: true, ts: res.previewAt });
      }
      const cat = form.get("expected_category") || form.get("category");
      if (typeof cat === "string") body.expected_category = cat.toUpperCase();
    } else {
      body = (await req.json().catch(() => ({}))) as Record<string, unknown>;
      const action =
        typeof body.action === "string" ? body.action.trim().toLowerCase() : "";

      if (action) {
        touchDeviceHeartbeat(deviceMeta);

        switch (action) {
          case "preview": {
            const rawPreview =
              typeof body.photo_data_url === "string"
                ? body.photo_data_url
                : typeof body.image_base64 === "string"
                ? body.image_base64.startsWith("data:")
                  ? body.image_base64
                  : `data:image/jpeg;base64,${body.image_base64}`
                : "";
            if (!rawPreview) {
              return jsonResponse(
                { ok: false, error: "Missing preview image data" },
                400
              );
            }
            const res = updateLivePreview(rawPreview, deviceMeta);
            return jsonResponse({ ok: true, preview: true, ts: res.previewAt });
          }

          case "ai_toggle": {
            const enabled = Boolean(body.enabled);
            try {
              if (enabled) {
                const started = await startAgoraConvoAiAgent({
                  channelName:
                    typeof body.channelName === "string"
                      ? body.channelName
                      : undefined,
                  publicWebhookUrl:
                    typeof body.publicWebhookUrl === "string"
                      ? body.publicWebhookUrl
                      : undefined,
                });
                const s = getSession();
                return jsonResponse({
                  ok: true,
                  ai_online: s.agoraAgentRunning,
                  agentId: started.agentId,
                  channel: started.channelName,
                  banner: s.badgeBanner,
                });
              } else {
                await stopAgoraConvoAiAgent();
                const s = getSession();
                return jsonResponse({
                  ok: true,
                  ai_online: s.agoraAgentRunning,
                  banner: s.badgeBanner,
                });
              }
            } catch (err) {
              const msg =
                err instanceof Error ? err.message : "Agora AI toggle failed";
              addActivity(
                "AGORA_RTC",
                `ESP-Mosaico AI toggle (${enabled ? "ON" : "OFF"}) error: ${msg}`,
                "warning"
              );
              return jsonResponse(
                {
                  ok: false,
                  ai_online: getSession().agoraAgentRunning,
                  error: msg,
                },
                500
              );
            }
          }

          case "toggle_checklist": {
            const itemId = String(body.itemId || body.id || "").trim();
            if (!itemId) {
              return jsonResponse(
                { ok: false, error: "Missing itemId" },
                400
              );
            }
            const rawStatus =
              typeof body.status === "string"
                ? body.status.toUpperCase()
                : undefined;
            const status =
              rawStatus === "PENDING" ||
              rawStatus === "PASS" ||
              rawStatus === "VIOLATION"
                ? (rawStatus as StandardChecklistStatus)
                : undefined;
            const note =
              typeof body.note === "string" ? body.note : undefined;

            const result = toggleStandardChecklistItem({
              itemId,
              status,
              note,
              source: "ESP_MOSAICO",
            });
            if (!result.ok || !result.item) {
              return jsonResponse(
                { ok: false, error: `Unknown checklist item: ${itemId}` },
                404
              );
            }
            const s = getSession();
            return jsonResponse({
              ok: true,
              id: result.item.id,
              status: result.item.status,
              checklist_pass: result.checklistPass,
              checklist_violation: result.checklistViolation,
              checklist_done: result.checklistDone,
              checklist_total: result.checklistTotal,
              checklist: s.standardChecklist.map((c) => ({
                id: c.id,
                short: c.shortTitle,
                status: c.status,
              })),
            });
          }

          case "explain_owner": {
            const s = getSession();
            const lang = normalizeOwnerLanguage(
              body.language ?? body.lang,
              s.deviceInfo.language || "EN"
            );
            const result = await generateOwnerExplanation(lang);
            return jsonResponse({
              ok: true,
              language: result.language,
              text: result.text,
              timestamp: result.timestamp,
            });
          }

          case "device_settings": {
            const updated = updateDeviceSettings({
              ip: typeof body.ip === "string" ? body.ip : deviceMeta.ip,
              ssid: typeof body.ssid === "string" ? body.ssid : deviceMeta.ssid,
              volume:
                typeof body.volume === "number"
                  ? body.volume
                  : typeof body.volume === "string" && body.volume !== ""
                  ? Number(body.volume)
                  : undefined,
              language:
                typeof body.language === "string"
                  ? normalizeOwnerLanguage(body.language)
                  : undefined,
              firmware:
                typeof body.firmware === "string"
                  ? body.firmware
                  : deviceMeta.firmware,
            });
            return jsonResponse({
              ok: true,
              deviceOnline: true,
              deviceInfo: updated,
              ai_online: getSession().agoraAgentRunning,
            });
          }

          default:
            return jsonResponse(
              { ok: false, error: `Unknown device action: ${action}` },
              400
            );
        }
      }

      // Legacy JSON photo/telemetry payload (e.g., from /badge companion page)
      photoDataUrl =
        typeof body.photo_data_url === "string"
          ? body.photo_data_url
          : undefined;
      if (!photoDataUrl && typeof body.image_base64 === "string") {
        photoDataUrl = body.image_base64.startsWith("data:")
          ? body.image_base64
          : `data:image/jpeg;base64,${body.image_base64}`;
      }
      if (isPreview && photoDataUrl) {
        const res = updateLivePreview(photoDataUrl, deviceMeta);
        return jsonResponse({ ok: true, preview: true, ts: res.previewAt });
      }
    }

    const compassDeg =
      typeof body.compass_deg === "number" ? body.compass_deg : undefined;
    const pitchDeg =
      typeof body.pitch_deg === "number" ? body.pitch_deg : undefined;
    const rollDeg =
      typeof body.roll_deg === "number" ? body.roll_deg : undefined;
    const gyroRms =
      typeof body.gyro_rms === "number" ? body.gyro_rms : undefined;

    if (body.trigger_capture === false) {
      const proof = updateSensorTelemetry({
        compassDeg,
        pitchDeg,
        rollDeg,
        gyroRms,
        photoDataUrl,
        presetHint: body.preset_hint as InspectionCategory | undefined,
      });
      return jsonResponse({ ok: true, telemetry: proof });
    }

    const captureRes = await captureAndInspectEvidence({
      photoDataUrl,
      expectedCategory: body.expected_category as
        | InspectionCategory
        | undefined,
      compassDeg,
      pitchDeg,
      gyroRms,
      presetHint: body.preset_hint as InspectionCategory | undefined,
      fromHardwareDevice,
    });

    const s = getSession();
    const counts = getChecklistCounts();

    return jsonResponse({
      ok: captureRes.ok,
      shakyRejected: captureRes.shakyRejected ?? false,
      id: captureRes.evidence?.id ?? "",
      category: captureRes.evidence?.category ?? "",
      checklist_item: captureRes.evidence?.checklistItemId ?? "",
      severity: captureRes.evidence?.severity ?? "COMPLIANT",
      banner: s.badgeBanner,
      summary: captureRes.evidence?.vlmSummary ?? captureRes.spokenReply,
      bylaw: captureRes.evidence?.bylawReference ?? "",
      spokenReply: captureRes.spokenReply,
      checklist_pass: counts.checklistPass,
      checklist_violation: counts.checklistViolation,
      checklist_total: counts.checklistTotal,
      ai_online: s.agoraAgentRunning,
      hud_state: s.badgeHud,
      haptic: s.lastHaptic,
    });
  } catch (error) {
    const message = error instanceof Error ? error.message : "Device sync error";
    return jsonResponse({ ok: false, error: message }, 500);
  }
}
