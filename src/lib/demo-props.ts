import type { InspectionCategory, SeverityLevel } from "./types";

export interface DemoPropPreset {
  key: "PROP_LICENCE" | "PROP_SIGNBOARD" | "PROP_HYGIENE";
  category: InspectionCategory;
  title: string;
  pitchDeg: number;
  compassDeg: number;
  gyroRms: number;
  vlmSummary: string;
  vlmDetectedAnomaly: boolean;
  suggestedVoicePrompt: string;
  bylawReference: string;
  defaultSeverity: SeverityLevel;
  svgDataUrl: string;
}

function svgToDataUrl(svg: string): string {
  const base64 = Buffer.from(svg.trim(), "utf-8").toString("base64");
  return `data:image/svg+xml;base64,${base64}`;
}

const LICENCE_SVG = `
<svg xmlns="http://www.w3.org/2000/svg" width="720" height="520" viewBox="0 0 720 520">
  <rect width="720" height="520" fill="#e5e7eb"/>
  <rect x="44" y="28" width="632" height="464" rx="10" fill="#fffef7" stroke="#b45309" stroke-width="5"/>
  <rect x="58" y="42" width="604" height="74" rx="6" fill="#1e3a8a"/>
  <text x="360" y="74" font-family="Arial, sans-serif" font-size="22" font-weight="bold" fill="#ffffff" text-anchor="middle">DEWAN BANDARAYA KUALA LUMPUR (DBKL)</text>
  <text x="360" y="101" font-family="Arial, sans-serif" font-size="15" font-weight="bold" fill="#fde047" text-anchor="middle">LESEN PREMIS PERNIAGAAN · AKTA KERAJAAN TEMPATAN 1976</text>
  <text x="84" y="156" font-family="Arial, sans-serif" font-size="14" fill="#475569">NO. FAIL LESEN:</text>
  <text x="255" y="156" font-family="Courier New, monospace" font-size="16" font-weight="bold" fill="#0f172a">DBKL.JPPP/PR01/09821-2026</text>
  <text x="84" y="192" font-family="Arial, sans-serif" font-size="14" fill="#475569">NAMA PREMIS:</text>
  <text x="255" y="192" font-family="Arial, sans-serif" font-size="17" font-weight="bold" fill="#0f172a">RESTORAN MAJU JAYA (SSM: 202101044912)</text>
  <text x="84" y="228" font-family="Arial, sans-serif" font-size="14" fill="#475569">ALAMAT PREMIS:</text>
  <text x="255" y="228" font-family="Arial, sans-serif" font-size="15" fill="#1e293b">No. 28, Jalan Tun Sambanthan, Brickfields, 50470 KL</text>
  <text x="84" y="264" font-family="Arial, sans-serif" font-size="14" fill="#475569">TEMPOH SAH:</text>
  <text x="255" y="264" font-family="Arial, sans-serif" font-size="16" font-weight="bold" fill="#15803d">01 JAN 2026 HINGGA 31 DIS 2026 (AKTIF)</text>
  <rect x="78" y="294" width="564" height="92" rx="8" fill="#fef2f2" stroke="#dc2626" stroke-width="3" stroke-dasharray="8 5"/>
  <text x="98" y="324" font-family="Arial, sans-serif" font-size="13" font-weight="bold" fill="#991b1b">KATEGORI PERNIAGAAN DILULUSKAN (APPROVED ACTIVITY):</text>
  <text x="98" y="355" font-family="Arial, sans-serif" font-size="21" font-weight="bold" fill="#dc2626">KEDAI RUNCIT / SUNDRY GOODS ONLY</text>
  <text x="98" y="376" font-family="Arial, sans-serif" font-size="12" font-weight="bold" fill="#7f1d1d">* TIDAK TERMASUK PENYEDIAAN &amp; MASAKAN MAKANAN PANAS (NO HOT KITCHEN)</text>
  <rect x="530" y="402" width="110" height="68" rx="6" fill="#f1f5f9" stroke="#64748b" stroke-width="1.5"/>
  <text x="585" y="432" font-family="monospace" font-size="11" fill="#334155" text-anchor="middle">QR VERIFIED</text>
  <text x="585" y="452" font-family="monospace" font-size="11" font-weight="bold" fill="#dc2626" text-anchor="middle">CLASS MISMATCH</text>
  <text x="84" y="444" font-family="Arial, sans-serif" font-size="12" fill="#64748b">Captured by ESP-Mosaico OV3640 · 48° NE · Pitch +4°</text>
</svg>
`;

const SIGNBOARD_SVG = `
<svg xmlns="http://www.w3.org/2000/svg" width="720" height="520" viewBox="0 0 720 520">
  <defs>
    <linearGradient id="sky" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0%" stop-color="#0284c7"/>
      <stop offset="100%" stop-color="#bae6fd"/>
    </linearGradient>
  </defs>
  <rect width="720" height="520" fill="url(#sky)"/>
  <rect x="30" y="130" width="660" height="360" fill="#334155"/>
  <rect x="52" y="152" width="616" height="220" rx="10" fill="#111827" stroke="#f59e0b" stroke-width="6"/>
  <text x="360" y="186" font-family="Arial, sans-serif" font-size="10" fill="#9ca3af" text-anchor="middle">kedai makanan dan minuman (tiny BM text — non-compliant size)</text>
  <text x="360" y="256" font-family="Impact, Arial Black, sans-serif" font-size="52" fill="#facc15" text-anchor="middle">MAJU JAYA GRILL &amp; BISTRO</text>
  <text x="360" y="298" font-family="Arial, sans-serif" font-size="20" font-weight="bold" fill="#ffffff" text-anchor="middle">AUTHENTIC WESTERN &amp; MAMAK FUSION · OPEN 24 HOURS</text>
  <rect x="462" y="318" width="192" height="40" rx="6" fill="#450a0a" stroke="#ef4444" stroke-width="2.5" stroke-dasharray="6 4"/>
  <text x="558" y="343" font-family="Courier New, monospace" font-size="13" font-weight="bold" fill="#fca5a5" text-anchor="middle">NO DBKL PERMIT CODE!</text>
  <rect x="52" y="395" width="616" height="72" rx="6" fill="#1e293b"/>
  <text x="360" y="427" font-family="monospace" font-size="14" fill="#38bdf8" text-anchor="middle">ESP-MOSAICO SPATIAL STAMP: HEADING 184° S · PITCH +36° (OVERHEAD SIGNBOARD)</text>
  <text x="360" y="451" font-family="Arial, sans-serif" font-size="13" fill="#f87171" text-anchor="middle">Violation: Missing DBKL/IKLAN permit serial &amp; Bahasa Malaysia text smaller than English</text>
</svg>
`;

const HYGIENE_SVG = `
<svg xmlns="http://www.w3.org/2000/svg" width="720" height="520" viewBox="0 0 720 520">
  <rect width="720" height="520" fill="#1f2937"/>
  <rect x="36" y="30" width="648" height="460" rx="10" fill="#374151" stroke="#6b7280" stroke-width="3"/>
  <rect x="64" y="64" width="270" height="190" rx="8" fill="#cbd5e1" stroke="#dc2626" stroke-width="4"/>
  <ellipse cx="199" cy="158" rx="95" ry="52" fill="#fca5a5"/>
  <text x="199" y="153" font-family="Arial, sans-serif" font-size="16" font-weight="bold" fill="#7f1d1d" text-anchor="middle">UNCOVERED RAW</text>
  <text x="199" y="175" font-family="Arial, sans-serif" font-size="16" font-weight="bold" fill="#7f1d1d" text-anchor="middle">POULTRY TRAY (29°C)</text>
  <text x="199" y="236" font-family="monospace" font-size="12" font-weight="bold" fill="#b91c1c" text-anchor="middle">[!] NO CHILLER COVER</text>
  <rect x="372" y="64" width="284" height="190" rx="8" fill="#292524" stroke="#f59e0b" stroke-width="4"/>
  <circle cx="514" cy="146" r="56" fill="#78350f" stroke="#fbbf24" stroke-width="3"/>
  <text x="514" y="142" font-family="Arial, sans-serif" font-size="14" font-weight="bold" fill="#fde68a" text-anchor="middle">GREASE TRAP</text>
  <text x="514" y="162" font-family="Arial, sans-serif" font-size="14" font-weight="bold" fill="#fca5a5" text-anchor="middle">OVERFLOWING</text>
  <text x="514" y="236" font-family="monospace" font-size="12" font-weight="bold" fill="#fbbf24" text-anchor="middle">[!] CLOGGED BACK DRAIN</text>
  <rect x="64" y="284" width="592" height="176" rx="8" fill="#111827" stroke="#ef4444" stroke-width="2"/>
  <text x="88" y="320" font-family="monospace" font-size="14" font-weight="bold" fill="#34d399">ESP-MOSAICO SPATIAL STAMP: HEADING 092° E · PITCH -38° (FLOOR / PREP LEVEL)</text>
  <text x="88" y="352" font-family="Arial, sans-serif" font-size="15" font-weight="bold" fill="#f87171">Visual Evidence Detected:</text>
  <text x="88" y="380" font-family="Arial, sans-serif" font-size="14" fill="#e5e7eb">1. Uncovered raw chicken beside wash basin (cross-contamination risk)</text>
  <text x="88" y="406" font-family="Arial, sans-serif" font-size="14" fill="#e5e7eb">2. Overflowing floor grease trap (perangkap minyak tersumbat) &amp; wet cracked tiles</text>
  <text x="88" y="438" font-family="monospace" font-size="12" fill="#9ca3af">Food Hygiene Regulations 2009 — Reg. 34 &amp; Local Government Act 1976 Sec. 72</text>
</svg>
`;

export const DEMO_PROP_PRESETS: Record<string, DemoPropPreset> = {
  LICENCE: {
    key: "PROP_LICENCE",
    category: "LICENCE",
    title: "Prop 1: DBKL Lesen Premis (Class Mismatch)",
    pitchDeg: 4,
    compassDeg: 48,
    gyroRms: 0.12,
    vlmSummary:
      "Premises Licence DBKL.JPPP/PR01/09821-2026 (Restoran Maju Jaya) valid until 31 Dec 2026, BUT approved activity is 'Kedai Runcit / Sundry Goods Only' — operating hot kitchen without restaurant class.",
    vlmDetectedAnomaly: true,
    suggestedVoicePrompt:
      "Licence captured—valid date, but registered as Sundry Retail, not Restaurant. Log Class B violation on this photo?",
    bylawReference:
      "Licensing of Trades, Businesses and Industries (WPKL) By-Laws 2016 — Sec. 3(2)",
    defaultSeverity: "CLASS_B_VIOLATION",
    svgDataUrl: svgToDataUrl(LICENCE_SVG),
  },
  SIGNBOARD: {
    key: "PROP_SIGNBOARD",
    category: "SIGNBOARD",
    title: "Prop 2: Overhead Signboard (Missing Permit & BM Size)",
    pitchDeg: 36,
    compassDeg: 184,
    gyroRms: 0.18,
    vlmSummary:
      "Overhead signboard 'MAJU JAYA GRILL & BISTRO' missing mandatory DBKL/IKLAN permit number in bottom-right corner, and Bahasa Malaysia text is smaller than English lettering.",
    vlmDetectedAnomaly: true,
    suggestedVoicePrompt:
      "Signboard captured at +36 degrees. Missing DBKL permit code in corner and Bahasa Malaysia text is undersized. Log non-compliant?",
    bylawReference:
      "Advertisement (Federal Territory) By-Laws 1982 — By-Law 5(1) & By-Law 8",
    defaultSeverity: "MINOR_BREACH",
    svgDataUrl: svgToDataUrl(SIGNBOARD_SVG),
  },
  HYGIENE: {
    key: "PROP_HYGIENE",
    category: "HYGIENE",
    title: "Prop 3: Kitchen Prep & Grease Trap Hazard",
    pitchDeg: -38,
    compassDeg: 92,
    gyroRms: 0.15,
    vlmSummary:
      "Back kitchen wash zone: uncovered raw poultry tray at ambient temperature beside sink and overflowing grease trap (perangkap minyak) on wet floor.",
    vlmDetectedAnomaly: true,
    suggestedVoicePrompt:
      "Kitchen hygiene photo locked—uncovered raw poultry and overflowing grease trap confirmed on frame.",
    bylawReference:
      "Food Hygiene Regulations 2009 — Reg. 34 & Local Government Act 1976 Sec. 72",
    defaultSeverity: "CRITICAL_HAZARD",
    svgDataUrl: svgToDataUrl(HYGIENE_SVG),
  },
};

export function getCardinalDirection(deg: number): string {
  const dirs = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"];
  const normalized = ((deg % 360) + 360) % 360;
  return dirs[Math.round(normalized / 45) % 8];
}

export function getPitchAngleLabel(pitchDeg: number): string {
  if (pitchDeg >= 20) return `Overhead (+${Math.round(pitchDeg)}° Signboard)`;
  if (pitchDeg <= -20) return `Downward (${Math.round(pitchDeg)}° Floor/Prep)`;
  const sign = pitchDeg >= 0 ? "+" : "";
  return `Eye-Level (${sign}${Math.round(pitchDeg)}° Wall/Counter)`;
}

export function inferBylawForCategory(category: InspectionCategory): string {
  return DEMO_PROP_PRESETS[category].bylawReference;
}
