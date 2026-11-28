"use client";

import React, { useEffect, useState } from "react";
import {
  AlertTriangle,
  Camera,
  Check,
  CheckCircle2,
  Circle,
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

const SECTOR_LABEL: Record<"LICENCE" | "SIGNBOARD" | "HYGIENE", string> = {
  LICENCE: "Licence",
  SIGNBOARD: "Signboard",
  HYGIENE: "Hygiene",
};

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
    if (typeof navigator !== "undefined" && "vibrate" in navigator) {
      if (session.lastHaptic === "DOUBLE_SHAKY_WARN") {
        navigator.vibrate([90, 60, 90]);
      } else if (session.lastHaptic === "TRIPLE_ALERT") {
        navigator.vibrate([120, 60, 120, 60, 160]);
      } else {
        navigator.vibrate(140);
      }
    }
    const startTimer = setTimeout(() => setBuzzing(true), 0);
    const stopTimer = setTimeout(() => setBuzzing(false), 650);
    return () => {
      clearTimeout(startTimer);
      clearTimeout(stopTimer);
    };
  }, [session.lastHapticAt, session.lastHaptic]);

  const hud = session.badgeHud;
  const tel = session.latestSensorTelemetry;
  const stdItems = session.standardChecklist || [];
  const stdDone = stdItems.filter((i) => i.status !== "PENDING").length;
  const nextLang = LANG_CYCLE[langIndex % LANG_CYCLE.length];

  const accentClasses =
    hud === "AMBER_WAIT_PHOTO" || hud === "HOLD_STEADY"
      ? "border-amber-500/45 bg-amber-500/[0.09] text-amber-950"
      : hud === "GREEN_LOCKED"
      ? "border-emerald-600/35 bg-emerald-500/[0.08] text-emerald-950"
      : hud === "SUPERVISOR_LIVE"
      ? "border-rose-600/35 bg-rose-500/[0.08] text-rose-950"
      : "border-[#141413]/[0.1] bg-white text-[#141413]";

  return (
    <div className="flex flex-col items-center">
      {/* Outer ESP-Mosaico Physical Hardware Chassis */}
      <div
        className={`relative rounded-[28px] bg-gradient-to-b from-[#FAF8F4] to-[#E9E5DC] p-3.5 shadow-[0_14px_32px_-10px_rgba(20,20,19,0.16)] transition-transform duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] ${
          buzzing ? "scale-[1.015] ring-2 ring-[#FF4C01]/50" : ""
        }`}
      >
        {/* Left H2 Detachable OV3640 Camera Module Tab */}
        <div
          title="Left H2 Expansion Slot — OV3640 DVP Camera and LED Flash"
          className="absolute -left-5 top-12 w-5 h-24 rounded-l-lg bg-[#1A1A18] flex flex-col items-center justify-center gap-2"
        >
          <div className="w-3 h-3 rounded-full bg-[#141413] ring-2 ring-[#FF4C01]" />
          <div
            className={`w-2 h-2 rounded-full transition-colors duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] ${
              busy
                ? "bg-[#FF4C01]"
                : session.deviceOnline
                ? "bg-[#10B981]"
                : "bg-[#A8A29E]"
            }`}
          />
          <span className="text-[7px] font-mono tracking-wider text-[#B8B4AC] [writing-mode:vertical-rl] rotate-180">
            H2 CAM
          </span>
        </div>

        {/* Top Hardware Telemetry Bar */}
        <div className="flex items-center justify-between px-2 pb-2 text-[10px] font-mono font-medium text-[#5C5953] tabular-nums">
          <span>ESP-MOSAICO · S31</span>
          <span className="flex items-center gap-1.5 text-[#141413]">
            <span
              className={`inline-block w-1.5 h-1.5 rounded-full ${
                session.deviceOnline ? "bg-[#059669]" : "bg-[#FF4C01]"
              }`}
            />
            {session.deviceOnline
              ? session.deviceInfo?.ip || "WI-FI"
              : session.officerBadgeId}
          </span>
        </div>

        {/* 2.16" 480x480 Square AMOLED Screen */}
        <div className="w-[304px] h-[304px] rounded-2xl bg-[#F6F4EE] ring-[3px] ring-[#141413] p-3 flex flex-col justify-between text-[#141413] overflow-hidden relative">
          {/* Status Bar */}
          <div className="flex items-center justify-between text-[10px] font-mono text-[#5C5953] tabular-nums">
            <span
              className={`flex items-center gap-1 font-semibold ${
                session.agoraAgentRunning ? "text-[#047857]" : "text-[#C83800]"
              }`}
            >
              <Wifi className="w-3 h-3" />
              {session.agoraAgentRunning ? "AI" : "IOT"}
            </span>
            <span className="flex items-center gap-1 text-[#141413] font-medium">
              <Compass className="w-3 h-3 text-[#FF4C01]" />
              {tel.compassDeg}° {tel.compassCardinal} ·{" "}
              {tel.pitchDeg >= 0 ? `+${tel.pitchDeg}°` : `${tel.pitchDeg}°`}
            </span>
            <span>{session.deviceInfo?.language || "EN"}</span>
          </div>

          {/* 3-Sector Inspection Indicators */}
          <div className="grid grid-cols-3 gap-1.5 my-1">
            {(["LICENCE", "SIGNBOARD", "HYGIENE"] as const).map((cat) => {
              const item = session.checklist[cat];
              const hasPending = session.evidence.some(
                (e) => e.category === cat && e.status !== "LOCKED"
              );
              return (
                <div
                  key={cat}
                  className={`rounded-lg px-1.5 py-1.5 text-center border text-[11px] font-semibold transition-colors duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] ${
                    item.checked
                      ? "bg-emerald-500/[0.1] border-emerald-600/25 text-[#047857]"
                      : hasPending
                      ? "bg-amber-500/[0.12] border-amber-600/30 text-[#9A5200]"
                      : "bg-[#ECE9E1] border-[#141413]/[0.08] text-[#5C5953]"
                  }`}
                >
                  <div className="truncate">{SECTOR_LABEL[cat]}</div>
                  <div className="mt-0.5 flex items-center justify-center gap-1 text-[10px] font-medium">
                    {item.checked ? (
                      <>
                        <Check className="w-2.5 h-2.5" />
                        <span>Bound</span>
                      </>
                    ) : hasPending ? (
                      <>
                        <AlertTriangle className="w-2.5 h-2.5" />
                        <span>Wait</span>
                      </>
                    ) : (
                      <>
                        <Circle className="w-2.5 h-2.5" />
                        <span>Open</span>
                      </>
                    )}
                  </div>
                </div>
              );
            })}
          </div>

          {/* Center Dynamic HUD Panel */}
          <div
            className={`rounded-xl border px-3 py-2.5 text-center transition-colors duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] ${accentClasses}`}
          >
            <div className="flex items-center justify-center gap-1.5 text-xs font-bold tracking-[-0.01em]">
              {hud === "AMBER_WAIT_PHOTO" || hud === "HOLD_STEADY" ? (
                <AlertTriangle className="w-3.5 h-3.5 text-[#9A5200] shrink-0" />
              ) : hud === "GREEN_LOCKED" ? (
                <CheckCircle2 className="w-3.5 h-3.5 text-[#047857] shrink-0" />
              ) : hud === "SUPERVISOR_LIVE" ? (
                <Radio className="w-3.5 h-3.5 text-[#BE123C] shrink-0" />
              ) : (
                <Camera className="w-3.5 h-3.5 text-[#FF4C01] shrink-0" />
              )}
              <span className="truncate">{session.badgeBanner}</span>
            </div>
            <p className="text-[11px] text-[#5C5953] mt-1 line-clamp-2 leading-snug">
              {session.badgeSubtext}
            </p>
            <div className="mt-2 flex items-center justify-center gap-1.5 text-[10px] font-mono tabular-nums">
              <span
                className={`px-1.5 py-0.5 rounded border ${
                  tel.blurCheck === "PASS"
                    ? "bg-emerald-500/[0.08] text-[#047857] border-emerald-600/20"
                    : "bg-amber-500/[0.12] text-[#9A5200] border-amber-600/30"
                }`}
              >
                IMU {tel.gyroRms}
              </span>
              <span className="px-1.5 py-0.5 rounded bg-[#ECE9E1] text-[#141413] font-medium">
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
              className="rounded-lg bg-[#FF4C01] hover:bg-[#E04300] active:scale-[0.98] disabled:opacity-50 text-white font-semibold text-xs py-2 flex flex-col items-center justify-center gap-0.5 transition-[background-color,transform] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
            >
              <Camera className="w-3.5 h-3.5" />
              <span>{busy ? "..." : "Snap"}</span>
            </button>

            <button
              type="button"
              onClick={() => {
                onExplainOwner(nextLang);
                setLangIndex((i) => (i + 1) % LANG_CYCLE.length);
              }}
              className="rounded-lg bg-white hover:bg-[#ECE9E1] active:scale-[0.98] border border-[#141413]/[0.12] text-[#141413] font-semibold text-xs py-2 flex flex-col items-center justify-center gap-0.5 transition-[background-color,transform] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
            >
              <Languages className="w-3.5 h-3.5 text-[#FF4C01]" />
              <span>Owner {nextLang}</span>
            </button>

            <button
              type="button"
              onClick={onEscalate}
              className="rounded-lg bg-[#BE123C] hover:bg-[#9F1239] active:scale-[0.98] text-white font-semibold text-xs py-2 flex flex-col items-center justify-center gap-0.5 transition-[background-color,transform] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
            >
              {session.supervisorConnected ? (
                <PhoneCall className="w-3.5 h-3.5" />
              ) : (
                <ShieldAlert className="w-3.5 h-3.5" />
              )}
              <span>{session.supervisorConnected ? "Live HQ" : "SOS HQ"}</span>
            </button>
          </div>
        </div>

        {/* Bottom Speaker Grille + Haptic Readout */}
        <div className="flex items-center justify-between px-3 pt-2.5 text-[10px] font-mono text-[#5C5953] tabular-nums">
          <span>VOL {session.deviceInfo?.volume ?? 80}%</span>
          <div className="flex gap-1" aria-hidden="true">
            {[1, 2, 3, 4, 5, 6].map((dot) => (
              <span
                key={dot}
                className="w-1 h-1 rounded-full bg-[#141413]/30 inline-block"
              />
            ))}
          </div>
          <span className={buzzing ? "text-[#C83800] font-semibold" : ""}>
            {buzzing ? "HAPTIC ON" : "HAPTIC OK"}
          </span>
        </div>
      </div>
    </div>
  );
}
