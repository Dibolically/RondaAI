import OpenAI from "openai";
import { RONDA_SYSTEM_PROMPT } from "@/lib/agora-agent";
import {
  addActivity,
  auditInspectionCompleteness,
  captureAndInspectEvidence,
  generateOwnerExplanation,
  getSession,
  logOfficerFinding,
  requestSupervisorEscalation,
} from "@/lib/store";
import type { InspectionCategory, SeverityLevel } from "@/lib/types";

export async function processOfficerUtterance(utterance: string): Promise<{
  spokenReply: string;
  toolTriggered: string;
}> {
  const text = utterance.trim();
  const lower = text.toLowerCase();

  addActivity("OFFICER", `Voice input: "${text}"`, "info");

  // 1. Escalate to HQ Supervisor
  if (
    /supervisor|senior officer|hq|escalate|patch in|pegawai kanan|disput/i.test(
      lower
    )
  ) {
    const res = requestSupervisorEscalation(text);
    return {
      spokenReply: res.spokenReply,
      toolTriggered: "request_supervisor_escalation",
    };
  }

  // 2. Multilingual Shopkeeper Explainability (BM / EN / ZH / TA)
  if (/mandarin|chinese|中文|华语/i.test(lower)) {
    const res = await generateOwnerExplanation("ZH");
    return { spokenReply: res.text, toolTriggered: "explain_owner_zh" };
  }
  if (/tamil|தமிழ்/i.test(lower)) {
    const res = await generateOwnerExplanation("TA");
    return { spokenReply: res.text, toolTriggered: "explain_owner_ta" };
  }
  if (/explain in english|owner in english/i.test(lower)) {
    const res = await generateOwnerExplanation("EN");
    return { spokenReply: res.text, toolTriggered: "explain_owner_en" };
  }
  if (/explain in malay|terangkan|bahasa/i.test(lower)) {
    const res = await generateOwnerExplanation("BM");
    return { spokenReply: res.text, toolTriggered: "explain_owner_bm" };
  }

  // 3. Pre-Exit Completeness Audit
  if (
    /miss anything|missing|are we done|complete|audit|siap|habis|semua dah/i.test(
      lower
    )
  ) {
    const res = auditInspectionCompleteness();
    return {
      spokenReply: res.spokenReply,
      toolTriggered: "check_inspection_completeness",
    };
  }

  // 4. Snap / Capture / Check Photo Intent
  if (
    /^(snap|capture|take photo|take picture|shoot|check photo|tangkap gambar|ambil gambar)/i.test(
      lower
    ) ||
    /\b(snap|capture|tangkap gambar)\b.*\b(licence|lesen|signboard|papan tanda|hygiene|kitchen|dapur|photo|evidence)\b/i.test(
      lower
    )
  ) {
    const cat: InspectionCategory | undefined = /signboard|papan tanda/i.test(
      lower
    )
      ? "SIGNBOARD"
      : /hygiene|kitchen|dapur|sink|grease/i.test(lower)
      ? "HYGIENE"
      : /licence|lesen/i.test(lower)
      ? "LICENCE"
      : undefined;

    const res = await captureAndInspectEvidence({ expectedCategory: cat });
    return {
      spokenReply: res.spokenReply,
      toolTriggered: "capture_and_inspect_photo",
    };
  }

  // 5. Confirming an active captured photo ("Yes", "Confirm", "Log Class B", "Log both")
  const session = getSession();
  const pendingConfirm = session.evidence.find(
    (e) => e.status === "PENDING_CONFIRMATION"
  );
  if (
    pendingConfirm &&
    /\b(yes|confirm|log|record|approve|betul|sahkan|setuju|flag|attach|both)\b/i.test(
      lower
    )
  ) {
    const res = logOfficerFinding({
      category: pendingConfirm.category,
      officer_summary: text,
      severity: pendingConfirm.severity,
      photo_id: pendingConfirm.id,
    });
    return { spokenReply: res.spokenReply, toolTriggered: "log_finding" };
  }

  // 6. Optional OpenAI tool router when OPENAI_API_KEY is configured
  if (process.env.OPENAI_API_KEY) {
    try {
      const openai = new OpenAI({ apiKey: process.env.OPENAI_API_KEY });
      const completion = await openai.chat.completions.create({
        model: process.env.OPENAI_VOICE_MODEL || "gpt-4o-mini",
        temperature: 0.1,
        messages: [
          { role: "system", content: RONDA_SYSTEM_PROMPT },
          { role: "user", content: text },
        ],
        tools: [
          {
            type: "function",
            function: {
              name: "log_finding",
              description: "Record an inspection observation or violation",
              parameters: {
                type: "object",
                properties: {
                  category: {
                    type: "string",
                    enum: ["LICENCE", "SIGNBOARD", "HYGIENE"],
                  },
                  officer_summary: { type: "string" },
                  severity: {
                    type: "string",
                    enum: [
                      "COMPLIANT",
                      "MINOR_BREACH",
                      "CLASS_B_VIOLATION",
                      "CRITICAL_HAZARD",
                    ],
                  },
                },
                required: ["officer_summary"],
              },
            },
          },
          {
            type: "function",
            function: {
              name: "capture_and_inspect_photo",
              description: "Capture photo with ESP-Mosaico camera",
              parameters: {
                type: "object",
                properties: {
                  expected_category: {
                    type: "string",
                    enum: ["LICENCE", "SIGNBOARD", "HYGIENE"],
                  },
                },
              },
            },
          },
        ],
      });

      const toolCall = completion.choices[0]?.message?.tool_calls?.[0];
      if (toolCall && toolCall.type === "function") {
        const args = JSON.parse(toolCall.function.arguments || "{}");
        if (toolCall.function.name === "capture_and_inspect_photo") {
          const res = await captureAndInspectEvidence({
            expectedCategory: args.expected_category,
          });
          return {
            spokenReply: res.spokenReply,
            toolTriggered: "capture_and_inspect_photo",
          };
        }
        if (toolCall.function.name === "log_finding") {
          const res = logOfficerFinding({
            category: args.category as InspectionCategory | undefined,
            officer_summary: args.officer_summary || text,
            severity: args.severity as SeverityLevel | undefined,
          });
          return { spokenReply: res.spokenReply, toolTriggered: "log_finding" };
        }
      }
    } catch {
      // Fall through to deterministic Speak-First finding logger
    }
  }

  // 7. Default Speak-First Finding Logger (triggers Amber Missing-Photo Guardrail if no active photo!)
  const res = logOfficerFinding({
    officer_summary: text,
  });
  return { spokenReply: res.spokenReply, toolTriggered: "log_finding" };
}
