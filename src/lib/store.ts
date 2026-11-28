import crypto from "crypto";
import {
  DEMO_PROP_PRESETS,
  getCardinalDirection,
  getPitchAngleLabel,
  inferBylawForCategory,
} from "./demo-props";
import type {
  ActivityEvent,
  BadgeHudState,
  DeviceInfo,
  EvidenceRecord,
  HapticPattern,
  InspectionCategory,
  InspectionSession,
  OwnerLanguage,
  SeverityLevel,
  SpatialProof,
  StandardChecklistItem,
  StandardChecklistItemId,
  StandardChecklistStatus,
} from "./types";
import {
  generateMultilingualOwnerReadout,
  inferChecklistItemId,
  inspectEvidenceFrame,
} from "./vlm";

type Listener = (session: InspectionSession) => void;

interface RondaGlobalStore {
  session: InspectionSession;
  listeners: Set<Listener>;
  latestUploadedFrame: {
    photoDataUrl: string;
    spatialProof: SpatialProof;
    presetHint?: InspectionCategory;
    capturedAt: number;
  } | null;
}

const DEVICE_ONLINE_TTL_MS = 120_000;

function formatTimeMyt(date = new Date()): string {
  return date.toLocaleTimeString("en-MY", {
    hour: "2-digit",
    minute: "2-digit",
    second: "2-digit",
    hour12: false,
  });
}

function makeHash(payload: string): string {
  return crypto
    .createHash("sha256")
    .update(payload)
    .digest("hex")
    .slice(0, 12)
    .toUpperCase();
}

export function createStandardChecklist(): StandardChecklistItem[] {
  return [
    {
      id: "licence_premise",
      code: "PBT-01",
      category: "LICENCE",
      title: "Premise & Business Licence Display",
      shortTitle: "Licence",
      malayTitle: "Lesen Premis & Perniagaan",
      lawRef:
        "Licensing of Trades, Businesses & Industries (WPKL) By-Laws 2016",
      description:
        "Valid licence prominently displayed; approved activity class matches operation.",
      status: "PENDING",
    },
    {
      id: "signboard_ads",
      code: "PBT-02",
      category: "SIGNBOARD",
      title: "Signboard, Banner & Advertisement Permit",
      shortTitle: "Signboard",
      malayTitle: "Permit Papan Tanda & Iklan",
      lawRef: "Advertisement (Federal Territory) By-Laws 1982",
      description:
        "PBT permit no. visible, Bahasa Malaysia prominence observed, no illegal buntings/banners.",
      status: "PENDING",
    },
    {
      id: "food_hygiene",
      code: "PBT-03",
      category: "HYGIENE",
      title: "Food Hygiene, Storage & Temperature",
      shortTitle: "Food Hygiene",
      malayTitle: "Kebersihan, Penyimpanan & Suhu Makanan",
      lawRef: "Food Hygiene Regulations 2009 Reg 34 & 38",
      description:
        "Raw/cooked separation, covered food storage, safe holding temperature, pest-free prep.",
      status: "PENDING",
    },
    {
      id: "drainage_grease",
      code: "PBT-04",
      category: "HYGIENE",
      title: "Grease Trap, Floor Drain & Waste Disposal",
      shortTitle: "Drain/Grease",
      malayTitle: "Perangkap Minyak, Longkang & Sisa",
      lawRef: "Street, Drainage and Building Act 1974 (Act 133)",
      description:
        "Unclogged floor drains, maintained grease trap (perangkap minyak), covered waste bins.",
      status: "PENDING",
    },
    {
      id: "staff_ty2",
      code: "PBT-05",
      category: "HYGIENE",
      title: "Food Handler Attire & Typhoid (TY2) Cards",
      shortTitle: "Staff TY2",
      malayTitle: "Pakaian Pengendali & Kad Tifoid (TY2)",
      lawRef: "Food Hygiene Regulations 2009 Reg 31 & 32",
      description:
        "Clean aprons, headcovers, proper footwear, and valid TY2 anti-typhoid vaccination cards.",
      status: "PENDING",
    },
    {
      id: "safety_obstruction",
      code: "PBT-06",
      category: "SIGNBOARD",
      title: "Fire Safety & Five-Foot Way Obstruction",
      shortTitle: "Fire/Kaki5",
      malayTitle: "Keselamatan Kebakaran & Halangan Kaki Lima",
      lawRef: "UBBL 1984 & Act 133 Sec 46",
      description:
        "Valid fire extinguisher, unobstructed emergency exits, clear five-foot walkway (kaki lima).",
      status: "PENDING",
    },
  ];
}

function createDefaultDeviceInfo(): DeviceInfo {
  return {
    ip: "",
    ssid: "",
    volume: 80,
    language: "EN",
    firmware: "ESP-Mosaico S31",
    lastSeenAt: 0,
  };
}

function createInitialSession(preserveDevice?: {
  deviceInfo: DeviceInfo;
  deviceOnline: boolean;
  latestLivePreviewUrl: string | null;
  latestLivePreviewAt: number;
}): InspectionSession {
  const channelName =
    process.env.NEXT_PUBLIC_AGORA_CHANNEL || "ronda-dbkl-unit01";
  const agoraConfigured = Boolean(
    process.env.AGORA_APP_ID && process.env.AGORA_APP_CERTIFICATE
  );

  return {
    sessionId: `INSP-${new Date().toISOString().slice(0, 10).replace(/-/g, "")}-042`,
    premisesName: "Restoran Maju Jaya",
    premisesAddress:
      "No. 28, Jalan Tun Sambanthan, Brickfields, 50470 Kuala Lumpur",
    licenceNumber: "DBKL.JPPP/PR01/09821-2026",
    officerName: "Insp. Razif Ahmad",
    officerBadgeId: "DBKL-ENF-219",
    councilName: "Dewan Bandaraya Kuala Lumpur (DBKL)",
    startedAt: formatTimeMyt(),
    channelName,
    agoraAgentId: null,
    agoraAgentRunning: false,
    agoraConfigured,
    badgeHud: "RING_HUD",
    badgeBanner: "READY · PATROL ACTIVE",
    badgeSubtext: "Tap SNAP or speak finding hands-free",
    lastHaptic: "NONE",
    lastHapticAt: Date.now(),
    activeEvidenceId: null,
    supervisorRequested: false,
    supervisorReason: null,
    supervisorConnected: false,
    ownerExplanationLang: null,
    ownerExplanationText: null,
    lastOwnerReadout: null,
    latestLivePreviewUrl: preserveDevice?.latestLivePreviewUrl ?? null,
    latestLivePreviewAt: preserveDevice?.latestLivePreviewAt ?? 0,
    deviceOnline: preserveDevice?.deviceOnline ?? false,
    deviceInfo: preserveDevice?.deviceInfo ?? createDefaultDeviceInfo(),
    checklist: {
      LICENCE: {
        category: "LICENCE",
        label: "Shop Licence",
        malayLabel: "Lesen Premis",
        checked: false,
        compliant: null,
        evidenceIds: [],
      },
      SIGNBOARD: {
        category: "SIGNBOARD",
        label: "Signboard Permit",
        malayLabel: "Papan Tanda",
        checked: false,
        compliant: null,
        evidenceIds: [],
      },
      HYGIENE: {
        category: "HYGIENE",
        label: "Premises Hygiene",
        malayLabel: "Kebersihan Dapur",
        checked: false,
        compliant: null,
        evidenceIds: [],
      },
    },
    standardChecklist: createStandardChecklist(),
    evidence: [],
    activityLog: [
      {
        id: "EVT-INIT",
        timestamp: formatTimeMyt(),
        actor: "ESP_MOSAICO",
        message:
          "ESP-Mosaico Wearable Badge initialized (OV3640 Camera · BMI270 IMU · BMM150 Compass · 6-Point Malaysian PBT Checklist ready).",
        level: "info",
      },
    ],
    latestSensorTelemetry: {
      compassDeg: 48,
      compassCardinal: "NE",
      pitchDeg: 4,
      rollDeg: 0,
      angleLabel: "Eye-Level (+4° Wall/Counter)",
      gyroRms: 0.11,
      blurCheck: "PASS",
    },
  };
}

const globalForRonda = globalThis as unknown as {
  __RONDA_STORE__?: RondaGlobalStore;
};

if (!globalForRonda.__RONDA_STORE__) {
  globalForRonda.__RONDA_STORE__ = {
    session: createInitialSession(),
    listeners: new Set(),
    latestUploadedFrame: null,
  };
}

const store = globalForRonda.__RONDA_STORE__;

function ensureSessionSchema(session: InspectionSession) {
  if (!Array.isArray(session.standardChecklist) || session.standardChecklist.length === 0) {
    session.standardChecklist = createStandardChecklist();
  }
  if (!session.deviceInfo) {
    session.deviceInfo = createDefaultDeviceInfo();
  }
  if (typeof session.deviceOnline !== "boolean") {
    session.deviceOnline = false;
  }
  if (session.latestLivePreviewUrl === undefined) {
    session.latestLivePreviewUrl = null;
  }
  if (typeof session.latestLivePreviewAt !== "number") {
    session.latestLivePreviewAt = 0;
  }
  if (session.lastOwnerReadout === undefined) {
    session.lastOwnerReadout = null;
  }
  // Auto-refresh online status based on heartbeat TTL
  if (
    session.deviceInfo.lastSeenAt > 0 &&
    Date.now() - session.deviceInfo.lastSeenAt > DEVICE_ONLINE_TTL_MS
  ) {
    session.deviceOnline = false;
  }
  session.agoraConfigured = Boolean(
    process.env.AGORA_APP_ID && process.env.AGORA_APP_CERTIFICATE
  );
}

function notifyListeners() {
  ensureSessionSchema(store.session);
  for (const listener of store.listeners) {
    try {
      listener(store.session);
    } catch {
      // Ignore stale SSE listener errors
    }
  }
}

export function getSession(): InspectionSession {
  ensureSessionSchema(store.session);
  return store.session;
}

export function subscribeSession(listener: Listener): () => void {
  store.listeners.add(listener);
  return () => {
    store.listeners.delete(listener);
  };
}

export function addActivity(
  actor: ActivityEvent["actor"],
  message: string,
  level: ActivityEvent["level"] = "info"
) {
  store.session.activityLog = [
    {
      id: `EVT-${Date.now()}-${Math.random().toString(36).slice(2, 6)}`,
      timestamp: formatTimeMyt(),
      actor,
      message,
      level,
    },
    ...store.session.activityLog,
  ].slice(0, 50);
  notifyListeners();
}

function setBadgeState(
  hud: BadgeHudState,
  banner: string,
  subtext: string,
  haptic: HapticPattern = "NONE"
) {
  store.session.badgeHud = hud;
  store.session.badgeBanner = banner;
  store.session.badgeSubtext = subtext;
  if (haptic !== "NONE") {
    store.session.lastHaptic = haptic;
    store.session.lastHapticAt = Date.now();
  }
}

function recomputeChecklist() {
  ensureSessionSchema(store.session);
  const cats: InspectionCategory[] = ["LICENCE", "SIGNBOARD", "HYGIENE"];
  for (const cat of cats) {
    const lockedItems = store.session.evidence.filter(
      (e) => e.category === cat && e.status === "LOCKED"
    );
    store.session.checklist[cat].evidenceIds = lockedItems.map((e) => e.id);
    store.session.checklist[cat].checked = lockedItems.length > 0;
    if (lockedItems.length === 0) {
      store.session.checklist[cat].compliant = null;
    } else {
      store.session.checklist[cat].compliant = lockedItems.every(
        (e) => e.severity === "COMPLIANT"
      );
    }
  }
}

function syncStandardChecklistFromEvidence(
  record: EvidenceRecord,
  explicitChecklistItemId?: StandardChecklistItemId
) {
  ensureSessionSchema(store.session);
  const combinedText = [
    record.vlmSummary || "",
    record.officerVoiceQuote || "",
    record.bylawReference || "",
  ]
    .join(" ")
    .trim();

  const primaryId = inferChecklistItemId(
    record.category,
    combinedText,
    explicitChecklistItemId || record.checklistItemId
  );
  record.checklistItemId = primaryId;

  const targetStatus: StandardChecklistStatus =
    record.severity === "COMPLIANT" ? "PASS" : "VIOLATION";
  const conciseNote = (
    record.officerVoiceQuote ||
    record.vlmSummary ||
    record.bylawReference
  ).slice(0, 140);

  const primaryItem = store.session.standardChecklist.find(
    (item) => item.id === primaryId
  );
  if (primaryItem) {
    primaryItem.status = targetStatus;
    primaryItem.linkedEvidenceId = record.id;
    primaryItem.note = conciseNote;
  }

  // Secondary multi-hazard matching (e.g., kitchen frame showing BOTH raw food hygiene AND grease trap/drain overflow)
  if (targetStatus === "VIOLATION" && combinedText) {
    const lower = combinedText.toLowerCase();
    const secondaryMatches: StandardChecklistItemId[] = [];
    if (
      primaryId !== "drainage_grease" &&
      /grease trap|perangkap minyak|clogged.*drain|overflowing.*drain|longkang/.test(
        lower
      )
    ) {
      secondaryMatches.push("drainage_grease");
    }
    if (
      primaryId !== "food_hygiene" &&
      /uncovered raw|poultry|raw chicken|cross-contamination|cockroach|lipas/.test(
        lower
      )
    ) {
      secondaryMatches.push("food_hygiene");
    }
    if (
      primaryId !== "staff_ty2" &&
      /\bty2\b|typhoid|tifoid|no apron|no headcover|hairnet/.test(lower)
    ) {
      secondaryMatches.push("staff_ty2");
    }
    if (
      primaryId !== "safety_obstruction" &&
      /kaki lima|five[- ]?foot|fire extinguisher|blocked exit|walkway obstruct/.test(
        lower
      )
    ) {
      secondaryMatches.push("safety_obstruction");
    }

    for (const secId of secondaryMatches) {
      const secItem = store.session.standardChecklist.find(
        (item) => item.id === secId
      );
      if (secItem && secItem.status === "PENDING") {
        secItem.status = "VIOLATION";
        secItem.linkedEvidenceId = record.id;
        secItem.note = conciseNote;
      }
    }
  }
}

export function normalizeOwnerLanguage(
  raw?: unknown,
  fallback: OwnerLanguage = "EN"
): OwnerLanguage {
  if (typeof raw !== "string") return fallback;
  const up = raw.trim().toUpperCase();
  if (up === "EN" || up === "ENGLISH") return "EN";
  if (up === "BM" || up === "MS" || up === "MALAY" || up === "BAHASA")
    return "BM";
  if (up === "ZH" || up === "CN" || up === "MANDARIN" || up === "CHINESE")
    return "ZH";
  if (up === "TA" || up === "TAMIL") return "TA";
  return fallback;
}

export function toggleStandardChecklistItem(params: {
  itemId: string;
  status?: StandardChecklistStatus;
  note?: string;
  source?: "OFFICER" | "ESP_MOSAICO";
}): {
  ok: boolean;
  item: StandardChecklistItem | null;
  checklistPass: number;
  checklistViolation: number;
  checklistDone: number;
  checklistTotal: number;
} {
  ensureSessionSchema(store.session);
  const needle = params.itemId.trim().toLowerCase();
  const item = store.session.standardChecklist.find(
    (c) =>
      c.id.toLowerCase() === needle || c.code.toLowerCase() === needle
  );

  if (!item) {
    return {
      ok: false,
      item: null,
      ...getChecklistCounts(),
    };
  }

  const nextStatus: StandardChecklistStatus =
    params.status === "PENDING" ||
    params.status === "PASS" ||
    params.status === "VIOLATION"
      ? params.status
      : item.status === "PENDING"
      ? "PASS"
      : item.status === "PASS"
      ? "VIOLATION"
      : "PENDING";

  item.status = nextStatus;
  if (typeof params.note === "string") {
    item.note = params.note;
  }
  if (nextStatus === "PENDING") {
    delete item.linkedEvidenceId;
  }

  const counts = getChecklistCounts();
  setBadgeState(
    nextStatus === "VIOLATION"
      ? "AMBER_WAIT_PHOTO"
      : nextStatus === "PASS"
      ? "GREEN_LOCKED"
      : "RING_HUD",
    `${item.shortTitle.toUpperCase()} · ${nextStatus}`,
    `Checklist ${counts.checklistDone}/${counts.checklistTotal} (${counts.checklistViolation} violations)`,
    nextStatus === "VIOLATION" ? "AMBER_REMINDER" : "SINGLE_LOCK"
  );

  addActivity(
    params.source || "OFFICER",
    `PBT Checklist [${item.code}] ${item.title} set to ${nextStatus}.`,
    nextStatus === "VIOLATION"
      ? "warning"
      : nextStatus === "PASS"
      ? "success"
      : "info"
  );

  return {
    ok: true,
    item,
    ...counts,
  };
}

export function getChecklistCounts(): {
  checklistPass: number;
  checklistViolation: number;
  checklistDone: number;
  checklistTotal: number;
} {
  ensureSessionSchema(store.session);
  const items = store.session.standardChecklist;
  const checklistPass = items.filter((i) => i.status === "PASS").length;
  const checklistViolation = items.filter(
    (i) => i.status === "VIOLATION"
  ).length;
  return {
    checklistPass,
    checklistViolation,
    checklistDone: checklistPass + checklistViolation,
    checklistTotal: items.length,
  };
}

export function updateLivePreview(
  photoDataUrl: string,
  meta?: Partial<DeviceInfo>
): { ok: boolean; previewAt: number } {
  ensureSessionSchema(store.session);
  const wasOnline = store.session.deviceOnline;
  const hadPreview = Boolean(store.session.latestLivePreviewUrl);
  const now = Date.now();

  store.session.latestLivePreviewUrl = photoDataUrl;
  store.session.latestLivePreviewAt = now;
  store.session.deviceOnline = true;
  store.session.deviceInfo = {
    ...store.session.deviceInfo,
    ...(meta?.ip ? { ip: meta.ip } : {}),
    ...(meta?.ssid ? { ssid: meta.ssid } : {}),
    ...(meta?.firmware ? { firmware: meta.firmware } : {}),
    lastSeenAt: now,
  };

  store.latestUploadedFrame = {
    photoDataUrl,
    spatialProof: store.session.latestSensorTelemetry,
    capturedAt: now,
  };

  if (!wasOnline || !hadPreview) {
    addActivity(
      "ESP_MOSAICO",
      `ESP-Mosaico Wi-Fi live camera stream active${
        store.session.deviceInfo.ip ? ` (${store.session.deviceInfo.ip})` : ""
      }.`,
      "success"
    );
  } else {
    notifyListeners();
  }

  return { ok: true, previewAt: now };
}

export function touchDeviceHeartbeat(meta?: Partial<DeviceInfo>) {
  ensureSessionSchema(store.session);
  const wasOnline = store.session.deviceOnline;
  const now = Date.now();
  store.session.deviceOnline = true;
  store.session.deviceInfo = {
    ...store.session.deviceInfo,
    ...(meta?.ip ? { ip: meta.ip } : {}),
    ...(meta?.ssid ? { ssid: meta.ssid } : {}),
    ...(meta?.firmware ? { firmware: meta.firmware } : {}),
    lastSeenAt: now,
  };
  if (!wasOnline) {
    notifyListeners();
  }
}

export function updateDeviceSettings(input: Partial<DeviceInfo>): DeviceInfo {
  ensureSessionSchema(store.session);
  const prev = store.session.deviceInfo;
  const nextLang = input.language
    ? normalizeOwnerLanguage(input.language, prev.language)
    : prev.language;
  const nextVolume =
    typeof input.volume === "number" && !Number.isNaN(input.volume)
      ? Math.max(0, Math.min(100, Math.round(input.volume)))
      : prev.volume;

  const changed =
    (input.ip && input.ip !== prev.ip) ||
    (input.ssid && input.ssid !== prev.ssid) ||
    nextVolume !== prev.volume ||
    nextLang !== prev.language ||
    (input.firmware && input.firmware !== prev.firmware) ||
    !store.session.deviceOnline;

  store.session.deviceOnline = true;
  store.session.deviceInfo = {
    ip: typeof input.ip === "string" && input.ip.trim() ? input.ip.trim() : prev.ip,
    ssid:
      typeof input.ssid === "string" && input.ssid.trim()
        ? input.ssid.trim()
        : prev.ssid,
    volume: nextVolume,
    language: nextLang,
    firmware:
      typeof input.firmware === "string" && input.firmware.trim()
        ? input.firmware.trim()
        : prev.firmware,
    lastSeenAt: Date.now(),
  };

  if (changed) {
    const info = store.session.deviceInfo;
    addActivity(
      "ESP_MOSAICO",
      `Device synced over Wi-Fi · SSID: ${info.ssid || "N/A"} · IP: ${
        info.ip || "N/A"
      } · Vol: ${info.volume}% · Lang: ${info.language}`,
      "info"
    );
  } else {
    notifyListeners();
  }

  return store.session.deviceInfo;
}

export function resetSession(premisesName?: string, premisesAddress?: string) {
  ensureSessionSchema(store.session);
  const preserveDevice =
    store.session.deviceInfo.lastSeenAt > 0
      ? {
          deviceInfo: store.session.deviceInfo,
          deviceOnline: store.session.deviceOnline,
          latestLivePreviewUrl: store.session.latestLivePreviewUrl,
          latestLivePreviewAt: store.session.latestLivePreviewAt,
        }
      : undefined;

  const fresh = createInitialSession(preserveDevice);
  if (premisesName) fresh.premisesName = premisesName;
  if (premisesAddress) fresh.premisesAddress = premisesAddress;
  store.session = fresh;
  store.latestUploadedFrame = null;
  notifyListeners();
  return store.session;
}

export function updateSensorTelemetry(input: {
  compassDeg?: number;
  pitchDeg?: number;
  rollDeg?: number;
  gyroRms?: number;
  photoDataUrl?: string;
  presetHint?: InspectionCategory;
}): SpatialProof {
  ensureSessionSchema(store.session);
  const prev = store.session.latestSensorTelemetry;
  const compassDeg =
    typeof input.compassDeg === "number" ? input.compassDeg : prev.compassDeg;
  const pitchDeg =
    typeof input.pitchDeg === "number" ? input.pitchDeg : prev.pitchDeg;
  const rollDeg =
    typeof input.rollDeg === "number" ? input.rollDeg : prev.rollDeg;
  const gyroRms =
    typeof input.gyroRms === "number" ? input.gyroRms : prev.gyroRms;

  const proof: SpatialProof = {
    compassDeg: Math.round(((compassDeg % 360) + 360) % 360),
    compassCardinal: getCardinalDirection(compassDeg),
    pitchDeg: Math.round(pitchDeg),
    rollDeg: Math.round(rollDeg),
    angleLabel: getPitchAngleLabel(pitchDeg),
    gyroRms: Number(gyroRms.toFixed(2)),
    blurCheck: gyroRms > 0.85 ? "WARN_SHAKY" : "PASS",
  };

  store.session.latestSensorTelemetry = proof;

  if (input.photoDataUrl) {
    store.latestUploadedFrame = {
      photoDataUrl: input.photoDataUrl,
      spatialProof: proof,
      presetHint: input.presetHint,
      capturedAt: Date.now(),
    };
  }

  notifyListeners();
  return proof;
}

/**
 * Core Flow 1: Capture & Inspect Photo (Snap-First OR Completing a Speak-First Pending Finding)
 */
export async function captureAndInspectEvidence(options?: {
  photoDataUrl?: string;
  expectedCategory?: InspectionCategory;
  compassDeg?: number;
  pitchDeg?: number;
  gyroRms?: number;
  presetHint?: InspectionCategory;
  fromHardwareDevice?: boolean;
}): Promise<{
  ok: boolean;
  shakyRejected?: boolean;
  evidence?: EvidenceRecord;
  spokenReply: string;
}> {
  ensureSessionSchema(store.session);
  const proof = updateSensorTelemetry({
    compassDeg: options?.compassDeg,
    pitchDeg: options?.pitchDeg,
    gyroRms: options?.gyroRms,
    photoDataUrl: options?.photoDataUrl,
    presetHint: options?.presetHint,
  });

  if (
    options?.photoDataUrl &&
    (options.photoDataUrl.startsWith("data:image/jpeg") ||
      options.photoDataUrl.startsWith("data:image/png") ||
      options.photoDataUrl.startsWith("data:image/webp"))
  ) {
    store.session.latestLivePreviewUrl = options.photoDataUrl;
    store.session.latestLivePreviewAt = Date.now();
    if (options.fromHardwareDevice) {
      store.session.deviceOnline = true;
      store.session.deviceInfo.lastSeenAt = Date.now();
    }
  }

  // 1. BMI270 Anti-Blur Gate!
  if (proof.blurCheck === "WARN_SHAKY") {
    setBadgeState(
      "HOLD_STEADY",
      "HOLD STEADY · BLUR GUARD",
      `BMI270 Gyro ${proof.gyroRms} rad/s > 0.85 limit`,
      "DOUBLE_SHAKY_WARN"
    );
    const msg =
      "Hold steady—hand movement detected by IMU. Tap or ask again to snap a sharp photo.";
    addActivity(
      "ESP_MOSAICO",
      `BMI270 Anti-Blur Gate blocked blurry capture (${proof.gyroRms} rad/s) · Pulsed 2x haptic warning.`,
      "warning"
    );
    notifyListeners();
    return { ok: false, shakyRejected: true, spokenReply: msg };
  }

  setBadgeState("CAPTURING", "ANALYZING FRAME...", proof.angleLabel);
  notifyListeners();

  // Pick frame: explicit > recently pushed device/webcam frame > matching demo prop SVG
  const fallbackCat: InspectionCategory =
    options?.expectedCategory ||
    options?.presetHint ||
    (proof.pitchDeg >= 20
      ? "SIGNBOARD"
      : proof.pitchDeg <= -20
      ? "HYGIENE"
      : "LICENCE");

  const photoDataUrl =
    options?.photoDataUrl ||
    store.latestUploadedFrame?.photoDataUrl ||
    DEMO_PROP_PRESETS[fallbackCat].svgDataUrl;

  const vlm = await inspectEvidenceFrame({
    photoDataUrl,
    expectedCategory: options?.expectedCategory,
    pitchDeg: proof.pitchDeg,
    presetHint: options?.presetHint || store.latestUploadedFrame?.presetHint,
  });

  // Check if there is an existing PENDING_PHOTO finding waiting for visual proof!
  const pendingPhotoRecord = store.session.evidence.find(
    (e) =>
      e.status === "PENDING_PHOTO" &&
      (e.category === vlm.category || !options?.expectedCategory)
  );

  if (pendingPhotoRecord) {
    const now = formatTimeMyt();
    pendingPhotoRecord.photoDataUrl = photoDataUrl;
    pendingPhotoRecord.spatialProof = proof;
    pendingPhotoRecord.vlmSummary = vlm.summary;
    pendingPhotoRecord.vlmDetectedAnomaly = vlm.detectedAnomaly;
    pendingPhotoRecord.checklistItemId = vlm.checklistItemId;
    pendingPhotoRecord.status = "LOCKED";
    pendingPhotoRecord.lockedAt = now;
    pendingPhotoRecord.hashSignature = makeHash(
      `${pendingPhotoRecord.id}|${now}|${proof.compassDeg}|${proof.pitchDeg}|${pendingPhotoRecord.officerVoiceQuote}`
    );
    store.session.activeEvidenceId = pendingPhotoRecord.id;

    syncStandardChecklistFromEvidence(pendingPhotoRecord, vlm.checklistItemId);
    recomputeChecklist();
    setBadgeState(
      "GREEN_LOCKED",
      `${pendingPhotoRecord.id} PHOTO BOUND`,
      `${pendingPhotoRecord.category} · ${proof.compassDeg}° ${proof.compassCardinal}`,
      "SINGLE_LOCK"
    );

    const spokenReply = `${pendingPhotoRecord.id} locked. Photo bound to your ${pendingPhotoRecord.category.toLowerCase()} finding with spatial stamp ${proof.compassDeg} degrees ${proof.compassCardinal}.`;
    addActivity(
      "RONDA_AI",
      `Bound supporting photo + spatial proof (${proof.compassDeg}° ${proof.compassCardinal}, ${proof.angleLabel}) to ${pendingPhotoRecord.id}.`,
      "success"
    );
    notifyListeners();
    return { ok: true, evidence: pendingPhotoRecord, spokenReply };
  }

  // Otherwise: Snap-First Flow -> create a new EvidenceRecord with photo attached!
  const nextIndex = store.session.evidence.length + 1;
  const evId = `EV-${String(nextIndex).padStart(2, "0")}`;
  const now = formatTimeMyt();

  const newRecord: EvidenceRecord = {
    id: evId,
    category: vlm.category,
    checklistItemId: vlm.checklistItemId,
    status: "PENDING_CONFIRMATION",
    photoDataUrl,
    spatialProof: proof,
    vlmSummary: vlm.summary,
    vlmDetectedAnomaly: vlm.detectedAnomaly,
    officerVoiceQuote: null,
    bylawReference: vlm.bylawReference,
    severity: vlm.severity,
    capturedAt: now,
    lockedAt: null,
    hashSignature: makeHash(`${evId}|${now}|${proof.compassDeg}|${proof.pitchDeg}`),
  };

  store.session.evidence = [newRecord, ...store.session.evidence];
  store.session.activeEvidenceId = evId;

  syncStandardChecklistFromEvidence(newRecord, vlm.checklistItemId);

  setBadgeState(
    vlm.detectedAnomaly ? "RING_HUD" : "GREEN_LOCKED",
    vlm.detectedAnomaly
      ? `${evId} CAPTURED · CONFIRM?`
      : `${evId} COMPLIANT`,
    `${vlm.category} · ${vlm.summary.slice(0, 42)}`,
    "SINGLE_LOCK"
  );

  addActivity(
    "ESP_MOSAICO",
    `Captured ${evId} (${vlm.category} / ${vlm.checklistItemId}) at ${proof.compassDeg}° ${proof.compassCardinal}, ${proof.angleLabel}. VLM: ${vlm.summary}`,
    vlm.detectedAnomaly ? "warning" : "success"
  );
  notifyListeners();

  return {
    ok: true,
    evidence: newRecord,
    spokenReply: `${evId}: ${vlm.spokenPrompt}`,
  };
}

/**
 * Core Flow 2: Log Officer Finding (Confirms Snap-First OR Triggers Amber Speak-First Missing-Photo Guardrail!)
 */
export function logOfficerFinding(params: {
  category?: InspectionCategory;
  officer_summary: string;
  severity?: SeverityLevel;
  bylaw_code?: string;
  photo_id?: string;
}): {
  ok: boolean;
  needsPhoto: boolean;
  evidence: EvidenceRecord;
  spokenReply: string;
} {
  ensureSessionSchema(store.session);
  const now = formatTimeMyt();

  // Look for target photo record (explicit photo_id or active PENDING_CONFIRMATION record)
  const targetRecord =
    (params.photo_id
      ? store.session.evidence.find(
          (e) => e.id.toUpperCase() === params.photo_id?.toUpperCase()
        )
      : undefined) ||
    store.session.evidence.find(
      (e) =>
        e.status === "PENDING_CONFIRMATION" &&
        (!params.category || e.category === params.category)
    );

  if (targetRecord && targetRecord.photoDataUrl) {
    if (params.category) targetRecord.category = params.category;
    if (params.severity) targetRecord.severity = params.severity;
    if (params.bylaw_code) targetRecord.bylawReference = params.bylaw_code;
    targetRecord.officerVoiceQuote = params.officer_summary;
    targetRecord.status = "LOCKED";
    targetRecord.lockedAt = now;
    targetRecord.hashSignature = makeHash(
      `${targetRecord.id}|${now}|${targetRecord.officerVoiceQuote}|${targetRecord.vlmSummary}`
    );

    syncStandardChecklistFromEvidence(targetRecord);
    recomputeChecklist();
    const doneCount = Object.values(store.session.checklist).filter(
      (c) => c.checked
    ).length;

    setBadgeState(
      "GREEN_LOCKED",
      `${targetRecord.id} LOCKED (${doneCount}/3)`,
      `${targetRecord.category} · Evidence & Quote Bound`,
      "SINGLE_LOCK"
    );

    addActivity(
      "OFFICER",
      `Confirmed & bound voice finding to ${targetRecord.id}: "${params.officer_summary}"`,
      "success"
    );
    notifyListeners();

    return {
      ok: true,
      needsPhoto: false,
      evidence: targetRecord,
      spokenReply: `Locked ${targetRecord.id} under ${targetRecord.category.toLowerCase()}. ${doneCount} of 3 inspection areas complete.`,
    };
  }

  // Speak-First Guardrail: NO supporting photo exists yet! Refuse to leave unverified -> AMBER_WAIT_PHOTO
  const inferredCategory: InspectionCategory =
    params.category ||
    (/signboard|papan tanda|permit|banner|bunting|fire|kaki lima|walkway|obstruct/i.test(
      params.officer_summary
    )
      ? "SIGNBOARD"
      : /licence|license|lesen|ssm|permit premis|sundry|runcit/i.test(
          params.officer_summary
        )
      ? "LICENCE"
      : "HYGIENE");

  const inferredSeverity: SeverityLevel =
    params.severity ||
    (/cockroach|lipas|raw|mentah|overflow|tersumbat|critical|fire/i.test(
      params.officer_summary
    )
      ? "CRITICAL_HAZARD"
      : "CLASS_B_VIOLATION");

  const nextIndex = store.session.evidence.length + 1;
  const evId = `EV-${String(nextIndex).padStart(2, "0")}`;

  const checklistItemId = inferChecklistItemId(
    inferredCategory,
    params.officer_summary
  );

  const pendingRecord: EvidenceRecord = {
    id: evId,
    category: inferredCategory,
    checklistItemId,
    status: "PENDING_PHOTO",
    photoDataUrl: null,
    spatialProof: null,
    vlmSummary: null,
    vlmDetectedAnomaly: true,
    officerVoiceQuote: params.officer_summary,
    bylawReference:
      params.bylaw_code || inferBylawForCategory(inferredCategory),
    severity: inferredSeverity,
    capturedAt: now,
    lockedAt: null,
    hashSignature: "AWAITING-PHOTO-PROOF",
  };

  store.session.evidence = [pendingRecord, ...store.session.evidence];
  store.session.activeEvidenceId = evId;

  syncStandardChecklistFromEvidence(pendingRecord, checklistItemId);

  setBadgeState(
    "AMBER_WAIT_PHOTO",
    `SNAP PHOTO FOR ${evId}`,
    `Unbound ${inferredCategory} note · Tap SNAP now`,
    "AMBER_REMINDER"
  );

  addActivity(
    "RONDA_AI",
    `Missing-Photo Guardrail triggered for ${evId} ("${params.officer_summary}") — badge pulsing AMBER until supporting photo is snapped.`,
    "warning"
  );
  notifyListeners();

  return {
    ok: true,
    needsPhoto: true,
    evidence: pendingRecord,
    spokenReply: `Logged ${inferredCategory.toLowerCase()} finding as ${evId}—snap a photo now so visual proof is bound.`,
  };
}

/**
 * Core Flow 3: Pre-Exit Completeness Audit
 */
export function auditInspectionCompleteness(): {
  complete: boolean;
  missingCategories: InspectionCategory[];
  unboundEvidenceIds: string[];
  spokenReply: string;
} {
  ensureSessionSchema(store.session);
  const missingCategories = (
    Object.keys(store.session.checklist) as InspectionCategory[]
  ).filter((cat) => !store.session.checklist[cat].checked);

  const unbound = store.session.evidence.filter((e) => e.status !== "LOCKED");
  const unboundIds = unbound.map((e) => e.id);

  const complete = missingCategories.length === 0 && unboundIds.length === 0;
  const counts = getChecklistCounts();

  let spokenReply = "";
  if (complete) {
    spokenReply = `All 3 core areas—licence, signboard, and hygiene—are complete (${counts.checklistDone}/${counts.checklistTotal} PBT items checked), with ${store.session.evidence.length} photo-locked findings. Ready to export dossier.`;
    setBadgeState(
      "GREEN_LOCKED",
      "3/3 AUDIT COMPLETE",
      `${store.session.evidence.length} photo-bound findings verified`,
      "SINGLE_LOCK"
    );
  } else {
    const parts: string[] = [];
    if (missingCategories.length > 0) {
      parts.push(
        `haven't checked ${missingCategories.join(" and ").toLowerCase()}`
      );
    }
    if (unboundIds.length > 0) {
      parts.push(`${unboundIds.join(", ")} still needs a photo or confirmation`);
    }
    spokenReply = `Hold on—you ${parts.join(", and ")}.`;
    setBadgeState(
      "AMBER_WAIT_PHOTO",
      "AUDIT INCOMPLETE",
      parts.join(" · ").slice(0, 44),
      "AMBER_REMINDER"
    );
  }

  addActivity(
    "RONDA_AI",
    `Pre-exit audit: ${spokenReply}`,
    complete ? "success" : "warning"
  );
  notifyListeners();

  return {
    complete,
    missingCategories,
    unboundEvidenceIds: unboundIds,
    spokenReply,
  };
}

/**
 * Core Flow 4: Multi-Party Agora RTC Supervisor Escalation
 */
export function requestSupervisorEscalation(reason: string): {
  ok: boolean;
  channelName: string;
  spokenReply: string;
} {
  ensureSessionSchema(store.session);
  store.session.supervisorRequested = true;
  store.session.supervisorReason =
    reason || "On-site violation dispute with shop owner";
  setBadgeState(
    "SUPERVISOR_LIVE",
    "HQ SUPERVISOR PAGED",
    `Agora RTC: ${store.session.channelName}`,
    "TRIPLE_ALERT"
  );
  addActivity(
    "AGORA_RTC",
    `Urgent HQ Supervisor escalation requested on Agora RTC channel "${store.session.channelName}": ${store.session.supervisorReason}`,
    "danger"
  );
  notifyListeners();

  return {
    ok: true,
    channelName: store.session.channelName,
    spokenReply:
      "Paging Senior Enforcement Officer into your live Agora audio channel now.",
  };
}

export function setSupervisorConnected(connected: boolean) {
  ensureSessionSchema(store.session);
  store.session.supervisorConnected = connected;
  if (connected) {
    store.session.supervisorRequested = false;
    setBadgeState(
      "SUPERVISOR_LIVE",
      "HQ SUPERVISOR LIVE",
      "Multi-party Agora RTC voice active",
      "SINGLE_LOCK"
    );
    addActivity(
      "SUPERVISOR",
      `Senior Officer joined live Agora RTC channel "${store.session.channelName}" alongside field badge & AI.`,
      "success"
    );
  } else {
    setBadgeState(
      "RING_HUD",
      "SUPERVISOR ENDED CALL",
      "Patrol voice agent active"
    );
    addActivity("SUPERVISOR", "Senior Officer left Agora RTC channel.", "info");
  }
  notifyListeners();
}

function buildFindingsSummaryForOwner(): string {
  ensureSessionSchema(store.session);
  const parts: string[] = [];

  const breaches = store.session.evidence.filter(
    (e) => e.severity !== "COMPLIANT"
  );
  for (const ev of breaches) {
    const desc = ev.officerVoiceQuote || ev.vlmSummary || ev.category;
    parts.push(`${ev.id} (${ev.category}, ${ev.bylawReference}): ${desc}`);
  }

  const manualViolations = store.session.standardChecklist.filter(
    (item) =>
      item.status === "VIOLATION" &&
      !breaches.some((b) => b.id === item.linkedEvidenceId)
  );
  for (const item of manualViolations) {
    parts.push(
      `${item.title} (${item.lawRef})${item.note ? `: ${item.note}` : ""}`
    );
  }

  if (parts.length === 0) {
    const passed = store.session.standardChecklist.filter(
      (i) => i.status === "PASS"
    ).length;
    return passed > 0
      ? `No violations recorded yet; ${passed} of ${store.session.standardChecklist.length} standard PBT checks marked compliant.`
      : "No violations recorded yet; routine compliance inspection in progress.";
  }

  return parts.join("; ");
}

/**
 * Core Flow 5: Multilingual Shop-Owner AI Readout (EN / BM / ZH / TA)
 */
export async function generateOwnerExplanation(
  rawLang: OwnerLanguage
): Promise<{
  lang: OwnerLanguage;
  language: OwnerLanguage;
  text: string;
  timestamp: number;
  usedLiveLlm: boolean;
}> {
  ensureSessionSchema(store.session);
  const language = normalizeOwnerLanguage(rawLang, "EN");
  const findingsSummary = buildFindingsSummaryForOwner();

  const generated = await generateMultilingualOwnerReadout({
    language,
    findingsSummary,
    premisesName: store.session.premisesName,
  });

  const timestamp = Date.now();
  store.session.ownerExplanationLang = language;
  store.session.ownerExplanationText = generated.text;
  store.session.lastOwnerReadout = {
    language,
    text: generated.text,
    timestamp,
  };
  store.session.deviceInfo.language = language;

  setBadgeState(
    "EXPLAIN_OWNER",
    `EXPLAINING (${language})`,
    "Multilingual shop-owner briefing active",
    "SINGLE_LOCK"
  );
  addActivity(
    "RONDA_AI",
    `Multilingual Shop-Owner Readout (${language}${
      generated.usedLiveLlm ? " · Live AI" : ""
    }): "${generated.text}"`,
    "info"
  );
  notifyListeners();

  return {
    lang: language,
    language,
    text: generated.text,
    timestamp,
    usedLiveLlm: generated.usedLiveLlm,
  };
}

export function setAgoraAgentState(agentId: string | null, running: boolean) {
  ensureSessionSchema(store.session);
  store.session.agoraAgentId = agentId;
  store.session.agoraAgentRunning = running;
  addActivity(
    "AGORA_RTC",
    running
      ? `Agora Conversational AI Agent (${agentId}) joined channel "${store.session.channelName}" with AINS + Smart Turn Detection.`
      : "Agora Conversational AI Agent stopped.",
    running ? "success" : "info"
  );
  notifyListeners();
}
