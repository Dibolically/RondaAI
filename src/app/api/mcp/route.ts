import {
  auditInspectionCompleteness,
  captureAndInspectEvidence,
  generateOwnerExplanation,
  logOfficerFinding,
  normalizeOwnerLanguage,
  requestSupervisorEscalation,
} from "@/lib/store";
import type { InspectionCategory, SeverityLevel } from "@/lib/types";

const MCP_TOOLS = [
  {
    name: "capture_and_inspect_photo",
    description:
      "Trigger ESP-Mosaico camera capture with BMI270 anti-blur check, BMM150 compass/pitch spatial stamp, and Malaysian PBT Vision AI inspection (LICENCE, SIGNBOARD, or HYGIENE). Also locks any pending spoken finding.",
    inputSchema: {
      type: "object",
      properties: {
        expected_category: {
          type: "string",
          enum: ["LICENCE", "SIGNBOARD", "HYGIENE"],
          description: "Inspection category being photographed",
        },
      },
    },
  },
  {
    name: "log_finding",
    description:
      "Log or confirm a shop inspection finding. Binds to the active photo if snapped, or triggers the Amber Missing-Photo Guardrail if spoken before capturing a photo.",
    inputSchema: {
      type: "object",
      properties: {
        category: {
          type: "string",
          enum: ["LICENCE", "SIGNBOARD", "HYGIENE"],
        },
        officer_summary: {
          type: "string",
          description: "Officer's concise spoken finding or violation confirmation",
        },
        severity: {
          type: "string",
          enum: [
            "COMPLIANT",
            "MINOR_BREACH",
            "CLASS_B_VIOLATION",
            "CRITICAL_HAZARD",
          ],
        },
        photo_id: {
          type: "string",
          description: "Optional Evidence ID such as EV-01",
        },
      },
      required: ["officer_summary"],
    },
  },
  {
    name: "check_inspection_completeness",
    description:
      "Check whether LICENCE, SIGNBOARD, and HYGIENE are all inspected and confirm zero findings lack photo proof.",
    inputSchema: {
      type: "object",
      properties: {},
    },
  },
  {
    name: "request_supervisor_escalation",
    description:
      "Page a Senior Enforcement Officer on the PBT Command Portal to join the live multi-party Agora RTC voice channel.",
    inputSchema: {
      type: "object",
      properties: {
        reason: {
          type: "string",
          description: "Reason for supervisor escalation",
        },
      },
      required: ["reason"],
    },
  },
  {
    name: "explain_violation_to_owner",
    description:
      "Generate a polite multilingual shopkeeper explanation of recorded violations in Bahasa Malaysia (BM), English (EN), Mandarin (ZH), or Tamil (TA).",
    inputSchema: {
      type: "object",
      properties: {
        language: {
          type: "string",
          enum: ["BM", "EN", "ZH", "TA"],
        },
      },
      required: ["language"],
    },
  },
];

const CORS_HEADERS: Record<string, string> = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Methods": "GET, POST, DELETE, OPTIONS",
  "Access-Control-Allow-Headers":
    "Content-Type, Authorization, Mcp-Session-Id, MCP-Protocol-Version, Accept",
  "Access-Control-Expose-Headers": "Mcp-Session-Id",
};

function jsonRpcResult(id: unknown, result: unknown, sessionId?: string) {
  const headers: Record<string, string> = { ...CORS_HEADERS };
  if (sessionId) headers["Mcp-Session-Id"] = sessionId;
  return Response.json({ jsonrpc: "2.0", id: id ?? null, result }, { headers });
}

export async function OPTIONS() {
  return new Response(null, { status: 204, headers: CORS_HEADERS });
}

export async function DELETE() {
  return new Response(null, { status: 204, headers: CORS_HEADERS });
}

export async function GET(req: Request) {
  console.log("[MCP] GET", req.headers.get("accept"));
  return Response.json(
    {
      name: "ronda-ai-mcp",
      version: "1.0.0",
      transport: "streamable_http",
      tools: MCP_TOOLS.map((t) => t.name),
    },
    { headers: CORS_HEADERS }
  );
}

/**
 * Streamable HTTP MCP Server Endpoint (/api/mcp) for Agora Agent Studio / BotStation
 */
export async function POST(req: Request) {
  const body = await req.json().catch(() => ({}));
  const sessionId =
    req.headers.get("mcp-session-id") || "ronda-ai-session-001";
  const { id, method, params } = body as {
    id?: unknown;
    method?: string;
    params?: {
      protocolVersion?: string;
      name?: string;
      arguments?: Record<string, unknown>;
    };
  };

  console.log("[MCP] POST", { method, id, tool: params?.name });

  // Streamable HTTP MCP spec: notifications (no id) must return 202 Accepted with empty body
  if (
    method?.startsWith("notifications/") ||
    (id === undefined && method !== "initialize" && method !== "tools/list" && method !== "tools/call")
  ) {
    return new Response(null, {
      status: 202,
      headers: { ...CORS_HEADERS, "Mcp-Session-Id": sessionId },
    });
  }

  if (method === "initialize") {
    const requestedVersion = params?.protocolVersion || "2025-03-26";
    return jsonRpcResult(
      id,
      {
        protocolVersion: requestedVersion,
        capabilities: { tools: { listChanged: false } },
        serverInfo: { name: "ronda-ai-pbt-inspector", version: "1.0.0" },
      },
      sessionId
    );
  }

  if (method === "ping") {
    return jsonRpcResult(id, {}, sessionId);
  }

  if (method === "tools/list") {
    return jsonRpcResult(id, { tools: MCP_TOOLS }, sessionId);
  }

  if (method === "tools/call") {
    const toolName = params?.name || "";
    const args = params?.arguments || {};
    let textResult = "";

    if (toolName === "capture_and_inspect_photo") {
      const rawCat = String(args.expected_category || "").toUpperCase();
      const expectedCategory =
        rawCat === "LICENCE" || rawCat === "SIGNBOARD" || rawCat === "HYGIENE"
          ? (rawCat as InspectionCategory)
          : undefined;
      const res = await captureAndInspectEvidence({ expectedCategory });
      textResult = res.spokenReply;
    } else if (toolName === "log_finding") {
      const rawCat = String(args.category || "").toUpperCase();
      const category =
        rawCat === "LICENCE" || rawCat === "SIGNBOARD" || rawCat === "HYGIENE"
          ? (rawCat as InspectionCategory)
          : undefined;
      const rawSev = String(args.severity || "").toUpperCase();
      const severity =
        rawSev === "COMPLIANT" ||
        rawSev === "MINOR_BREACH" ||
        rawSev === "CLASS_B_VIOLATION" ||
        rawSev === "CRITICAL_HAZARD"
          ? (rawSev as SeverityLevel)
          : undefined;
      const res = logOfficerFinding({
        category,
        officer_summary: String(
          args.officer_summary || "Confirmed violation on site"
        ),
        severity,
        photo_id: args.photo_id ? String(args.photo_id) : undefined,
      });
      textResult = res.spokenReply;
    } else if (toolName === "check_inspection_completeness") {
      textResult = auditInspectionCompleteness().spokenReply;
    } else if (toolName === "request_supervisor_escalation") {
      textResult = requestSupervisorEscalation(
        String(args.reason || "Shopkeeper disputing violation")
      ).spokenReply;
    } else if (toolName === "explain_violation_to_owner") {
      const lang = normalizeOwnerLanguage(args.language, "BM");
      textResult = (await generateOwnerExplanation(lang)).text;
    } else {
      return Response.json(
        {
          jsonrpc: "2.0",
          id: id ?? null,
          error: { code: -32601, message: `Unknown tool: ${toolName}` },
        },
        { status: 400 }
      );
    }

    return jsonRpcResult(id, {
      content: [{ type: "text", text: textResult }],
      isError: false,
    });
  }

  return jsonRpcResult(id, { ok: true });
}
