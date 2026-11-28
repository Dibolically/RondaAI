import { NextResponse, connection } from "next/server";
import {
  captureAndInspectEvidence,
  generateOwnerExplanation,
  getSession,
  logOfficerFinding,
  normalizeOwnerLanguage,
  requestSupervisorEscalation,
  resetSession,
  setSupervisorConnected,
  toggleStandardChecklistItem,
  updateDeviceSettings,
  updateSensorTelemetry,
} from "@/lib/store";
import type {
  InspectionCategory,
  SeverityLevel,
  StandardChecklistStatus,
} from "@/lib/types";

export async function GET() {
  await connection();
  return NextResponse.json(getSession());
}

export async function POST(req: Request) {
  try {
    const body = await req.json();
    const action = body?.action as string;

    switch (action) {
      case "reset": {
        const session = resetSession(body.premisesName, body.premisesAddress);
        return NextResponse.json({ ok: true, session });
      }
      case "telemetry": {
        const proof = updateSensorTelemetry({
          compassDeg: body.compassDeg,
          pitchDeg: body.pitchDeg,
          rollDeg: body.rollDeg,
          gyroRms: body.gyroRms,
          photoDataUrl: body.photoDataUrl,
          presetHint: body.presetHint,
        });
        return NextResponse.json({ ok: true, proof, session: getSession() });
      }
      case "capture": {
        const result = await captureAndInspectEvidence({
          photoDataUrl: body.photoDataUrl,
          expectedCategory: body.expectedCategory as
            | InspectionCategory
            | undefined,
          compassDeg: body.compassDeg,
          pitchDeg: body.pitchDeg,
          gyroRms: body.gyroRms,
          presetHint: body.presetHint as InspectionCategory | undefined,
        });
        return NextResponse.json({ ...result, session: getSession() });
      }
      case "log_finding": {
        const result = logOfficerFinding({
          category: body.category as InspectionCategory | undefined,
          officer_summary: body.officerSummary || body.officer_summary || "",
          severity: body.severity as SeverityLevel | undefined,
          bylaw_code: body.bylawCode,
          photo_id: body.photoId,
        });
        return NextResponse.json({ ...result, session: getSession() });
      }
      case "toggle_checklist": {
        const itemId = String(body.itemId || body.id || "").trim();
        if (!itemId) {
          return NextResponse.json(
            { ok: false, error: "Missing checklist itemId" },
            { status: 400 }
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
        const result = toggleStandardChecklistItem({
          itemId,
          status,
          note: typeof body.note === "string" ? body.note : undefined,
          source: "OFFICER",
        });
        return NextResponse.json({ ...result, session: getSession() });
      }
      case "device_settings": {
        const deviceInfo = updateDeviceSettings({
          ip: typeof body.ip === "string" ? body.ip : undefined,
          ssid: typeof body.ssid === "string" ? body.ssid : undefined,
          volume: typeof body.volume === "number" ? body.volume : undefined,
          language:
            typeof body.language === "string"
              ? normalizeOwnerLanguage(body.language)
              : undefined,
          firmware:
            typeof body.firmware === "string" ? body.firmware : undefined,
        });
        return NextResponse.json({
          ok: true,
          deviceInfo,
          session: getSession(),
        });
      }
      case "supervisor_status": {
        setSupervisorConnected(Boolean(body.connected));
        return NextResponse.json({ ok: true, session: getSession() });
      }
      case "escalate_supervisor": {
        const res = requestSupervisorEscalation(
          body.reason || "Shopkeeper disputing violation notice"
        );
        return NextResponse.json({ ...res, session: getSession() });
      }
      case "explain_owner": {
        const lang = normalizeOwnerLanguage(
          body.language ?? body.lang,
          "BM"
        );
        const res = await generateOwnerExplanation(lang);
        return NextResponse.json({ ok: true, ...res, session: getSession() });
      }
      default:
        return NextResponse.json(
          { ok: false, error: `Unknown action: ${action}` },
          { status: 400 }
        );
    }
  } catch (error) {
    const message = error instanceof Error ? error.message : "Server error";
    return NextResponse.json({ ok: false, error: message }, { status: 500 });
  }
}
