export type InspectionCategory = "LICENCE" | "SIGNBOARD" | "HYGIENE";

export type OwnerLanguage = "EN" | "BM" | "ZH" | "TA";

export type StandardChecklistItemId =
  | "licence_premise"
  | "signboard_ads"
  | "food_hygiene"
  | "drainage_grease"
  | "staff_ty2"
  | "safety_obstruction";

export type StandardChecklistStatus = "PENDING" | "PASS" | "VIOLATION";

export type EvidenceStatus =
  | "PENDING_PHOTO"
  | "PENDING_CONFIRMATION"
  | "LOCKED";

export type SeverityLevel =
  | "COMPLIANT"
  | "MINOR_BREACH"
  | "CLASS_B_VIOLATION"
  | "CRITICAL_HAZARD";

export type BadgeHudState =
  | "RING_HUD"
  | "HOLD_STEADY"
  | "CAPTURING"
  | "AMBER_WAIT_PHOTO"
  | "GREEN_LOCKED"
  | "SUPERVISOR_LIVE"
  | "EXPLAIN_OWNER";

export type HapticPattern =
  | "NONE"
  | "SINGLE_LOCK"
  | "DOUBLE_SHAKY_WARN"
  | "TRIPLE_ALERT"
  | "AMBER_REMINDER";

export interface SpatialProof {
  compassDeg: number;
  compassCardinal: string;
  pitchDeg: number;
  rollDeg: number;
  angleLabel: string;
  gyroRms: number;
  blurCheck: "PASS" | "WARN_SHAKY";
}

export interface StandardChecklistItem {
  id: StandardChecklistItemId;
  code: string;
  category: InspectionCategory;
  title: string;
  shortTitle: string;
  malayTitle: string;
  lawRef: string;
  description: string;
  status: StandardChecklistStatus;
  note?: string;
  linkedEvidenceId?: string;
}

export interface DeviceInfo {
  ip: string;
  ssid: string;
  volume: number;
  language: OwnerLanguage;
  firmware: string;
  lastSeenAt: number;
}

export interface OwnerReadout {
  language: OwnerLanguage;
  text: string;
  timestamp: number;
}

export interface EvidenceRecord {
  id: string;
  category: InspectionCategory;
  checklistItemId?: StandardChecklistItemId;
  status: EvidenceStatus;
  photoDataUrl: string | null;
  spatialProof: SpatialProof | null;
  vlmSummary: string | null;
  vlmDetectedAnomaly: boolean;
  officerVoiceQuote: string | null;
  bylawReference: string;
  severity: SeverityLevel;
  capturedAt: string;
  lockedAt: string | null;
  hashSignature: string;
}

export interface ActivityEvent {
  id: string;
  timestamp: string;
  actor: "OFFICER" | "RONDA_AI" | "ESP_MOSAICO" | "AGORA_RTC" | "SUPERVISOR";
  message: string;
  level: "info" | "success" | "warning" | "danger";
}

export interface CategoryChecklistItem {
  category: InspectionCategory;
  label: string;
  malayLabel: string;
  checked: boolean;
  compliant: boolean | null;
  evidenceIds: string[];
}

export interface InspectionSession {
  sessionId: string;
  premisesName: string;
  premisesAddress: string;
  licenceNumber: string;
  officerName: string;
  officerBadgeId: string;
  councilName: string;
  startedAt: string;
  channelName: string;
  agoraAgentId: string | null;
  agoraAgentRunning: boolean;
  agoraConfigured: boolean;
  badgeHud: BadgeHudState;
  badgeBanner: string;
  badgeSubtext: string;
  lastHaptic: HapticPattern;
  lastHapticAt: number;
  activeEvidenceId: string | null;
  supervisorRequested: boolean;
  supervisorReason: string | null;
  supervisorConnected: boolean;
  ownerExplanationLang: OwnerLanguage | null;
  ownerExplanationText: string | null;
  lastOwnerReadout: OwnerReadout | null;
  latestLivePreviewUrl: string | null;
  latestLivePreviewAt: number;
  deviceOnline: boolean;
  deviceInfo: DeviceInfo;
  checklist: Record<InspectionCategory, CategoryChecklistItem>;
  standardChecklist: StandardChecklistItem[];
  evidence: EvidenceRecord[];
  activityLog: ActivityEvent[];
  latestSensorTelemetry: SpatialProof;
}
