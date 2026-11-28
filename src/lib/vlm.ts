import OpenAI from "openai";
import { DEMO_PROP_PRESETS } from "./demo-props";
import type {
  InspectionCategory,
  OwnerLanguage,
  SeverityLevel,
  StandardChecklistItemId,
} from "./types";

export interface VlmInspectionResult {
  category: InspectionCategory;
  checklistItemId: StandardChecklistItemId;
  summary: string;
  detectedAnomaly: boolean;
  severity: SeverityLevel;
  bylawReference: string;
  spokenPrompt: string;
  usedLiveVlm: boolean;
}

const VALID_CHECKLIST_IDS: ReadonlySet<StandardChecklistItemId> = new Set([
  "licence_premise",
  "signboard_ads",
  "food_hygiene",
  "drainage_grease",
  "staff_ty2",
  "safety_obstruction",
]);

const VALID_SEVERITIES: ReadonlySet<SeverityLevel> = new Set([
  "COMPLIANT",
  "MINOR_BREACH",
  "CLASS_B_VIOLATION",
  "CRITICAL_HAZARD",
]);

function getVisionClient(): { client: OpenAI; model: string } | null {
  if (process.env.OPENAI_BASE_URL || process.env.OPENAI_API_KEY) {
    return {
      client: new OpenAI({
        apiKey: process.env.OPENAI_API_KEY || "sk-9router",
        ...(process.env.OPENAI_BASE_URL
          ? { baseURL: process.env.OPENAI_BASE_URL }
          : {}),
      }),
      model: process.env.OPENAI_VISION_MODEL || "ag/gemini-3.8-flash",
    };
  }
  if (process.env.GEMINI_API_KEY) {
    return {
      client: new OpenAI({
        apiKey: process.env.GEMINI_API_KEY,
        baseURL: "https://generativelanguage.googleapis.com/v1beta/openai/",
      }),
      model: process.env.GEMINI_VISION_MODEL || "gemini-2.5-flash",
    };
  }
  return null;
}

export function inferChecklistItemId(
  category: InspectionCategory,
  text?: string | null,
  explicitId?: string | null
): StandardChecklistItemId {
  if (
    explicitId &&
    VALID_CHECKLIST_IDS.has(explicitId as StandardChecklistItemId)
  ) {
    return explicitId as StandardChecklistItemId;
  }

  const hay = (text || "").toLowerCase();
  if (
    /fire|extinguisher|bomba|emergency exit|five[- ]?foot|kaki lima|walkway|sidewalk|obstruct|halang|blocked exit/.test(
      hay
    )
  ) {
    return "safety_obstruction";
  }
  if (
    /apron|headcover|hairnet|ty2|typhoid|tifoid|food handler|pengendali|attire|uniform|gloves/.test(
      hay
    )
  ) {
    return "staff_ty2";
  }
  if (
    /grease trap|perangkap minyak|floor drain|longkang|clogged|tersumbat|overflowing drain|uncovered bin|waste disposal|sampah/.test(
      hay
    )
  ) {
    return "drainage_grease";
  }
  if (
    /signboard|papan tanda|banner|bunting|streamer|advertisement|iklan|permit no|permit code|bahasa malaysia/.test(
      hay
    )
  ) {
    return "signboard_ads";
  }
  if (
    /licence|license|lesen|ssm|sundry|runcit|business class|activity class|permit premis|expired/.test(
      hay
    )
  ) {
    return "licence_premise";
  }
  if (
    /raw|poultry|chicken|food|hygiene|cockroach|lipas|rodent|pest|ambient|temperature|uncovered|kitchen|dapur|sink/.test(
      hay
    )
  ) {
    return "food_hygiene";
  }

  if (category === "LICENCE") return "licence_premise";
  if (category === "SIGNBOARD") return "signboard_ads";
  return "food_hygiene";
}

function categoryForChecklistItem(
  itemId: StandardChecklistItemId
): InspectionCategory {
  switch (itemId) {
    case "licence_premise":
      return "LICENCE";
    case "signboard_ads":
    case "safety_obstruction":
      return "SIGNBOARD";
    case "food_hygiene":
    case "drainage_grease":
    case "staff_ty2":
    default:
      return "HYGIENE";
  }
}

function defaultBylawForChecklistItem(
  itemId: StandardChecklistItemId
): string {
  switch (itemId) {
    case "licence_premise":
      return "Licensing of Trades, Businesses & Industries (WPKL) By-Laws 2016 — Sec. 3(2)";
    case "signboard_ads":
      return "Advertisement (Federal Territory) By-Laws 1982 — By-Law 5 & 8";
    case "food_hygiene":
      return "Food Hygiene Regulations 2009 — Reg. 34 & 38";
    case "drainage_grease":
      return "Street, Drainage and Building Act 1974 (Act 133) — Sec. 55 & 69";
    case "staff_ty2":
      return "Food Hygiene Regulations 2009 — Reg. 31 & 32";
    case "safety_obstruction":
      return "UBBL 1984 & Street, Drainage and Building Act 1974 (Act 133) Sec. 46";
  }
}

function parseJsonObjectFromLlm(raw: string): Record<string, unknown> {
  const cleaned = raw
    .trim()
    .replace(/^```(?:json)?\s*/i, "")
    .replace(/\s*```$/i, "")
    .trim();
  try {
    return JSON.parse(cleaned || "{}") as Record<string, unknown>;
  } catch {
    const start = cleaned.indexOf("{");
    const end = cleaned.lastIndexOf("}");
    if (start !== -1 && end > start) {
      return JSON.parse(cleaned.slice(start, end + 1)) as Record<
        string,
        unknown
      >;
    }
    return {};
  }
}

export async function inspectEvidenceFrame(params: {
  photoDataUrl: string;
  expectedCategory?: InspectionCategory;
  pitchDeg: number;
  presetHint?: InspectionCategory;
}): Promise<VlmInspectionResult> {
  // Infer likely category from pitch angle if not explicitly provided
  const inferredCategory: InspectionCategory =
    params.expectedCategory ||
    params.presetHint ||
    (params.pitchDeg >= 20
      ? "SIGNBOARD"
      : params.pitchDeg <= -20
      ? "HYGIENE"
      : "LICENCE");

  const fallbackPreset = DEMO_PROP_PRESETS[inferredCategory];
  const fallbackChecklistId = inferChecklistItemId(
    inferredCategory,
    fallbackPreset.vlmSummary
  );

  // If SVG demo prop or no live raster VLM key configured, return instant high-accuracy extraction
  const isRasterImage =
    params.photoDataUrl.startsWith("data:image/jpeg") ||
    params.photoDataUrl.startsWith("data:image/png") ||
    params.photoDataUrl.startsWith("data:image/webp");

  const vision = getVisionClient();
  if (!vision || !isRasterImage) {
    return {
      category: inferredCategory,
      checklistItemId: fallbackChecklistId,
      summary: fallbackPreset.vlmSummary,
      detectedAnomaly: fallbackPreset.vlmDetectedAnomaly,
      severity: fallbackPreset.defaultSeverity,
      bylawReference: fallbackPreset.bylawReference,
      spokenPrompt: fallbackPreset.suggestedVoicePrompt,
      usedLiveVlm: false,
    };
  }

  try {
    const stream = await vision.client.chat.completions.create({
      model: vision.model,
      temperature: 0.1,
      max_tokens: 450,
      stream: true,
      messages: [
        {
          role: "system",
          content: `You are RondaAI, a Malaysian Local Authority (PBT / DBKL / MBPJ / MBSA) premises enforcement Vision AI inspector analyzing live JPEG frames from an officer's ESP-Mosaico wearable badge.

Inspect ANY real camera image carefully for compliance or violations under Malaysian municipal premises laws across these 6 statutory checklist areas:
1. "licence_premise" (category "LICENCE"): Premise & Business Licence Display — Licensing of Trades, Businesses & Industries (WPKL) By-Laws 2016. Check DBKL/MBPJ licence validity, expiry date, visible display, and whether actual activity matches approved class (e.g. Sundry Goods / Kedai Runcit vs Restaurant hot kitchen).
2. "signboard_ads" (category "SIGNBOARD"): Signboard, Banner & Advertisement Permit — Advertisement (Federal Territory) By-Laws 1982. Check mandatory PBT/DBKL permit number, Bahasa Malaysia text prominence (must be larger/above other languages), and illegal buntings, banners, streamers, or unauthorized advertisements.
3. "food_hygiene" (category "HYGIENE"): Food Hygiene, Storage & Temperature — Food Hygiene Regulations 2009 Reg 34 & 38. Check raw/cooked food separation, uncovered food, unsafe ambient storage, pests, or unsanitary prep counters.
4. "drainage_grease" (category "HYGIENE"): Grease Trap, Floor Drain & Waste Disposal — Street, Drainage and Building Act 1974 (Act 133). Check clogged/overflowing drains, poorly maintained grease traps (perangkap minyak), stagnant dirty water, or uncovered/overflowing rubbish bins.
5. "staff_ty2" (category "HYGIENE"): Food Handler Attire & Typhoid (TY2) Cards — Food Hygiene Regulations 2009 Reg 31 & 32. Check clean aprons, headcovers/hairnets, proper footwear, and valid TY2 vaccination certificates.
6. "safety_obstruction" (category "SIGNBOARD"): Fire Safety & Five-Foot Way Obstruction — UBBL 1984 & Act 133 Sec 46. Check valid/unblocked fire extinguishers, clear emergency exits, electrical/fire hazards, and unauthorized tables, racks, or goods obstructing five-foot walkways (kaki lima).

Return ONLY raw valid JSON (no markdown fences, no commentary) with exact keys:
- "category": "LICENCE" | "SIGNBOARD" | "HYGIENE"
- "checklistItemId": "licence_premise" | "signboard_ads" | "food_hygiene" | "drainage_grease" | "staff_ty2" | "safety_obstruction"
- "summary": concise factual observation of what is actually visible in the frame (max 34 words; include any OCR licence/signboard/banner text if readable)
- "detectedAnomaly": boolean (true if a violation/breach/hazard is spotted, false if scene appears compliant)
- "severity": "COMPLIANT" | "MINOR_BREACH" | "CLASS_B_VIOLATION" | "CRITICAL_HAZARD"
- "bylawReference": exact Malaysian statute/by-law citation matching the observation
- "spokenPrompt": ultra-concise voice alert for the officer's wearable speaker (max 22 words; ask to confirm if violation spotted, or confirm compliant check).

Context: Camera pitch angle is ${params.pitchDeg} degrees (upward >=20 deg often signboard/banner; downward <=-20 deg often floor/drain/prep; eye-level often licence, counter, staff, or walkway).`,
        },
        {
          role: "user",
          content: [
            {
              type: "text",
              text: `Inspect this live premises camera frame against Malaysian PBT laws (optional context hint: ${inferredCategory}). Be accurate to what is visible in the photo. Return ONLY JSON.`,
            },
            {
              type: "image_url",
              image_url: { url: params.photoDataUrl },
            },
          ],
        },
      ],
    });

    let raw = "";
    for await (const chunk of stream) {
      raw += chunk.choices?.[0]?.delta?.content || "";
    }

    const parsed = parseJsonObjectFromLlm(raw) as Partial<VlmInspectionResult>;

    const rawChecklistId =
      typeof parsed.checklistItemId === "string"
        ? parsed.checklistItemId.trim()
        : undefined;

    const rawCategory =
      parsed.category === "LICENCE" ||
      parsed.category === "SIGNBOARD" ||
      parsed.category === "HYGIENE"
        ? parsed.category
        : undefined;

    const summary =
      typeof parsed.summary === "string" && parsed.summary.trim().length > 0
        ? parsed.summary.trim()
        : fallbackPreset.vlmSummary;

    const checklistItemId = inferChecklistItemId(
      rawCategory || inferredCategory,
      summary,
      rawChecklistId
    );

    const cat: InspectionCategory =
      rawCategory || categoryForChecklistItem(checklistItemId);

    const severity: SeverityLevel =
      typeof parsed.severity === "string" &&
      VALID_SEVERITIES.has(parsed.severity as SeverityLevel)
        ? (parsed.severity as SeverityLevel)
        : parsed.detectedAnomaly === false
        ? "COMPLIANT"
        : fallbackPreset.defaultSeverity;

    const detectedAnomaly =
      typeof parsed.detectedAnomaly === "boolean"
        ? parsed.detectedAnomaly
        : severity !== "COMPLIANT";

    return {
      category: cat,
      checklistItemId,
      summary,
      detectedAnomaly,
      severity,
      bylawReference:
        typeof parsed.bylawReference === "string" &&
        parsed.bylawReference.trim().length > 0
          ? parsed.bylawReference.trim()
          : defaultBylawForChecklistItem(checklistItemId),
      spokenPrompt:
        typeof parsed.spokenPrompt === "string" &&
        parsed.spokenPrompt.trim().length > 0
          ? parsed.spokenPrompt.trim()
          : detectedAnomaly
          ? `${checklistItemId.replace(/_/g, " ")} breach detected. Confirm to lock evidence?`
          : `Inspection frame looks compliant under ${cat.toLowerCase()}. Ready for next check.`,
      usedLiveVlm: true,
    };
  } catch (error) {
    console.warn("[RondaAI VLM fallback]:", error);
    return {
      category: inferredCategory,
      checklistItemId: fallbackChecklistId,
      summary: fallbackPreset.vlmSummary,
      detectedAnomaly: fallbackPreset.vlmDetectedAnomaly,
      severity: fallbackPreset.defaultSeverity,
      bylawReference: fallbackPreset.bylawReference,
      spokenPrompt: fallbackPreset.suggestedVoicePrompt,
      usedLiveVlm: false,
    };
  }
}

function buildFallbackMultilingualReadout(params: {
  language: OwnerLanguage;
  findingsSummary: string;
  premisesName: string;
}): string {
  const cleanSummary = params.findingsSummary.trim();
  const hasSpecific =
    cleanSummary.length > 0 &&
    !/no violations recorded yet/i.test(cleanSummary);

  switch (params.language) {
    case "BM":
      return hasSpecific
        ? `Selamat sejahtera kepada pemilik ${params.premisesName}. Pemeriksaan DBKL hari ini merekodkan penemuan berikut berserta bukti gambar: ${cleanSummary}. Sila lengkapkan tindakan pembetulan dalam tempoh 14 hari mengikut notis rasmi bagi mengelakkan kompaun lanjut.`
        : `Selamat sejahtera kepada pemilik ${params.premisesName}. Pemeriksaan premis DBKL hari ini telah dijalankan dengan pemantauan lesen premis, papan tanda, kebersihan makanan, perangkap minyak dan keselamatan kaki lima. Sila kekalkan pematuhan dan simpan salinan rekod pemeriksaan ini.`;
    case "ZH":
      return hasSpecific
        ? `您好，${params.premisesName} 的店主。今日市政局（DBKL）例行检查已记录以下附带现场照片的违规事项：${cleanSummary}。请您在正式通知书签发后的14天整改期内完成整改，以免面对进一步罚款或执法行动。`
        : `您好，${params.premisesName} 的店主。今日市政局（DBKL）已完成营业执照、招牌准证、后厨卫生、隔油池排水及五脚基安全巡查。请继续保持符合马来西亚地方政府条例的良好标准。`;
    case "TA":
      return hasSpecific
        ? `வணக்கம் ${params.premisesName} உரிமையாளர். இன்றைய நகராட்சி (DBKL) ஆய்வில் புகைப்பட ஆதாரத்துடன் பதிவு செய்யப்பட்ட குறைபாடுகள்: ${cleanSummary}. மேலும் அபராதம் தவிர்க்க, அதிகாரப்பூர்வ அறிவிப்பின்படி 14 நாட்களுக்குள் இவற்றை சரிசெய்யவும்.`
        : `வணக்கம் ${params.premisesName} உரிமையாளர். இன்றைய நகராட்சி (DBKL) வணிக உரிமம், விளம்பரப் பலகை, உணவு சுகாதாரம் மற்றும் பாதுகாப்பு ஆய்வு நிறைவடைந்துள்ளது. தொடர்ந்து விதிமுறைகளைப் பின்பற்றவும்.`;
    case "EN":
    default:
      return hasSpecific
        ? `Good day to the owner of ${params.premisesName}. Today's municipal PBT inspection recorded the following photo-verified findings: ${cleanSummary}. Please complete all rectification steps within 14 days as stated on your official notice to avoid further compound penalties.`
        : `Good day to the owner of ${params.premisesName}. Today's municipal PBT premises inspection has been completed across business licensing, signboard compliance, food hygiene, drainage, and walkway safety. Please maintain full compliance with Malaysian local council by-laws.`;
  }
}

export async function generateMultilingualOwnerReadout(params: {
  language: OwnerLanguage;
  findingsSummary: string;
  premisesName: string;
}): Promise<{
  language: OwnerLanguage;
  text: string;
  usedLiveLlm: boolean;
}> {
  const fallback = buildFallbackMultilingualReadout(params);
  const vision = getVisionClient();
  if (!vision) {
    return { language: params.language, text: fallback, usedLiveLlm: false };
  }

  const languageLabels: Record<OwnerLanguage, string> = {
    EN: "clear, polite Malaysian English",
    BM: "clear, polite Bahasa Melayu (Malay)",
    ZH: "clear, polite Simplified Mandarin Chinese (中文)",
    TA: "clear, polite Tamil (தமிழ்)",
  };

  try {
    const stream = await vision.client.chat.completions.create({
      model: vision.model,
      temperature: 0.25,
      max_tokens: 320,
      stream: true,
      messages: [
        {
          role: "system",
          content: `You are RondaAI, a respectful Malaysian City Council (DBKL / PBT) liaison translator speaking directly to a shop owner who may not be fluent in Malay.
Write ONLY in ${languageLabels[params.language]}.
Rules:
- Address the owner of "${params.premisesName}" politely.
- Plainly explain the exact recorded inspection findings in everyday language (translate technical Malaysian bylaw terms clearly).
- Clearly state the 14-day rectification steps to resolve any recorded violations (or commend them briefly if no violations are recorded).
- Output 2 to 4 natural spoken sentences suitable for direct Text-to-Speech readout. No markdown, no bullet points, no quotes, no prefacing labels.`,
        },
        {
          role: "user",
          content: `Premises: ${params.premisesName}
Target language: ${params.language}
Recorded inspection findings: ${params.findingsSummary || "No violations recorded yet; routine compliance check in progress."}`,
        },
      ],
    });

    let raw = "";
    for await (const chunk of stream) {
      raw += chunk.choices?.[0]?.delta?.content || "";
    }
    const cleaned = raw
      .replace(/^["'`]+|["'`]+$/g, "")
      .replace(/\s+/g, " ")
      .trim();

    if (!cleaned) {
      return { language: params.language, text: fallback, usedLiveLlm: false };
    }

    return {
      language: params.language,
      text: cleaned,
      usedLiveLlm: true,
    };
  } catch (error) {
    console.warn("[RondaAI Owner Readout fallback]:", error);
    return {
      language: params.language,
      text: fallback,
      usedLiveLlm: false,
    };
  }
}
