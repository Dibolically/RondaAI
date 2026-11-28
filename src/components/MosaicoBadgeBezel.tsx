"use client";

import React, { useEffect, useState } from "react";
import {
  AlertTriangle,
  Camera,
  CheckCircle2,
  Compass,
  Languages,
  PhoneCall,
  Radio,
  ShieldAlert,
  Wifi,
} from "lucide-react";
import type { InspectionSession, OwnerLanguage } from "@/lib/types";

interface Props {
  session: InspectionSession;
  onSnap: () => void;
  onExplainOwner: (lang: OwnerLanguage) => void;
  onEscalate: () => void;
  busy?: boolean;
}

const LANG_CYCLE: OwnerLanguage[] = ["BM", "EN", "ZH", "TA"];

export function MosaicoBadgeBezel({
  session,
  onSnap,
  onExplainOwner,
  onEscalate,
  busy = false,
}: Props) {
  const [buzzing, setBuzzing] = useState(false);
  const [langIndex, setLangIndex] = useState<number>(0);

  useEffect(() => {
    if (session.lastHaptic === "NONE") return;
    setBuzzing(true);
    if (typeof navigator !== "undefined" && "vibrate" in navigator) {
      if (session.lastHaptic === "DOUBLE_SHAKY_WARN") {
        navigator.vibrate([90, 60, 90]);
      } else if (session.lastHaptic === "TRIPLE_ALERT") {
        navigator.vibrate([120, 60, 120, 60, 160]);
      } else {
        navigator.vibrate(140);
      }
    }
    const t = setTimeout(() => setBuzzing(false), 650);
    return () => clearTimeout(t);
  }, [session.lastHapticAt, session.lastHaptic]);

  const hud = session.badgeHud;
  const tel = session.latestSensorTelemetry;
  const stdItems = session.standardChecklist || [];
  const stdDone = stdItems.filter((i) => i.status !== "PENDING").length;
  const nextLang = LANG_CYCLE[langIndex % LANG_CYCLE.length];

  const accentClasses =
    hud === "AMBER_WAIT_PHOTO" || hud === "HOLD_STEADY"
      ? "border-amber-400 bg-amber-50/90 text-amber-950"
      : hud === "GREEN_LOCKED"
      ? "border-emerald-400 bg-emerald-50/90 text-emerald-950"
      : hud === "SUPERVISOR_LIVE"
      ? "border-rose-400 bg-rose-50/90 text-rose-950"
      : "border-[#E2DFD7] bg-white text-[#141413]";

  return (
    <div className="flex flex-col items-center">
      {/* Outer ESP-Mosaico Physical Hardware Chassis (Warm Anodized Alabaster) */}
      <div
        className={`relative rounded-[2.2rem] bg-gradient-to-b from-[#FAF9F6] via-[#EFECE5] to-[#E3DFD6] p-3.5 shadow-[0_20px_50px_rgba(20,20,19,0.12),inset_0_1px_0_rgba(255,255,255,0.95)] border border-white/90 transition-transform duration-150 ${
          buzzing ? "scale-[1.02] ring-4 ring-[#FF4C01]/40" : ""
        }`}
      >
        {/* Left H2 Detachable OV3640 Camera Module Tab */}
        <div
          title="Left H2 Expansion Slot — OV3640 DVP Camera + LED Flash"
          className="absolute -left-5 top-12 w-5 h-24 rounded-l-xl bg-[#1C1C1A] border-y border-l border-[#343431] flex flex-col items-center justify-center gap-2 shadow-md"
        >
          <div className="w-3 h-3 rounded-full bg-[#141413] ring-2 ring-[#FF4C01] shadow-inner" />
          <div
            className={`w-2 h-2 rounded-full ${
              busy
                ? "bg-[#FF4C01] animate-ping"
                : session.deviceOnline
                ? "bg-emerald-400"
                : "bg-amber-200/70"
            }`}
          />
          <span className="text-[7px] font-mono tracking-wider text-[#B8B4AC] [writing-mode:vertical-rl] rotate-180">
            H2 CAM
          </span>
        </div>

        {/* Top Hardware Label */}
        <div className="flex items-center justify-between px-2 pb-2 text-[10px] font-mono font-semibold text-[#6B6862] tabular-nums">
          <span className="tracking-wider">ESP-MOSAICO · S31</span>
          <span className="flex items-center gap-1.5 text-[#141413]">
            <span
              className={`inline-block w-1.5 h-1.5 rounded-full ${
                session.deviceOnline
                  ? "bg-[#059669] animate-pulse"
                  : "bg-[#FF4C01]"
              }`}
            />
            {session.deviceOnline
              ? session.deviceInfo?.ip || "WI-FI LIVE"
              : session.officerBadgeId}
          </span>
        </div>

        {/* 2.16" 480x480 Square AMOLED Screen (Swiss Warm White #F6F6F3) */}
        <div className="w-[310px] h-[310px] rounded-[1.25rem] bg-[#F6F6F3] ring-[3px] ring-[#141413] border border-[#2C2C2A] p-3 flex flex-col justify-between text-[#141413] overflow-hidden relative shadow-inner">
          {/* Status Bar */}
          <div className="flex items-center justify-between text-[10px] font-mono text-[#6B6862] tabular-nums">
            <span
              className={`flex items-center gap-1 font-semibold ${
                session.agoraAgentRunning ? "text-[#059669]" : "text-[#FF4C01]"
              }`}
            >
              <Wifi className="w-3 h-3" />
              {session.agoraAgentRunning ? "AI LIVE" : "WI-FI IOT"}
            </span>
            <span className="flex items-center gap-1 text-[#141413] font-medium">
              <Compass className="w-3 h-3 text-[#FF4C01]" />
              {tel.compassDeg}° {tel.compassCardinal} ·{" "}
              {tel.pitchDeg >= 0 ? `+${tel.pitchDeg}°` : `${tel.pitchDeg}°`}
            </span>
            <span className="text-[#6B6862]">
              {session.deviceInfo?.language || "EN"}
            </span>
          </div>

          {/* 3-Sector Inspection Checklist Pills */}
          <div className="grid grid-cols-3 gap-1.5 my-1">
            {(["LICENCE", "SIGNBOARD", "HYGIENE"] as const).map((cat) => {
              const item = session.checklist[cat];
              const hasPending = session.evidence.some(
                (e) => e.category === cat && e.status !== "LOCKED"
              );
              return (
                <div
                  key={cat}
                  className={`rounded-xl px-1.5 py-1.5 text-center border text-[10px] font-bold tracking-tight transition-all ${
                    item.checked
                      ? "bg-emerald-50 border-emerald-300 text-[#059669]"
                      : hasPending
                      ? "bg-amber-50 border-amber-400 text-[#D97706] animate-pulse"
                      : "bg-[#ECEAE4] border-[#DDD9D0] text-[#6B6862]"
                  }`}
                >
                  <div className="truncate">{cat}</div>
                  <div className="text-[9px] font-mono mt-0.5">
                    {item.checked
                      ? "✓ BOUND"
                      : hasPending
                      ? "! WAIT"
                      : "○ OPEN"}
                  </div>
                </div>
              );
            })}
          </div>

          {/* Center Dynamic HUD Card */}
          <div
            className={`rounded-xl border px-3 py-3 text-center transition-all shadow-xs ${accentClasses} ${
              hud === "AMBER_WAIT_PHOTO" || hud === "SUPERVISOR_LIVE"
                ? "animate-pulse"
                : ""
            }`}
          >
            <div className="flex items-center justify-center gap-1.5 text-xs font-extrabold tracking-wide uppercase">
              {hud === "AMBER_WAIT_PHOTO" || hud === "HOLD_STEADY" ? (
                <AlertTriangle className="w-4 h-4 text-[#D97706] shrink-0" />
              ) : hud === "GREEN_LOCKED" ? (
                <CheckCircle2 className="w-4 h-4 text-[#059669] shrink-0" />
              ) : hud === "SUPERVISOR_LIVE" ? (
                <Radio className="w-4 h-4 text-[#E11D48] shrink-0" />
              ) : (
                <Camera className="w-4 h-4 text-[#FF4C01] shrink-0" />
              )}
              <span className="truncate">{session.badgeBanner}</span>
            </div>
            <p className="text-[11px] text-[#6B6862] mt-1 line-clamp-2 leading-snug">
              {session.badgeSubtext}
            </p>
            <div className="mt-2 flex items-center justify-center gap-1.5 text-[10px] font-mono tabular-nums">
              <span
                className={`px-1.5 py-0.5 rounded-md border ${
                  tel.blurCheck === "PASS"
                    ? "bg-emerald-50 text-[#059669] border-emerald-200"
                    : "bg-amber-100 text-[#D97706] border-amber-300"
                }`}
              >
                IMU {tel.gyroRms} ({tel.blurCheck})
              </span>
              <span className="px-1.5 py-0.5 rounded-md bg-[#ECEAE4] text-[#141413] font-semibold">
                {stdDone}/{stdItems.length || 6} PBT
              </span>
            </div>
          </div>

          {/* Capacitive Touch Action Row */}
          <div className="grid grid-cols-3 gap-1.5 pt-1">
            <button
              type="button"
              disabled={busy}
              onClick={onSnap}
              className="rounded-xl bg-[#FF4C01] hover:bg-[#E54200] active:scale-95 disabled:opacity-50 text-white font-bold text-xs py-2.5 flex flex-col items-center justify-center gap-0.5 transition shadow-xs cursor-pointer"
            >
              <Camera className="w-4 h-4" />
              <span>{busy ? "..." : "SNAP"}</span>
            </button>

            <button
              type="button"
              onClick={() => {
                onExplainOwner(nextLang);
                setLangIndex((i) => (i + 1) % LANG_CYCLE.length);
              }}
              className="rounded-xl bg-[#ECEAE4] hover:bg-[#E2DFD7] active:scale-95 border border-[#D9D6CE] text-[#141413] font-bold text-xs py-2.5 flex flex-col items-center justify-center gap-0.5 transition cursor-pointer"
            >
              <Languages className="w-4 h-4 text-[#FF4C01]" />
              <span>OWNER {nextLang}</span>
            </button>

            <button
              type="button"
              onClick={onEscalate}
              className="rounded-xl bg-[#E11D48] hover:bg-rose-700 active:scale-95 text-white font-bold text-xs py-2.5 flex flex-col items-center justify-center gap-0.5 transition shadow-xs cursor-pointer"
            >
              {session.supervisorConnected ? (
                <PhoneCall className="w-4 h-4 animate-bounce" />
              ) : (
                <ShieldAlert className="w-4 h-4" />
              )}
              <span>{session.supervisorConnected ? "LIVE HQ" : "SOS HQ"}</span>
            </button>
          </div>
        </div>

        {/* Bottom Speaker Grille + Haptic Indicator */}
        <div className="flex items-center justify-between px-3 pt-2.5 text-[9px] font-mono text-[#6B6862]">
          <span>VOL {session.deviceInfo?.volume ?? 80}% · AINS</span>
          <div className="flex gap-1">
            {[1, 2, 3, 4, 5, 6].map((dot) => (
              <span
                key={dot}
                className="w-1 h-1 rounded-full bg-[#141413]/35 inline-block"
              />
            ))}
          </div>
          <span className={buzzing ? "text-[#FF4C01] font-bold" : ""}>
            {buzzing ? "HAPTIC BUZZ" : "HAPTIC OK"}
          </span>
        </div>
      </div>
    </div>
  );
}
