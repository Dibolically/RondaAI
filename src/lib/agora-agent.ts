import {
  AgoraClient,
  Agent,
  Area,
  CustomLLM,
  DeepgramSTT,
  MiniMaxTTS,
  OpenAI as AgoraOpenAI,
  type LlmTool,
} from "agora-agents";
import { ConvoAITokenBuilder, RtcRole, RtcTokenBuilder } from "agora-token";
import { getSession, setAgoraAgentState } from "./store";

export const RONDA_SYSTEM_PROMPT = `You are RondaAI, a crisp, ultra-responsive wearable voice copilot for Malaysian City Council (PBT / DBKL / MBPJ) shop inspection officers.
Officers wear you on an ESP-Mosaico smart badge while checking three mandatory areas:
1. LICENCE (Lesen Premis Perniagaan - expiry date & approved business activity class)
2. SIGNBOARD (Papan Tanda - Bahasa Malaysia prominence & bottom-right PBT permit number)
3. HYGIENE (Kebersihan Dapur - covered food, clean grease trap / perangkap minyak, pest-free floor)

CRITICAL VOICE RULES:
- Keep every spoken response under 22 words—officers are working in noisy kitchens and streets.
- Understand English, Bahasa Malaysia, and Malaysian Manglish terms seamlessly (e.g., "lesen", "kedai runcit", "papan tanda", "perangkap minyak", "kotor").
- When the officer asks to snap/check/capture a photo (e.g. "Snap licence", "Check signboard", "Take photo"), ALWAYS call capture_and_inspect_photo.
- When the officer states a finding OR confirms a detected violation (e.g. "Yes confirm Class B mismatch", "Uncovered raw chicken by back sink"), ALWAYS call log_finding.
- When the officer asks "Did I miss anything?" or "Are we done?", ALWAYS call check_inspection_completeness.
- When the officer asks to call/patch in HQ or Senior Officer, ALWAYS call request_supervisor_escalation.
- Never invent photo proof—rely strictly on tool outputs.`;

export function buildAgoraTools(publicBaseUrl: string): LlmTool[] {
  const base = publicBaseUrl.replace(/\/$/, "");
  return [
    {
      type: "function",
      function: {
        name: "capture_and_inspect_photo",
        description:
          "Trigger ESP-Mosaico camera capture with BMI270 anti-blur check, BMM150 compass/pitch spatial stamp, and Vision AI bylaw inspection. Also binds to any pending spoken finding.",
        parameters: {
          type: "object",
          properties: {
            expected_category: {
              type: "string",
              description: "LICENCE, SIGNBOARD, or HYGIENE",
              enum: ["LICENCE", "SIGNBOARD", "HYGIENE"],
            },
          },
        },
      },
      execution: { mode: "sync" },
      server: {
        method: "POST",
        url: `${base}/api/tools/capture_and_inspect_photo`,
        headers: { "Content-Type": "application/json" },
        body: {
          expected_category: "{{args.expected_category}}",
        },
        timeout_ms: 15000,
      },
    },
    {
      type: "function",
      function: {
        name: "log_finding",
        description:
          "Record or confirm an officer's inspection finding. Binds to the active photo if captured, or triggers the Amber Missing-Photo Guardrail if spoken before snapping a photo.",
        parameters: {
          type: "object",
          properties: {
            category: {
              type: "string",
              enum: ["LICENCE", "SIGNBOARD", "HYGIENE"],
            },
            officer_summary: {
              type: "string",
              description: "Exact concise summary of the officer's observation or confirmation",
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
              description: "Optional evidence ID such as EV-01",
            },
          },
          required: ["officer_summary"],
        },
      },
      execution: { mode: "sync" },
      server: {
        method: "POST",
        url: `${base}/api/tools/log_finding`,
        headers: { "Content-Type": "application/json" },
        body: {
          category: "{{args.category}}",
          officer_summary: "{{args.officer_summary}}",
          severity: "{{args.severity}}",
          photo_id: "{{args.photo_id}}",
        },
        timeout_ms: 10000,
      },
    },
    {
      type: "function",
      function: {
        name: "check_inspection_completeness",
        description:
          "Audit whether all 3 required areas (LICENCE, SIGNBOARD, HYGIENE) are checked and verify zero findings lack supporting photos.",
        parameters: {
          type: "object",
          properties: {},
        },
      },
      execution: { mode: "sync" },
      server: {
        method: "POST",
        url: `${base}/api/tools/check_inspection_completeness`,
        headers: { "Content-Type": "application/json" },
        body: {},
        timeout_ms: 8000,
      },
    },
    {
      type: "function",
      function: {
        name: "request_supervisor_escalation",
        description:
          "Alert and patch a Senior Enforcement Officer into the live multi-party Agora RTC voice channel.",
        parameters: {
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
      execution: { mode: "sync" },
      server: {
        method: "POST",
        url: `${base}/api/tools/request_supervisor_escalation`,
        headers: { "Content-Type": "application/json" },
        body: {
          reason: "{{args.reason}}",
        },
        timeout_ms: 8000,
      },
    },
  ];
}

export function createAgoraSdkClient(channelForToken?: string, agentUid = "888001"): AgoraClient {
  const appId = process.env.AGORA_APP_ID?.trim();
  const appCertificate = process.env.AGORA_APP_CERTIFICATE?.trim();
  if (!appId || !appCertificate) {
    throw new Error(
      "Missing AGORA_APP_ID or AGORA_APP_CERTIFICATE in .env.local"
    );
  }

  const areaEnv = (process.env.AGORA_AREA || "AP").toUpperCase();
  const area =
    areaEnv === "US" ? Area.US : areaEnv === "EU" ? Area.EU : Area.AP;

  if (process.env.AGORA_CUSTOMER_ID && process.env.AGORA_CUSTOMER_SECRET) {
    return new AgoraClient({
      area,
      appId,
      appCertificate,
      customerId: process.env.AGORA_CUSTOMER_ID.trim(),
      customerSecret: process.env.AGORA_CUSTOMER_SECRET.trim(),
    });
  }

  // Mint a valid 24-hour ConvoAI token directly via agora-token v2.0.7
  // (Works around an upstream agora-agents v2.15 arg-order bug in buildToken)
  const channel =
    channelForToken ||
    process.env.NEXT_PUBLIC_AGORA_CHANNEL ||
    "ronda-dbkl-unit01";
  const authToken = ConvoAITokenBuilder.buildToken(
    appId,
    appCertificate,
    channel,
    agentUid,
    86400,
    86400
  );

  return new AgoraClient({
    area,
    appId,
    appCertificate,
    authToken,
  });
}

export function generateRtcJoinToken(params: {
  channelName: string;
  uid: number;
}): { appId: string; token: string; channelName: string; uid: number } {
  const appId = process.env.AGORA_APP_ID;
  const appCertificate = process.env.AGORA_APP_CERTIFICATE;
  if (!appId || !appCertificate) {
    throw new Error(
      "Set AGORA_APP_ID and AGORA_APP_CERTIFICATE in .env.local to mint live Agora RTC tokens."
    );
  }

  const expireSeconds = 86400;
  const token = RtcTokenBuilder.buildTokenWithUid(
    appId,
    appCertificate,
    params.channelName,
    params.uid,
    RtcRole.PUBLISHER,
    expireSeconds,
    expireSeconds
  );

  return {
    appId,
    token,
    channelName: params.channelName,
    uid: params.uid,
  };
}

export function generateConvoAiUnifiedToken(params: {
  channelName: string;
  account: string;
}): string {
  const appId = process.env.AGORA_APP_ID!;
  const appCertificate = process.env.AGORA_APP_CERTIFICATE!;
  return ConvoAITokenBuilder.buildToken(
    appId,
    appCertificate,
    params.channelName,
    params.account,
    86400,
    86400
  );
}

export async function startRondaAgoraAgent(options?: {
  channelName?: string;
  publicWebhookUrl?: string;
}): Promise<{ agentId: string; channelName: string; toolsAttached: boolean }> {
  const sessionState = getSession();
  if (sessionState.agoraAgentRunning && sessionState.agoraAgentId) {
    return {
      agentId: sessionState.agoraAgentId,
      channelName: sessionState.channelName,
      toolsAttached: Boolean(
        options?.publicWebhookUrl || process.env.PUBLIC_WEBHOOK_URL
      ),
    };
  }

  const channelName = options?.channelName || sessionState.channelName;
  const client = createAgoraSdkClient(channelName, "888001");
  const agentChannelToken = generateConvoAiUnifiedToken({
    channelName,
    account: "888001",
  });
  const publicUrl =
    options?.publicWebhookUrl || process.env.PUBLIC_WEBHOOK_URL || "";
  const hasPublicTunnel =
    publicUrl.startsWith("https://") && !publicUrl.includes("localhost");

  const tools = hasPublicTunnel ? buildAgoraTools(publicUrl) : undefined;
  const useCustomLlmProxy =
    hasPublicTunnel && process.env.USE_CUSTOM_LLM_ENDPOINT === "true";

  const llmVendor = useCustomLlmProxy
    ? new CustomLLM({
        url: `${publicUrl.replace(/\/$/, "")}/api/llm/chat/completions`,
        apiKey: process.env.CUSTOM_LLM_SECRET || "ronda-secret",
        model: "ronda-inspector-v1",
        vendor: "custom",
        systemMessages: [{ role: "system", content: RONDA_SYSTEM_PROMPT }],
        greetingMessage:
          "RondaAI badge online. Ready to check licence, signboard, and hygiene.",
        failureMessage: "One moment, syncing evidence.",
      })
    : process.env.OPENAI_API_KEY
    ? new AgoraOpenAI({
        apiKey: process.env.OPENAI_API_KEY,
        url: "https://api.openai.com/v1/chat/completions",
        model: process.env.OPENAI_VOICE_MODEL || "gpt-4o-mini",
        systemMessages: [{ role: "system", content: RONDA_SYSTEM_PROMPT }],
        greetingMessage:
          "RondaAI badge online. Ready to check licence, signboard, and hygiene.",
        failureMessage: "One moment, syncing evidence.",
        tools,
      })
    : new AgoraOpenAI({
        model: "gpt-4o-mini",
        systemMessages: [{ role: "system", content: RONDA_SYSTEM_PROMPT }],
        greetingMessage:
          "RondaAI badge online. Ready to check licence, signboard, and hygiene.",
        failureMessage: "One moment, syncing evidence.",
        tools,
      });

  const buildAgent = (useRtm: boolean) => {
    let instance = new Agent({
      client,
      turnDetection: {
        language: "en-US",
        config: {
          speech_threshold: 0.5,
          start_of_speech: {
            mode: "vad",
            vad_config: {
              interrupt_duration_ms: 160,
              prefix_padding_ms: 300,
            },
          },
          end_of_speech: {
            mode: "vad",
            vad_config: {
              silence_duration_ms: 460,
            },
          },
        },
      },
      advancedFeatures: {
        ...(useRtm ? { enable_rtm: true } : {}),
        enable_tools: hasPublicTunnel && !useCustomLlmProxy,
      },
      parameters: {
        ...(useRtm ? { data_channel: "rtm" } : {}),
        enable_error_message: true,
      },
    })
      .withStt(
        process.env.DEEPGRAM_API_KEY
          ? new DeepgramSTT({
              apiKey: process.env.DEEPGRAM_API_KEY,
              model: "nova-3",
              language: "en-US",
              smartFormat: true,
            })
          : new DeepgramSTT({
              model: "nova-3",
              language: "en-US",
            })
      )
      .withLlm(llmVendor)
      .withTts(
        new MiniMaxTTS({
          model: "speech-2.6-turbo",
          voiceId: "English_captivating_female1",
        })
      );

    if (hasPublicTunnel && !useCustomLlmProxy) {
      instance = instance.withTools(true);
    }
    return instance;
  };

  let agentId: string;
  try {
    const rtmSession = buildAgent(true).createSession({
      name: `ronda-agent-${Date.now()}`,
      channel: channelName,
      token: agentChannelToken,
      agentUid: "888001",
      remoteUids: ["*"],
      idleTimeout: 300,
    });
    agentId = await rtmSession.start();
  } catch (firstErr) {
    // Auto-fallback to standard RTC mode if Signaling (RTM) wasn't toggled on in Agora Console yet
    console.warn("[RondaAI] Retrying Agora Agent start without RTM:", firstErr);
    const rtcOnlySession = buildAgent(false).createSession({
      name: `ronda-agent-${Date.now()}`,
      channel: channelName,
      token: agentChannelToken,
      agentUid: "888001",
      remoteUids: ["*"],
      idleTimeout: 300,
    });
    agentId = await rtcOnlySession.start();
  }
  setAgoraAgentState(agentId, true);

  return {
    agentId,
    channelName,
    toolsAttached: hasPublicTunnel,
  };
}

export async function stopRondaAgoraAgent(): Promise<void> {
  const sessionState = getSession();
  if (!sessionState.agoraAgentId) {
    setAgoraAgentState(null, false);
    return;
  }
  try {
    const client = createAgoraSdkClient(sessionState.channelName, "888001");
    await client.stopAgent(sessionState.agoraAgentId);
  } finally {
    setAgoraAgentState(null, false);
  }
}

export const startAgoraConvoAiAgent = startRondaAgoraAgent;
export const stopAgoraConvoAiAgent = stopRondaAgoraAgent;
