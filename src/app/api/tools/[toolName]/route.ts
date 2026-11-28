import { NextResponse } from "next/server";
import {
  auditInspectionCompleteness,
  captureAndInspectEvidence,
  logOfficerFinding,
  requestSupervisorEscalation,
} from "@/lib/store";
import type { InspectionCategory, SeverityLevel } from "@/lib/types";

function cleanArg(val: unknown): string | undefined {
  if (typeof val !== "string") return undefined;
  const trimmed = val.trim();
  if (
    !trimmed ||
    trimmed === "undefined" ||
    trimmed === "null" ||
    trimmed.startsWith("{{")
  ) {
    return undefined;
  }
  return trimmed;
}

export async function POST(
  req: Request,
  context: { params: Promise<{ toolName: string }> }
) {
  try {
    const { toolName } = await context.params;
    const body = await req.json().catch(() => ({}));

    switch (toolName) {
      case "capture_and_inspect_photo": {
        const rawCat = cleanArg(body.expected_category)?.toUpperCase();
        const expectedCategory =
          rawCat === "LICENCE" || rawCat === "SIGNBOARD" || rawCat === "HYGIENE"
            ? (rawCat as InspectionCategory)
            : undefined;

        const res = await captureAndInspectEvidence({ expectedCategory });
        return NextResponse.json({
          result: res.spokenReply,
          ok: res.ok,
          evidenceId: res.evidence?.id ?? null,
          category: res.evidence?.category ?? null,
          status: res.evidence?.status ?? null,
        });
      }

      case "log_finding": {
        const rawCat = cleanArg(body.category)?.toUpperCase();
        const category =
          rawCat === "LICENCE" || rawCat === "SIGNBOARD" || rawCat === "HYGIENE"
            ? (rawCat as InspectionCategory)
            : undefined;

        const rawSev = cleanArg(body.severity)?.toUpperCase();
        const severity =
          rawSev === "COMPLIANT" ||
          rawSev === "MINOR_BREACH" ||
          rawSev === "CLASS_B_VIOLATION" ||
          rawSev === "CRITICAL_HAZARD"
            ? (rawSev as SeverityLevel)
            : undefined;

        const officerSummary =
          cleanArg(body.officer_summary) ||
          "Confirmed non-compliance finding on site";
        const photoId = cleanArg(body.photo_id);

        const res = logOfficerFinding({
          category,
          officer_summary: officerSummary,
          severity,
          photo_id: photoId,
        });

        return NextResponse.json({
          result: res.spokenReply,
          evidenceId: res.evidence.id,
          needsPhoto: res.needsPhoto,
          status: res.evidence.status,
        });
      }

      case "check_inspection_completeness": {
        const res = auditInspectionCompleteness();
        return NextResponse.json({
          result: res.spokenReply,
          complete: res.complete,
          missingCategories: res.missingCategories,
          unboundEvidenceIds: res.unboundEvidenceIds,
        });
      }

      case "request_supervisor_escalation": {
        const reason =
          cleanArg(body.reason) || "Shopkeeper disputing municipal violation";
        const res = requestSupervisorEscalation(reason);
        return NextResponse.json({
          result: res.spokenReply,
          channelName: res.channelName,
        });
      }

      default:
        return NextResponse.json(
          { error: `Unknown tool: ${toolName}` },
          { status: 404 }
        );
    }
  } catch (error) {
    const message = error instanceof Error ? error.message : "Tool execution failed";
    return NextResponse.json({ error: message }, { status: 500 });
  }
}
