"use client";

import React, { useCallback, useEffect, useRef, useState } from "react";
import Link from "next/link";
import {
  AlertOctagon,
  AlertTriangle,
  Camera,
  CheckCircle2,
  ChevronDown,
  FileCheck2,
  Link2,
  Mic,
  Printer,
  Radio,
  RefreshCw,
  Send,
  ShieldCheck,
  SlidersHorizontal,
  Smartphone,
  Upload,
  Volume2,
  VolumeX,
} from "lucide-react";
import { MosaicoBadgeBezel } from "@/components/MosaicoBadgeBezel";
import { AgoraRtcBar } from "@/components/AgoraRtcBar";
import type {
  EvidenceRecord,
  InspectionCategory,
  InspectionSession,
  OwnerLanguage,
  SeverityLevel,
  StandardChecklistItem,
} from "@/lib/types";

const OWNER_LANGUAGES: {
  code: OwnerLanguage;
  label: string;
  bcp47: string;
}[] = [
  { code: "BM", label: "Bahasa Melayu", bcp47: "ms-MY" },
  { code: "EN", label: "English", bcp47: "en-US" },
  { code: "ZH", label: "中文", bcp47: "zh-CN" },
  { code: "TA", label: "தமிழ்", bcp47: "ta-IN" },
];

const QUICK_PROMPTS = [
  "Snap licence",
  "Confirm Class B licence mismatch",
  "Uncovered raw chicken by sink",
  "Patch in Senior Officer",
] as const;

const EXTRA_REHEARSAL_PROMPTS = [
  "Snap signboard",
  "Log missing DBKL permit & BM size on signboard",
  "Did I miss anything?",
] as const;

const CATEGORY_LABEL: Record<InspectionCategory, string> = {
  LICENCE: "Licence",
  SIGNBOARD: "Signboard",
  HYGIENE: "Hygiene",
};

const SEVERITY_META: Record<
  SeverityLevel,
  { label: string; dotClass: string; textClass: string }
> = {
  COMPLIANT: {
    label: "Compliant",
    dotClass: "bg-[#059669]",
    textClass: "text-[#047857]",
  },
  MINOR_BREACH: {
    label: "Minor Breach",
    dotClass: "bg-[#FF4C01]",
    textClass: "text-[#C83800]",
  },
  CLASS_B_VIOLATION: {
    label: "Class B Violation",
    dotClass: "bg-[#D97706]",
    textClass: "text-[#9A5200]",
  },
  CRITICAL_HAZARD: {
    label: "Critical Hazard",
    dotClass: "bg-[#BE123C]",
    textClass: "text-[#BE123C]",
  },
};

function speakAloud(text: string, langHint?: OwnerLanguage) {
  if (typeof window === "undefined" || !("speechSynthesis" in window)) return;
  try {
    window.speechSynthesis.cancel();
    const utter = new SpeechSynthesisUtterance(text);
    const bcp =
      langHint === "ZH"
        ? "zh-CN"
        : langHint === "BM"
        ? "ms-MY"
        : langHint === "TA"
        ? "ta-IN"
        : "en-US";
    utter.lang = bcp;
    utter.rate = 1.02;

    const voices = window.speechSynthesis.getVoices();
    if (voices && voices.length > 0) {
      const prefix = bcp.slice(0, 2).toLowerCase();
      const exact = voices.find(
        (v) => v.lang.toLowerCase() === bcp.toLowerCase()
      );
      const partial = voices.find((v) =>
        v.lang.toLowerCase().startsWith(prefix)
      );
      if (exact) utter.voice = exact;
      else if (partial) utter.voice = partial;
    }

    window.speechSynthesis.speak(utter);
  } catch {
    // ignore speech synthesis errors
  }
}

export default function RondaCommandPortal() {
  const [session, setSession] = useState<InspectionSession | null>(null);
  const [busy, setBusy] = useState(false);
  const [readoutBusyLang, setReadoutBusyLang] = useState<OwnerLanguage | null>(
    null
  );
  const [voiceInput, setVoiceInput] = useState("");
  const [listening, setListening] = useState(false);
  const [lastAgentSpeech, setLastAgentSpeech] = useState<string>(
    "RondaAI badge online. Point ESP-Mosaico and tap Snap & Scan for Malaysian PBT visual analysis."
  );
  const [ttsEnabled, setTtsEnabled] = useState(true);

  // Sensor & prop scene controls (synced with ESP-Mosaico scans)
  const [selectedPreset, setSelectedPreset] =
    useState<InspectionCategory>("LICENCE");
  const [pitchDeg, setPitchDeg] = useState<number>(4);
  const [compassDeg, setCompassDeg] = useState<number>(48);
  const [gyroRms, setGyroRms] = useState<number>(0.12);

  // Track last auto-spoken owner readout timestamp so ESP-Mosaico triggers auto-TTS seamlessly
  const initializedReadoutRef = useRef<boolean>(false);
  const lastSpokenReadoutTsRef = useRef<number>(0);

  // Subscribe to real-time SSE stream + Cloudflare-safe polling fallback
  useEffect(() => {
    const pullState = () =>
      fetch("/api/state", { cache: "no-store" })
        .then((r) => r.json())
        .then((data) => setSession(data))
        .catch(() => undefined);

    pullState();
    const pollId = setInterval(pullState, 2000);

    const es = new EventSource("/api/events");
    es.onmessage = (evt) => {
      try {
        const updated = JSON.parse(evt.data) as InspectionSession;
        setSession(updated);
      } catch {
        // ignore keep-alive
      }
    };
    return () => {
      clearInterval(pollId);
      es.close();
    };
  }, []);

  // Auto-speak multilingual shop-owner readout whenever timestamp increments (web OR physical ESP-Mosaico)
  useEffect(() => {
    if (!session) return;
    const readout = session.lastOwnerReadout;
    if (!initializedReadoutRef.current) {
      initializedReadoutRef.current = true;
      lastSpokenReadoutTsRef.current = readout?.timestamp ?? 0;
      return;
    }
    if (readout && readout.timestamp > lastSpokenReadoutTsRef.current) {
      lastSpokenReadoutTsRef.current = readout.timestamp;
      setLastAgentSpeech(readout.text);
      if (ttsEnabled) {
        speakAloud(readout.text, readout.language);
      }
    }
  }, [session, ttsEnabled]);

  const applyPresetTelemetry = (cat: InspectionCategory) => {
    setSelectedPreset(cat);
    const nextPitch = cat === "SIGNBOARD" ? 36 : cat === "HYGIENE" ? -38 : 4;
    const nextCompass =
      cat === "SIGNBOARD" ? 184 : cat === "HYGIENE" ? 92 : 48;
    setPitchDeg(nextPitch);
    setCompassDeg(nextCompass);
    setGyroRms(0.12);
    fetch("/api/state", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        action: "telemetry",
        pitchDeg: nextPitch,
        compassDeg: nextCompass,
        gyroRms: 0.12,
        presetHint: cat,
      }),
    }).catch(() => undefined);
  };

  const handleSnapEvidence = useCallback(
    async (
      overrideGyro?: number,
      overrideCat?: InspectionCategory,
      explicitPhotoDataUrl?: string
    ) => {
      setBusy(true);
      try {
        const uploadedPhoto = explicitPhotoDataUrl;
        const cat = overrideCat || selectedPreset;
        const res = await fetch("/api/state", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({
            action: "capture",
            photoDataUrl: uploadedPhoto,
            expectedCategory: uploadedPhoto ? undefined : cat,
            presetHint: cat,
            compassDeg,
            pitchDeg,
            gyroRms: typeof overrideGyro === "number" ? overrideGyro : gyroRms,
          }),
        });
        const json = await res.json();
        if (json.session) setSession(json.session);
        if (json.spokenReply) {
          setLastAgentSpeech(json.spokenReply);
          if (ttsEnabled) speakAloud(json.spokenReply);
        }
      } finally {
        setBusy(false);
      }
    },
    [selectedPreset, compassDeg, pitchDeg, gyroRms, ttsEnabled]
  );

  const handlePhotoUpload = async (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    e.target.value = "";
    if (!file) return;

    try {
      const dataUrl = await new Promise<string>((resolve, reject) => {
        const reader = new FileReader();
        reader.onerror = () => reject(new Error("Failed to read uploaded photo"));
        reader.onload = () => {
          const raw = String(reader.result || "");
          const img = new Image();
          img.onload = () => {
            const maxDim = 1280;
            let { width, height } = img;
            if (width > maxDim || height > maxDim) {
              const scale = maxDim / Math.max(width, height);
              width = Math.round(width * scale);
              height = Math.round(height * scale);
            }
            const canvas = document.createElement("canvas");
            canvas.width = width;
            canvas.height = height;
            const ctx = canvas.getContext("2d");
            if (!ctx) {
              resolve(raw);
              return;
            }
            ctx.drawImage(img, 0, 0, width, height);
            resolve(canvas.toDataURL("image/jpeg", 0.85));
          };
          img.onerror = () => resolve(raw);
          img.src = raw;
        };
        reader.readAsDataURL(file);
      });

      await handleSnapEvidence(0.12, undefined, dataUrl);
    } catch {
      // ignore unreadable photo
    }
  };

  const handleToggleChecklistItem = async (itemId: string) => {
    try {
      const res = await fetch("/api/state", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          action: "toggle_checklist",
          itemId,
        }),
      });
      const json = await res.json();
      if (json.session) setSession(json.session);
    } catch {
      // ignore transient error
    }
  };

  const sendVoiceTurn = async (textToProcess?: string) => {
    const utterance = (textToProcess ?? voiceInput).trim();
    if (!utterance) return;
    setBusy(true);
    setVoiceInput("");
    try {
      const res = await fetch("/api/voice-turn", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ utterance }),
      });
      const json = await res.json();
      if (json.session) setSession(json.session);
      if (
        json.spokenReply &&
        !String(json.toolTriggered || "").startsWith("explain_owner_")
      ) {
        setLastAgentSpeech(json.spokenReply);
        if (ttsEnabled) speakAloud(json.spokenReply, "EN");
      }
    } finally {
      setBusy(false);
    }
  };

  const startBrowserSpeechRecognition = () => {
    const SpeechRec =
      (window as unknown as { SpeechRecognition?: new () => unknown })
        .SpeechRecognition ||
      (window as unknown as { webkitSpeechRecognition?: new () => unknown })
        .webkitSpeechRecognition;

    if (!SpeechRec) {
      alert(
        "Browser SpeechRecognition requires Chrome or Edge. You can type or select any quick prompt instead."
      );
      return;
    }

    const rec = new SpeechRec() as {
      lang: string;
      interimResults: boolean;
      onstart: () => void;
      onend: () => void;
      onresult: (e: { results: { 0: { transcript: string } }[] }) => void;
      start: () => void;
    };
    rec.lang = "en-US";
    rec.interimResults = false;
    rec.onstart = () => setListening(true);
    rec.onend = () => setListening(false);
    rec.onresult = (event) => {
      const transcript = event.results?.[0]?.[0]?.transcript;
      if (transcript) {
        sendVoiceTurn(transcript);
      }
    };
    rec.start();
  };

  const handleExplainOwner = async (lang: OwnerLanguage) => {
    setReadoutBusyLang(lang);
    try {
      const res = await fetch("/api/state", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ action: "explain_owner", language: lang }),
      });
      const json = await res.json();
      if (json.session) setSession(json.session);
    } finally {
      setReadoutBusyLang(null);
    }
  };

  const handleEscalateSupervisor = async () => {
    const res = await fetch("/api/state", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        action: "escalate_supervisor",
        reason:
          "Shop owner disputing Class B licence activity mismatch & hygiene notice",
      }),
    });
    const json = await res.json();
    if (json.session) setSession(json.session);
    if (json.spokenReply) {
      setLastAgentSpeech(json.spokenReply);
      if (ttsEnabled) speakAloud(json.spokenReply);
    }
  };

  const handleReset = async () => {
    const res = await fetch("/api/state", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ action: "reset" }),
    });
    const json = await res.json();
    if (json.session) setSession(json.session);
    setLastAgentSpeech(
      "Inspection reset. Ready to verify all 6 statutory Malaysian PBT items."
    );
  };

  // Architectural skeleton matching the 2-column workspace while hydrating
  if (!session) {
    return (
      <div className="min-h-screen flex flex-col">
        <header className="sticky top-0 z-30 border-b border-[#141413]/[0.08] bg-[#F6F4EE]/85 backdrop-blur-xl">
          <div className="max-w-[1360px] mx-auto px-5 sm:px-6 h-14 flex items-center justify-between">
            <div className="flex items-center gap-2.5">
              <div className="w-7 h-7 rounded-lg bg-[#FF4C01] flex items-center justify-center">
                <ShieldCheck className="w-4 h-4 text-white" />
              </div>
              <span className="text-[15px] font-bold tracking-[-0.02em] text-[#141413]">
                Ronda<span className="text-[#FF4C01]">AI</span>
              </span>
            </div>
            <span className="text-xs text-[#5C5953]">
              Loading inspection session...
            </span>
          </div>
        </header>
        <main className="max-w-[1360px] w-full mx-auto flex-1 grid grid-cols-1 lg:grid-cols-12 gap-7 px-5 sm:px-6 py-7">
          <div className="lg:col-span-5 flex flex-col gap-5">
            <div className="h-[420px] rounded-2xl bg-white/60 border border-[#141413]/[0.07]" />
            <div className="h-[190px] rounded-2xl bg-white/60 border border-[#141413]/[0.07]" />
          </div>
          <div className="lg:col-span-7 flex flex-col gap-5">
            <div className="h-[88px] rounded-2xl bg-white/60 border border-[#141413]/[0.07]" />
            <div className="h-[430px] rounded-2xl bg-white/60 border border-[#141413]/[0.07]" />
          </div>
        </main>
      </div>
    );
  }

  const unboundRecords = session.evidence.filter((e) => e.status !== "LOCKED");
  const lockedCount = session.evidence.filter(
    (e) => e.status === "LOCKED"
  ).length;
  const standardChecklist = session.standardChecklist || [];
  const stdPassCount = standardChecklist.filter(
    (i) => i.status === "PASS"
  ).length;
  const stdViolationCount = standardChecklist.filter(
    (i) => i.status === "VIOLATION"
  ).length;
  const stdInspectedCount = stdPassCount + stdViolationCount;

  const activeReadout = session.lastOwnerReadout;
  const activeReadoutLang: OwnerLanguage =
    activeReadout?.language || session.ownerExplanationLang || "EN";
  const activeReadoutText =
    activeReadout?.text || session.ownerExplanationText || "";

  const deviceInfo = session.deviceInfo;
  const latestEvidence = session.evidence[0] ?? null;
  const latestPhotoUrl = latestEvidence?.photoDataUrl ?? null;

  const councilShort =
    session.councilName.match(/\(([^)]+)\)/)?.[1] ?? session.councilName;

  return (
    <div className="min-h-screen text-[#141413] flex flex-col">
      {/* Crisp Single-Row Sticky Command Header */}
      <header className="sticky top-0 z-30 border-b border-[#141413]/[0.08] bg-[#F6F4EE]/85 backdrop-blur-xl">
        <div className="max-w-[1360px] mx-auto px-5 sm:px-6 min-h-14 py-2 flex flex-wrap items-center justify-between gap-x-4 gap-y-2">
          {/* Left: Brand Mark + Inline Premise Metadata */}
          <div className="flex items-center gap-3 min-w-0">
            <div className="flex items-center gap-2 shrink-0">
              <div className="w-7 h-7 rounded-lg bg-[#FF4C01] flex items-center justify-center">
                <ShieldCheck className="w-4 h-4 text-white" strokeWidth={2.1} />
              </div>
              <h1 className="text-[16px] font-bold tracking-[-0.02em] text-[#141413]">
                Ronda<span className="text-[#FF4C01]">AI</span>
              </h1>
            </div>

            <span
              className="h-4 w-px bg-[#141413]/[0.14] hidden sm:block shrink-0"
              aria-hidden="true"
            />

            <p
              className="text-[13px] text-[#5C5953] truncate"
              title={`${session.premisesName} · ${session.councilName} · ${session.sessionId}`}
            >
              <span className="font-medium text-[#141413]">
                {session.premisesName}
              </span>
              <span className="mx-1.5 text-[#141413]/30">·</span>
              <span>{councilShort}</span>
            </p>
          </div>

          {/* Right: Agora Controls + Export PDF Primary CTA + Quiet Utility Actions */}
          <div className="flex flex-wrap items-center gap-1.5 sm:gap-2">
            <AgoraRtcBar
              session={session}
              roleLabel="SUPERVISOR"
              onStatusMessage={(msg) => setLastAgentSpeech(msg)}
            />

            <Link
              href="/report"
              target="_blank"
              className="h-9 px-3.5 rounded-lg bg-[#FF4C01] hover:bg-[#E04300] text-white text-xs font-semibold flex items-center gap-1.5 transition-[background-color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)]"
            >
              <FileCheck2 className="w-3.5 h-3.5" />
              <span>Export PDF</span>
            </Link>

            <span
              className="h-5 w-px bg-[#141413]/[0.1] hidden md:block mx-0.5"
              aria-hidden="true"
            />

            <div className="flex items-center gap-0.5">
              <Link
                href="/props"
                target="_blank"
                className="h-9 px-2.5 rounded-lg text-xs font-medium text-[#5C5953] hover:text-[#141413] hover:bg-[#141413]/[0.05] flex items-center gap-1.5 transition-[background-color,color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)]"
              >
                <Printer className="w-3.5 h-3.5" />
                <span>Props</span>
              </Link>

              <Link
                href="/badge"
                target="_blank"
                className="h-9 px-2.5 rounded-lg text-xs font-medium text-[#5C5953] hover:text-[#141413] hover:bg-[#141413]/[0.05] flex items-center gap-1.5 transition-[background-color,color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)]"
              >
                <Smartphone className="w-3.5 h-3.5" />
                <span>Badge</span>
              </Link>

              <button
                type="button"
                onClick={handleReset}
                title="Reset inspection session"
                className="h-9 px-2.5 rounded-lg text-xs font-medium text-[#5C5953] hover:text-[#141413] hover:bg-[#141413]/[0.05] flex items-center gap-1.5 transition-[background-color,color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
              >
                <RefreshCw className="w-3.5 h-3.5" />
                <span>Reset</span>
              </button>
            </div>
          </div>
        </div>
      </header>

      {/* Urgent Supervisor Escalation Alert Banner */}
      {session.supervisorRequested && !session.supervisorConnected && (
        <div className="bg-rose-50/95 border-b border-rose-600/20 px-5 sm:px-6 py-2.5">
          <div className="max-w-[1360px] mx-auto flex items-center gap-2.5 text-[13px] font-medium text-[#881337]">
            <Radio className="w-4 h-4 text-[#BE123C] shrink-0" />
            <span>
              Escalation from {session.officerName} (
              <span className="font-mono text-xs">{session.officerBadgeId}</span>
              ): &ldquo;{session.supervisorReason}&rdquo; — Select{" "}
              <strong className="font-semibold underline decoration-[#BE123C]/60">
                HQ RTC
              </strong>{" "}
              above to join the officer audio channel.
            </span>
          </div>
        </div>
      )}

      {/* Main 2-Column Editorial Workspace */}
      <main className="max-w-[1360px] w-full mx-auto flex-1 grid grid-cols-1 lg:grid-cols-12 gap-7 px-5 sm:px-6 py-7 items-start">
        {/* LEFT COLUMN (5 cols): Evidence & Verdict, Shop-Owner Readout, Voice + Collapsible Twin */}
        <section className="lg:col-span-5 flex flex-col gap-5">
          {/* 1. Latest Scanned Evidence & Malaysian Law Visual AI Verdict */}
          <div className="rounded-2xl bg-white/75 backdrop-blur-xl border border-[#141413]/[0.08] overflow-hidden">
            <div className="px-5 pt-4 pb-3.5 flex items-start justify-between gap-3">
              <div className="min-w-0">
                <h2 className="text-[15px] font-semibold tracking-[-0.015em] text-[#141413]">
                  Latest Scanned Evidence
                </h2>
                <div className="mt-1 flex flex-wrap items-center gap-x-2 gap-y-0.5 text-xs text-[#5C5953]">
                  <span className="inline-flex items-center gap-1.5">
                    <span
                      className={`w-1.5 h-1.5 rounded-full shrink-0 ${
                        session.deviceOnline ? "bg-[#059669]" : "bg-[#A8A29E]"
                      }`}
                    />
                    <span className="font-medium text-[#141413]">
                      ESP-Mosaico
                    </span>
                    <span>
                      {session.deviceOnline
                        ? `Online${
                            deviceInfo?.ssid ? ` · ${deviceInfo.ssid}` : ""
                          }`
                        : "Ready"}
                    </span>
                  </span>
                  {session.deviceOnline && deviceInfo?.ip && (
                    <span className="font-mono text-[11px] tabular-nums text-[#5C5953]">
                      · {deviceInfo.ip}
                    </span>
                  )}
                </div>
              </div>

              <label
                className={`h-8 px-3 rounded-lg text-xs font-medium flex items-center gap-1.5 border shrink-0 transition-[background-color,border-color,color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] ${
                  busy
                    ? "bg-[#F6F4EE] border-[#141413]/[0.08] text-[#5C5953] opacity-60 cursor-not-allowed"
                    : "bg-white hover:bg-[#141413]/[0.04] border-[#141413]/[0.12] text-[#141413] cursor-pointer"
                }`}
              >
                <Upload className="w-3.5 h-3.5 text-[#FF4C01]" />
                <span>{busy ? "Scanning..." : "Upload Photo"}</span>
                <input
                  type="file"
                  accept="image/*"
                  capture="environment"
                  disabled={busy}
                  onChange={handlePhotoUpload}
                  className="sr-only"
                />
              </label>
            </div>

            {/* Clean 4:3 Image Viewport (zero overlay clutter) */}
            <div className="px-5 pb-4">
              <div className="relative rounded-xl overflow-hidden bg-[#EFECE4]/85 border border-[#141413]/[0.07] aspect-[4/3] flex items-center justify-center">
                {latestEvidence && latestPhotoUrl ? (
                  <>
                    {/* eslint-disable-next-line @next/next/no-img-element */}
                    <img
                      src={latestPhotoUrl}
                      alt={`Scanned evidence ${latestEvidence.id}`}
                      className="w-full h-full object-cover"
                    />
                    {busy && (
                      <div className="absolute inset-0 bg-[#141413]/40 backdrop-blur-[2px] flex items-center justify-center">
                        <span className="px-3.5 py-2 rounded-lg bg-white text-[#141413] text-xs font-medium">
                          Analyzing with Malaysian Law Visual AI...
                        </span>
                      </div>
                    )}
                  </>
                ) : (
                  <div className="px-6 py-8 flex flex-col items-center justify-center text-center gap-2">
                    <div className="w-10 h-10 rounded-xl bg-white/80 border border-[#141413]/[0.08] flex items-center justify-center mb-1">
                      <Camera
                        className="w-5 h-5 text-[#5C5953]"
                        strokeWidth={1.7}
                      />
                    </div>
                    <p className="text-sm font-medium text-[#141413]">
                      Ready for badge capture
                    </p>
                    <p className="text-xs text-[#5C5953] max-w-[34ch] leading-relaxed">
                      Point ESP-Mosaico and tap Snap &amp; Scan, or upload a
                      photo above to run Malaysian PBT visual analysis.
                    </p>
                    {busy && (
                      <p className="mt-1 text-xs font-medium text-[#C83800]">
                        Analyzing scanned photo...
                      </p>
                    )}
                  </div>
                )}
              </div>
            </div>

            {/* Malaysian Law Visual AI Verdict (separated by hairline, not a nested box) */}
            {latestEvidence && latestPhotoUrl && (
              <div className="border-t border-[#141413]/[0.07] px-5 py-4 flex flex-col gap-2.5">
                <div className="flex flex-wrap items-center justify-between gap-2">
                  <div className="flex items-center gap-2 text-xs">
                    <span className="font-mono font-semibold text-[#141413] tabular-nums">
                      {latestEvidence.id}
                    </span>
                    <span className="text-[#141413]/25">·</span>
                    <span className="font-medium text-[#141413]">
                      {CATEGORY_LABEL[latestEvidence.category]}
                    </span>
                    <span className="text-[#141413]/25">·</span>
                    <span
                      className={`inline-flex items-center gap-1.5 font-medium ${
                        SEVERITY_META[latestEvidence.severity].textClass
                      }`}
                    >
                      <span
                        className={`w-1.5 h-1.5 rounded-full ${
                          SEVERITY_META[latestEvidence.severity].dotClass
                        }`}
                      />
                      {SEVERITY_META[latestEvidence.severity].label}
                    </span>
                  </div>

                  <div className="font-mono text-[11px] text-[#5C5953] tabular-nums">
                    {latestEvidence.spatialProof
                      ? `${latestEvidence.spatialProof.compassDeg}° ${latestEvidence.spatialProof.compassCardinal} · `
                      : ""}
                    {latestEvidence.capturedAt} MYT
                  </div>
                </div>

                {latestEvidence.vlmSummary && (
                  <p className="text-[13px] text-[#141413] leading-relaxed">
                    {latestEvidence.vlmSummary}
                  </p>
                )}

                <div className="pt-2.5 border-t border-[#141413]/[0.06] flex items-center justify-between gap-3 text-[11px] text-[#5C5953]">
                  <span
                    className="truncate"
                    title={latestEvidence.bylawReference}
                  >
                    § {latestEvidence.bylawReference}
                  </span>
                  <span className="font-mono font-medium text-[#047857] tabular-nums shrink-0">
                    #{latestEvidence.hashSignature}
                  </span>
                </div>
              </div>
            )}
          </div>

          {/* 2. Shop-Owner Language Readout */}
          <div className="rounded-2xl bg-white/75 backdrop-blur-xl border border-[#141413]/[0.08] overflow-hidden">
            <div className="px-5 pt-4 pb-3 flex items-center justify-between gap-3">
              <h2 className="text-[15px] font-semibold tracking-[-0.015em] text-[#141413]">
                Shop-Owner Readout
              </h2>

              <button
                type="button"
                disabled={!activeReadoutText}
                onClick={() =>
                  activeReadoutText &&
                  speakAloud(activeReadoutText, activeReadoutLang)
                }
                className="h-8 px-3 rounded-lg bg-[#141413] hover:bg-[#2A2A27] disabled:opacity-35 text-white text-xs font-medium flex items-center gap-1.5 shrink-0 transition-[background-color,opacity] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
              >
                <Volume2 className="w-3.5 h-3.5" />
                <span>Read Aloud</span>
              </button>
            </div>

            {/* Segmented Language Control */}
            <div className="px-5 pb-4">
              <div
                role="group"
                aria-label="Shop-owner explanation language"
                className="grid grid-cols-2 sm:grid-cols-4 p-1 rounded-xl bg-[#141413]/[0.05] gap-1"
              >
                {OWNER_LANGUAGES.map((l) => {
                  const isActive =
                    activeReadoutLang === l.code && Boolean(activeReadoutText);
                  const isLoading = readoutBusyLang === l.code;
                  return (
                    <button
                      key={l.code}
                      type="button"
                      disabled={readoutBusyLang !== null}
                      onClick={() => handleExplainOwner(l.code)}
                      className={`h-8 px-2 rounded-lg text-xs truncate transition-[background-color,color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer ${
                        isActive
                          ? "bg-white text-[#141413] font-semibold shadow-[0_1px_2px_rgba(20,20,19,0.08)]"
                          : "text-[#5C5953] hover:text-[#141413] font-medium"
                      }`}
                    >
                      {isLoading ? "Updating..." : l.label}
                    </button>
                  );
                })}
              </div>
            </div>

            {/* Readout Text (hairline separated, not nested) */}
            <div className="border-t border-[#141413]/[0.07] px-5 py-4">
              {activeReadoutText ? (
                <div className="space-y-2.5">
                  <p className="text-[13.5px] text-[#141413] leading-relaxed">
                    {activeReadoutText}
                  </p>
                  <div className="flex items-center justify-between gap-2 text-[11px] text-[#5C5953]">
                    <span>Plain-language 14-day rectification notice</span>
                    {activeReadout?.timestamp ? (
                      <span className="font-mono tabular-nums shrink-0">
                        {new Date(activeReadout.timestamp).toLocaleTimeString(
                          "en-MY",
                          { hour12: false }
                        )}{" "}
                        MYT
                      </span>
                    ) : null}
                  </div>
                </div>
              ) : (
                <p className="text-[13px] text-[#5C5953] leading-relaxed">
                  Select a language above or trigger Owner Readout on
                  ESP-Mosaico to generate and speak a plain-language 14-day
                  rectification notice.
                </p>
              )}
            </div>
          </div>

          {/* 3. Officer Voice Input & Collapsible Hardware Simulator */}
          <div className="rounded-2xl bg-white/75 backdrop-blur-xl border border-[#141413]/[0.08] overflow-hidden">
            <div className="p-5 flex flex-col gap-3.5">
              <div className="flex items-center justify-between gap-2">
                <h2 className="text-[15px] font-semibold tracking-[-0.015em] text-[#141413]">
                  Officer Voice Input
                </h2>
                <button
                  type="button"
                  onClick={() => setTtsEnabled((prev) => !prev)}
                  className={`h-7 px-2.5 rounded-lg text-xs font-medium flex items-center gap-1.5 border transition-[background-color,border-color,color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer ${
                    ttsEnabled
                      ? "bg-[#FF4C01]/[0.08] border-[#FF4C01]/25 text-[#C83800]"
                      : "bg-white border-[#141413]/[0.12] text-[#5C5953] hover:text-[#141413]"
                  }`}
                >
                  {ttsEnabled ? (
                    <Volume2 className="w-3.5 h-3.5" />
                  ) : (
                    <VolumeX className="w-3.5 h-3.5" />
                  )}
                  <span>{ttsEnabled ? "Auto-TTS On" : "Auto-TTS Muted"}</span>
                </button>
              </div>

              <p className="text-[13px] text-[#5C5953] leading-relaxed">
                &ldquo;{lastAgentSpeech}&rdquo;
              </p>

              {/* Command Bar */}
              <form
                onSubmit={(e) => {
                  e.preventDefault();
                  sendVoiceTurn();
                }}
                className="flex items-center gap-2"
              >
                <button
                  type="button"
                  onClick={startBrowserSpeechRecognition}
                  className={`h-9 px-3 rounded-lg font-medium text-xs flex items-center gap-1.5 shrink-0 transition-[background-color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer ${
                    listening
                      ? "bg-[#BE123C] text-white"
                      : "bg-[#FF4C01] hover:bg-[#E04300] text-white"
                  }`}
                >
                  <Mic className="w-3.5 h-3.5" />
                  <span>{listening ? "Listening" : "Speak"}</span>
                </button>

                <input
                  type="text"
                  value={voiceInput}
                  onChange={(e) => setVoiceInput(e.target.value)}
                  placeholder="Speak or type an officer note..."
                  className="h-9 flex-1 min-w-0 rounded-lg bg-white border border-[#141413]/[0.12] px-3 text-[13px] text-[#141413] placeholder:text-[#5C5953]/70 focus:border-[#FF4C01]"
                />

                <button
                  type="submit"
                  disabled={busy || !voiceInput.trim()}
                  aria-label="Send officer voice command"
                  className="h-9 w-9 rounded-lg bg-[#141413] hover:bg-[#2A2A27] disabled:opacity-35 text-white flex items-center justify-center shrink-0 transition-[background-color,opacity] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
                >
                  <Send className="w-3.5 h-3.5" />
                </button>
              </form>

              {/* 4 Concise Single-Line Quick Prompts */}
              <div className="grid grid-cols-1 sm:grid-cols-2 gap-1.5">
                {QUICK_PROMPTS.map((prompt) => (
                  <button
                    key={prompt}
                    type="button"
                    disabled={busy}
                    onClick={() => sendVoiceTurn(prompt)}
                    className="h-8 px-2.5 rounded-lg text-left text-xs text-[#141413] bg-[#F6F4EE]/90 hover:bg-[#141413]/[0.06] border border-[#141413]/[0.08] truncate transition-[background-color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer disabled:opacity-50"
                    title={prompt}
                  >
                    {prompt}
                  </button>
                ))}
              </div>
            </div>

            {/* Collapsible Hardware Digital Twin & Stage Demo Controls */}
            <details className="group border-t border-[#141413]/[0.07]">
              <summary className="px-5 py-3.5 flex items-center justify-between text-[13px] font-medium text-[#5C5953] hover:text-[#141413] transition-colors duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer select-none list-none [&::-webkit-details-marker]:hidden">
                <span className="flex items-center gap-2">
                  <SlidersHorizontal className="w-3.5 h-3.5" />
                  <span>Hardware Digital Twin &amp; Demo Controls</span>
                </span>
                <ChevronDown className="w-4 h-4 transition-transform duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] group-open:rotate-180" />
              </summary>

              <div className="border-t border-[#141413]/[0.06] px-5 py-5 flex flex-col gap-5">
                {/* Interactive ESP-Mosaico Physical Twin */}
                <MosaicoBadgeBezel
                  session={session}
                  onSnap={() => handleSnapEvidence()}
                  onExplainOwner={handleExplainOwner}
                  onEscalate={handleEscalateSupervisor}
                  busy={busy}
                />

                {/* Prop Scene Presets & Blur Gate Trigger */}
                <div className="pt-4 border-t border-[#141413]/[0.07] flex flex-col gap-3">
                  <div className="grid grid-cols-2 gap-2">
                    {(
                      [
                        { cat: "LICENCE" as const, label: "Licence (+4°)" },
                        { cat: "SIGNBOARD" as const, label: "Signboard (+36°)" },
                        { cat: "HYGIENE" as const, label: "Hygiene (-38°)" },
                      ] as const
                    ).map((p) => (
                      <button
                        key={p.cat}
                        type="button"
                        onClick={() => applyPresetTelemetry(p.cat)}
                        className={`h-9 px-3 rounded-lg text-xs font-medium border transition-[background-color,border-color,color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer ${
                          selectedPreset === p.cat
                            ? "bg-[#FF4C01] border-[#FF4C01] text-white"
                            : "bg-white border-[#141413]/[0.12] text-[#141413] hover:bg-[#141413]/[0.04]"
                        }`}
                      >
                        {p.label}
                      </button>
                    ))}

                    <button
                      type="button"
                      onClick={() => handleSnapEvidence(1.24)}
                      className="h-9 px-3 rounded-lg text-xs font-medium border border-amber-600/30 bg-amber-500/[0.08] hover:bg-amber-500/[0.15] text-[#9A5200] transition-[background-color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
                    >
                      Test Blur Gate
                    </button>
                  </div>

                  {/* BMI270 Pitch & BMM150 Compass Sliders */}
                  <div className="grid grid-cols-2 gap-4 pt-1">
                    <label className="flex flex-col gap-1.5 text-xs">
                      <span className="flex justify-between text-[#5C5953]">
                        <span>BMI270 Pitch</span>
                        <span className="font-mono font-medium text-[#141413] tabular-nums">
                          {pitchDeg}°
                        </span>
                      </span>
                      <input
                        type="range"
                        min={-60}
                        max={60}
                        value={pitchDeg}
                        onChange={(e) => setPitchDeg(Number(e.target.value))}
                        className="accent-[#FF4C01] cursor-pointer"
                      />
                    </label>
                    <label className="flex flex-col gap-1.5 text-xs">
                      <span className="flex justify-between text-[#5C5953]">
                        <span>BMM150 Compass</span>
                        <span className="font-mono font-medium text-[#141413] tabular-nums">
                          {compassDeg}°
                        </span>
                      </span>
                      <input
                        type="range"
                        min={0}
                        max={359}
                        value={compassDeg}
                        onChange={(e) => setCompassDeg(Number(e.target.value))}
                        className="accent-[#FF4C01] cursor-pointer"
                      />
                    </label>
                  </div>

                  {/* Additional Rehearsal Prompts */}
                  <div className="flex flex-wrap gap-1.5 pt-2 border-t border-[#141413]/[0.06]">
                    {EXTRA_REHEARSAL_PROMPTS.map((chip) => (
                      <button
                        key={chip}
                        type="button"
                        disabled={busy}
                        onClick={() => sendVoiceTurn(chip)}
                        className="h-7 px-2.5 rounded-lg bg-[#F6F4EE] hover:bg-[#141413]/[0.06] border border-[#141413]/[0.08] text-xs text-[#141413] transition-[background-color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
                      >
                        {chip}
                      </button>
                    ))}
                  </div>
                </div>
              </div>
            </details>
          </div>
        </section>

        {/* RIGHT COLUMN (7 cols): Unified Status Strip, 6-Row PBT Checklist, Chain of Custody, Event Log */}
        <section className="lg:col-span-7 flex flex-col gap-5">
          {/* 1. Unified Horizontal Status Strip (single frosted surface, 1px vertical hairlines) */}
          <div className="rounded-2xl bg-white/75 backdrop-blur-xl border border-[#141413]/[0.08] overflow-hidden">
            <div className="grid grid-cols-2 sm:grid-cols-4">
              <div className="px-5 py-4 border-r border-b sm:border-b-0 border-[#141413]/[0.08]">
                <div className="text-xs font-medium text-[#5C5953]">
                  Checklist
                </div>
                <div className="mt-1 text-xl font-semibold tracking-[-0.02em] text-[#141413] tabular-nums">
                  {stdInspectedCount}/{standardChecklist.length}
                </div>
                <div className="mt-0.5 text-xs text-[#5C5953] tabular-nums">
                  {stdPassCount} passed
                </div>
              </div>

              <div className="px-5 py-4 border-b sm:border-b-0 sm:border-r border-[#141413]/[0.08]">
                <div className="text-xs font-medium text-[#5C5953]">
                  Violations
                </div>
                <div
                  className={`mt-1 text-xl font-semibold tracking-[-0.02em] tabular-nums ${
                    stdViolationCount > 0 ? "text-[#BE123C]" : "text-[#141413]"
                  }`}
                >
                  {stdViolationCount}
                </div>
                <div className="mt-0.5 text-xs text-[#5C5953]">
                  {stdViolationCount === 0 ? "None logged" : "Notice required"}
                </div>
              </div>

              <div className="px-5 py-4 border-r border-[#141413]/[0.08]">
                <div className="text-xs font-medium text-[#5C5953]">
                  Photo-Locked
                </div>
                <div className="mt-1 text-xl font-semibold tracking-[-0.02em] text-[#141413] tabular-nums">
                  {lockedCount}
                </div>
                <div className="mt-0.5 text-xs text-[#5C5953] tabular-nums">
                  of {session.evidence.length} record
                  {session.evidence.length === 1 ? "" : "s"}
                </div>
              </div>

              <div
                className={`px-5 py-4 transition-colors duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] ${
                  unboundRecords.length > 0 ? "bg-amber-500/[0.1]" : ""
                }`}
              >
                <div className="flex items-center justify-between gap-2 text-xs font-medium text-[#5C5953]">
                  <span>Guardrail</span>
                  {unboundRecords.length > 0 ? (
                    <AlertTriangle className="w-3.5 h-3.5 text-[#9A5200]" />
                  ) : (
                    <ShieldCheck className="w-3.5 h-3.5 text-[#047857]" />
                  )}
                </div>
                <div
                  className={`mt-1 text-xl font-semibold tracking-[-0.02em] tabular-nums ${
                    unboundRecords.length > 0
                      ? "text-[#9A5200]"
                      : "text-[#047857]"
                  }`}
                >
                  {unboundRecords.length === 0
                    ? "Clear"
                    : `${unboundRecords.length} Unbound`}
                </div>
                <div
                  className={`mt-0.5 text-xs ${
                    unboundRecords.length > 0
                      ? "text-amber-950/80"
                      : "text-[#5C5953]"
                  }`}
                >
                  {unboundRecords.length === 0
                    ? "All notes photo-backed"
                    : "Photo proof needed"}
                </div>
              </div>
            </div>
          </div>

          {/* 2. Standard Malaysian PBT Premises Checklist (6 crisp hairline-divided rows) */}
          <div className="rounded-2xl bg-white/75 backdrop-blur-xl border border-[#141413]/[0.08] overflow-hidden">
            <div className="px-5 py-4 border-b border-[#141413]/[0.07] flex flex-wrap items-baseline justify-between gap-2">
              <h2 className="text-[15px] font-semibold tracking-[-0.015em] text-[#141413]">
                Malaysian PBT Premises Checklist
              </h2>
              <p className="text-xs text-[#5C5953]">
                Synced with Vision AI &amp; badge · Click status to cycle
              </p>
            </div>

            <div className="divide-y divide-[#141413]/[0.07]">
              {standardChecklist.map((item) => (
                <StandardChecklistRow
                  key={item.id}
                  item={item}
                  onCycle={() => handleToggleChecklistItem(item.id)}
                />
              ))}
            </div>
          </div>

          {/* 3. Photo ↔ Finding Chain of Custody */}
          <div className="rounded-2xl bg-white/75 backdrop-blur-xl border border-[#141413]/[0.08] overflow-hidden">
            <div className="px-5 py-4 border-b border-[#141413]/[0.07] flex flex-wrap items-baseline justify-between gap-2">
              <h2 className="text-[15px] font-semibold tracking-[-0.015em] text-[#141413]">
                Evidence Chain of Custody
              </h2>
              <p className="text-xs text-[#5C5953]">
                Photo, spatial orientation, and verbatim transcript bound per
                finding
              </p>
            </div>

            {session.evidence.length === 0 ? (
              <div className="px-6 py-12 flex flex-col items-center justify-center text-center gap-2">
                <div className="w-10 h-10 rounded-xl bg-[#F6F4EE] border border-[#141413]/[0.08] flex items-center justify-center mb-1">
                  <Link2
                    className="w-4 h-4 text-[#5C5953]"
                    strokeWidth={1.8}
                  />
                </div>
                <p className="text-sm font-medium text-[#141413]">
                  No bound evidence yet
                </p>
                <p className="text-xs text-[#5C5953] max-w-md leading-relaxed">
                  Capture a photo from ESP-Mosaico, upload an image, or log a
                  verbal hazard to activate the missing-photo guardrail.
                </p>
              </div>
            ) : (
              <div className="divide-y divide-[#141413]/[0.07]">
                {session.evidence.map((ev) => (
                  <EvidenceChainRow
                    key={ev.id}
                    ev={ev}
                    onSnapForPending={() => {
                      applyPresetTelemetry(ev.category);
                      handleSnapEvidence(0.12, ev.category);
                    }}
                    onQuickConfirm={() =>
                      sendVoiceTurn(
                        `Confirmed ${ev.category.toLowerCase()} violation on ${ev.id}`
                      )
                    }
                  />
                ))}
              </div>
            )}
          </div>

          {/* 4. Collapsible Edge & Agora Event Log */}
          <details className="group rounded-2xl bg-white/75 backdrop-blur-xl border border-[#141413]/[0.08] overflow-hidden">
            <summary className="px-5 py-3.5 flex items-center justify-between text-[13px] font-medium text-[#5C5953] hover:text-[#141413] transition-colors duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer select-none list-none [&::-webkit-details-marker]:hidden">
              <span>
                Edge &amp; Agora Event Log{" "}
                <span className="font-mono text-xs tabular-nums text-[#5C5953]">
                  ({session.activityLog.length})
                </span>
              </span>
              <ChevronDown className="w-4 h-4 transition-transform duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] group-open:rotate-180" />
            </summary>

            <div className="border-t border-[#141413]/[0.07] max-h-56 overflow-y-auto divide-y divide-[#141413]/[0.05]">
              {session.activityLog.map((log) => (
                <div
                  key={log.id}
                  className="px-5 py-2.5 flex items-baseline gap-3 text-xs"
                >
                  <span className="font-mono text-[11px] text-[#5C5953] tabular-nums shrink-0">
                    {log.timestamp}
                  </span>
                  <span
                    className={`text-[11px] font-semibold shrink-0 w-24 ${
                      log.actor === "AGORA_RTC" || log.actor === "SUPERVISOR"
                        ? "text-[#BE123C]"
                        : log.actor === "ESP_MOSAICO"
                        ? "text-[#C83800]"
                        : log.actor === "OFFICER"
                        ? "text-[#047857]"
                        : "text-[#141413]"
                    }`}
                  >
                    {log.actor.replace(/_/g, " ")}
                  </span>
                  <span className="text-[#141413]/90 leading-snug min-w-0">
                    {log.message}
                  </span>
                </div>
              ))}
            </div>
          </details>
        </section>
      </main>
    </div>
  );
}

function StandardChecklistRow({
  item,
  onCycle,
}: {
  item: StandardChecklistItem;
  onCycle: () => void;
}) {
  const isPass = item.status === "PASS";
  const isViolation = item.status === "VIOLATION";
  const displayCode = item.code.replace(/^PBT-/, "");

  return (
    <div className="px-5 py-3.5 flex items-start sm:items-center justify-between gap-4 hover:bg-[#141413]/[0.02] transition-colors duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)]">
      <div className="flex items-start gap-3.5 min-w-0 flex-1">
        <span className="font-mono text-xs font-semibold tabular-nums text-[#5C5953] pt-0.5 w-5 shrink-0">
          {displayCode}
        </span>

        <div className="min-w-0 flex-1">
          <div className="flex flex-wrap items-baseline gap-x-2 gap-y-0.5">
            <span className="text-[13.5px] font-semibold text-[#141413]">
              {item.title}
            </span>
            <span className="text-xs text-[#5C5953]">{item.malayTitle}</span>
          </div>

          <div className="mt-0.5 flex flex-wrap items-center gap-x-2.5 gap-y-1 text-xs text-[#5C5953]">
            <span className="truncate">§ {item.lawRef}</span>
            {item.linkedEvidenceId && (
              <span className="font-mono text-[11px] font-medium text-[#141413] bg-[#141413]/[0.06] px-1.5 py-0.5 rounded tabular-nums shrink-0">
                {item.linkedEvidenceId}
              </span>
            )}
          </div>

          {item.note && (
            <p className="mt-1 text-xs text-[#141413]/85 leading-snug">
              {item.note}
            </p>
          )}
        </div>
      </div>

      <button
        type="button"
        onClick={onCycle}
        title="Click to cycle status: Pending, Pass, or Violation"
        className={`h-8 min-w-[94px] px-3 rounded-lg text-xs font-medium flex items-center justify-center gap-1.5 border shrink-0 transition-[background-color,border-color,color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer ${
          isViolation
            ? "bg-rose-500/[0.1] border-rose-600/25 text-[#BE123C] hover:bg-rose-500/[0.16]"
            : isPass
            ? "bg-emerald-500/[0.1] border-emerald-600/25 text-[#047857] hover:bg-emerald-500/[0.16]"
            : "bg-white border-[#141413]/[0.12] text-[#5C5953] hover:border-[#141413]/25 hover:text-[#141413]"
        }`}
      >
        {isPass && <CheckCircle2 className="w-3.5 h-3.5" />}
        {isViolation && <AlertTriangle className="w-3.5 h-3.5" />}
        <span>
          {isPass ? "Pass" : isViolation ? "Violation" : "Pending"}
        </span>
      </button>
    </div>
  );
}

function EvidenceChainRow({
  ev,
  onSnapForPending,
  onQuickConfirm,
}: {
  ev: EvidenceRecord;
  onSnapForPending: () => void;
  onQuickConfirm: () => void;
}) {
  const isLocked = ev.status === "LOCKED";
  const isPendingPhoto = ev.status === "PENDING_PHOTO";
  const severity = SEVERITY_META[ev.severity];

  return (
    <div
      className={`p-5 grid grid-cols-1 md:grid-cols-12 gap-5 items-start ${
        isPendingPhoto ? "bg-amber-500/[0.04]" : ""
      }`}
    >
      {/* Left (5 cols): Photo Thumbnail OR Unmistakable Amber Guardrail */}
      <div className="md:col-span-5">
        {ev.photoDataUrl ? (
          <div>
            <div className="rounded-xl overflow-hidden border border-[#141413]/[0.08] bg-[#EFECE4]">
              {/* eslint-disable-next-line @next/next/no-img-element */}
              <img
                src={ev.photoDataUrl}
                alt={`Evidence ${ev.id}`}
                className="w-full aspect-[4/3] object-cover"
              />
            </div>
            {ev.spatialProof && (
              <div className="mt-2 flex items-center justify-between gap-2 font-mono text-[11px] text-[#5C5953] tabular-nums">
                <span className="truncate">
                  {ev.spatialProof.compassDeg}°{" "}
                  {ev.spatialProof.compassCardinal} ·{" "}
                  {ev.spatialProof.angleLabel}
                </span>
                <span
                  className={`shrink-0 font-medium ${
                    ev.spatialProof.blurCheck === "PASS"
                      ? "text-[#047857]"
                      : "text-[#9A5200]"
                  }`}
                >
                  IMU {ev.spatialProof.blurCheck === "PASS" ? "Pass" : "Shaky"}
                </span>
              </div>
            )}
          </div>
        ) : (
          <div className="rounded-xl border border-amber-600/35 bg-amber-500/[0.09] p-4 flex flex-col items-start justify-between gap-3">
            <div className="space-y-1.5">
              <div className="flex items-center gap-2 text-xs font-semibold text-amber-950">
                <AlertOctagon className="w-4 h-4 text-[#B45309] shrink-0" />
                <span>Missing Supporting Photo</span>
              </div>
              <p className="text-xs text-amber-950/85 leading-relaxed">
                Guardrail active for{" "}
                <span className="font-mono font-semibold">{ev.id}</span>. Verbal
                findings require photo proof before closing.
              </p>
            </div>
            <button
              type="button"
              onClick={onSnapForPending}
              className="h-9 px-3.5 rounded-lg bg-[#D97706] hover:bg-[#B45309] text-white font-semibold text-xs flex items-center gap-1.5 transition-[background-color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
            >
              <Camera className="w-3.5 h-3.5" />
              <span>Snap Supporting Photo</span>
            </button>
          </div>
        )}
      </div>

      {/* Right (7 cols): Verdict, Verbatim Transcript, Statutory Citation, Hash */}
      <div className="md:col-span-7 flex flex-col gap-3 min-w-0">
        <div className="flex flex-wrap items-center justify-between gap-2 text-xs">
          <div className="flex flex-wrap items-center gap-2">
            <span className="font-mono font-semibold text-[#141413] tabular-nums">
              {ev.id}
            </span>
            <span className="text-[#141413]/25">·</span>
            <span className="font-medium text-[#141413]">
              {CATEGORY_LABEL[ev.category]}
            </span>
            <span className="text-[#141413]/25">·</span>
            <span
              className={`inline-flex items-center gap-1 font-medium ${
                isLocked ? "text-[#047857]" : "text-[#9A5200]"
              }`}
            >
              {isLocked ? (
                <CheckCircle2 className="w-3.5 h-3.5" />
              ) : (
                <Link2 className="w-3.5 h-3.5" />
              )}
              <span>
                {isLocked
                  ? "Photo-Locked"
                  : isPendingPhoto
                  ? "Awaiting Photo"
                  : "Awaiting Confirmation"}
              </span>
            </span>
          </div>

          <span
            className={`inline-flex items-center gap-1.5 font-medium ${severity.textClass}`}
          >
            <span className={`w-1.5 h-1.5 rounded-full ${severity.dotClass}`} />
            <span>{severity.label}</span>
          </span>
        </div>

        {ev.vlmSummary && (
          <p className="text-[13px] text-[#141413] leading-relaxed">
            {ev.vlmSummary}
          </p>
        )}

        {ev.officerVoiceQuote ? (
          <div className="flex items-start gap-2 pt-2 border-t border-[#141413]/[0.06] text-[13px] text-[#141413]">
            <Mic className="w-3.5 h-3.5 text-[#047857] shrink-0 mt-1" />
            <p className="leading-relaxed">
              &ldquo;{ev.officerVoiceQuote}&rdquo;
            </p>
          </div>
        ) : (
          <div className="pt-2 border-t border-[#141413]/[0.06] flex flex-wrap items-center justify-between gap-2">
            <span className="text-xs text-[#5C5953]">
              Awaiting officer voice confirmation
            </span>
            <button
              type="button"
              onClick={onQuickConfirm}
              className="h-8 px-3 rounded-lg bg-[#FF4C01] hover:bg-[#E04300] text-white font-semibold text-xs shrink-0 transition-[background-color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
            >
              Confirm &amp; Lock
            </button>
          </div>
        )}

        <div className="pt-2.5 border-t border-[#141413]/[0.06] flex items-center justify-between gap-3 text-[11px] text-[#5C5953]">
          <span className="truncate" title={ev.bylawReference}>
            § {ev.bylawReference}
          </span>
          <span className="font-mono font-medium text-[#047857] tabular-nums shrink-0">
            #{ev.hashSignature}
          </span>
        </div>
      </div>
    </div>
  );
}
