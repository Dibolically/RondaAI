"use client";

import React, { useCallback, useEffect, useRef, useState } from "react";
import Link from "next/link";
import {
  AlertOctagon,
  AlertTriangle,
  Camera,
  CheckCircle2,
  ClipboardCheck,
  Compass,
  Cpu,
  ExternalLink,
  FileCheck2,
  Languages,
  Link2,
  Mic,
  Printer,
  Radio,
  RefreshCw,
  ScanEye,
  Send,
  ShieldCheck,
  Smartphone,
  Sparkles,
  Video,
  VideoOff,
  Volume2,
  Wifi,
  WifiOff,
} from "lucide-react";
import { MosaicoBadgeBezel } from "@/components/MosaicoBadgeBezel";
import { AgoraRtcBar } from "@/components/AgoraRtcBar";
import type {
  EvidenceRecord,
  InspectionCategory,
  InspectionSession,
  OwnerLanguage,
  StandardChecklistItem,
} from "@/lib/types";

const OWNER_LANGUAGES: {
  code: OwnerLanguage;
  label: string;
  native: string;
  bcp47: string;
}[] = [
  { code: "BM", label: "Bahasa Melayu", native: "BM", bcp47: "ms-MY" },
  { code: "EN", label: "English", native: "EN", bcp47: "en-US" },
  { code: "ZH", label: "中文 Mandarin", native: "中文", bcp47: "zh-CN" },
  { code: "TA", label: "தமிழ் Tamil", native: "தமிழ்", bcp47: "ta-IN" },
];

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
    "RondaAI badge online. Ready for live ESP-Mosaico Wi-Fi camera & 6-point Malaysian PBT inspection."
  );
  const [ttsEnabled, setTtsEnabled] = useState(true);

  // Sensor & camera simulator controls (synced with real ESP-Mosaico / webcam)
  const [selectedPreset, setSelectedPreset] =
    useState<InspectionCategory>("LICENCE");
  const [pitchDeg, setPitchDeg] = useState<number>(4);
  const [compassDeg, setCompassDeg] = useState<number>(48);
  const [gyroRms, setGyroRms] = useState<number>(0.12);
  const [webcamActive, setWebcamActive] = useState(false);

  const videoRef = useRef<HTMLVideoElement | null>(null);
  const streamRef = useRef<MediaStream | null>(null);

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

  // Auto-speak multilingual shop-owner readout whenever timestamp increments (web OR physical ESP-Mosaico!)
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

  const toggleWebcam = async () => {
    if (webcamActive) {
      streamRef.current?.getTracks().forEach((t) => t.stop());
      streamRef.current = null;
      setWebcamActive(false);
      return;
    }
    try {
      const stream = await navigator.mediaDevices.getUserMedia({
        video: { width: 720, height: 520, facingMode: "environment" },
      });
      streamRef.current = stream;
      setWebcamActive(true);
      setTimeout(() => {
        if (videoRef.current) {
          videoRef.current.srcObject = stream;
        }
      }, 60);
    } catch {
      alert(
        "Could not access laptop webcam. Using ESP-Mosaico Wi-Fi stream or built-in PBT prop scenes."
      );
    }
  };

  const grabWebcamDataUrl = (): string | undefined => {
    if (!webcamActive || !videoRef.current) return undefined;
    const v = videoRef.current;
    if (!v.videoWidth) return undefined;
    const canvas = document.createElement("canvas");
    canvas.width = v.videoWidth;
    canvas.height = v.videoHeight;
    const ctx = canvas.getContext("2d");
    if (!ctx) return undefined;
    ctx.drawImage(v, 0, 0);
    return canvas.toDataURL("image/jpeg", 0.84);
  };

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
        const livePhoto = explicitPhotoDataUrl || grabWebcamDataUrl();
        const cat = overrideCat || selectedPreset;
        const res = await fetch("/api/state", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({
            action: "capture",
            photoDataUrl: livePhoto,
            expectedCategory: livePhoto ? undefined : cat,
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
    // eslint-disable-next-line react-hooks/exhaustive-deps
    [selectedPreset, compassDeg, pitchDeg, gyroRms, ttsEnabled, webcamActive]
  );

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
        "Browser SpeechRecognition requires Chrome or Edge. You can also type or click any Quick Voice Command chip!"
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
      "Inspection reset. Ready to check all 6 statutory Malaysian PBT items."
    );
  };

  if (!session) {
    return (
      <div className="min-h-screen flex items-center justify-center text-[#6B6862] font-mono text-sm gap-2.5">
        <span className="w-2.5 h-2.5 rounded-full bg-[#FF4C01] animate-pulse" />
        <span>Initializing RondaAI PBT Command Portal...</span>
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
  const hasEspPreview = Boolean(session.latestLivePreviewUrl);

  return (
    <div className="min-h-screen text-[#141413] flex flex-col">
      {/* Top Municipal Command Bar */}
      <header className="border-b border-black/[0.06] bg-white/75 backdrop-blur-xl sticky top-0 z-30 px-4 lg:px-6 py-3 shadow-[0_1px_20px_rgba(20,20,19,0.03)]">
        <div className="max-w-[1600px] mx-auto flex flex-wrap items-center justify-between gap-3">
          <div className="flex items-center gap-3">
            <div className="w-10 h-10 rounded-xl bg-[#FF4C01] flex items-center justify-center shadow-[0_6px_18px_rgba(255,76,1,0.25)]">
              <ShieldCheck className="w-5 h-5 text-white" />
            </div>
            <div>
              <div className="flex items-center gap-2 flex-wrap">
                <h1 className="text-lg font-black tracking-tight text-[#141413]">
                  Ronda<span className="text-[#FF4C01]">AI</span>
                </h1>
                <span className="text-[11px] font-mono uppercase tracking-wide px-2.5 py-0.5 rounded-full bg-[#FF4C01]/10 border border-[#FF4C01]/20 text-[#FF4C01] font-semibold">
                  PBT Spatial Evidence System
                </span>
                <span
                  className={`text-[10px] font-mono uppercase tracking-wide px-2 py-0.5 rounded-full border font-semibold flex items-center gap-1 ${
                    session.deviceOnline
                      ? "bg-emerald-50 border-emerald-200 text-[#059669]"
                      : "bg-[#FAF9F6] border-black/10 text-[#6B6862]"
                  }`}
                >
                  <span
                    className={`w-1.5 h-1.5 rounded-full ${
                      session.deviceOnline
                        ? "bg-[#059669] animate-pulse"
                        : "bg-[#6B6862]/50"
                    }`}
                  />
                  {session.deviceOnline
                    ? `ESP-Mosaico ${deviceInfo?.ip || "Wi-Fi Live"}`
                    : "ESP-Mosaico Standby"}
                </span>
              </div>
              <p className="text-xs text-[#6B6862]">
                {session.councilName} · Premises:{" "}
                <strong className="text-[#141413] font-semibold">
                  {session.premisesName}
                </strong>{" "}
                <span className="font-mono text-[11px] tabular-nums">
                  ({session.sessionId})
                </span>
              </p>
            </div>
          </div>

          {/* Live Agora Controls + Printable Views */}
          <div className="flex flex-wrap items-center gap-2">
            <AgoraRtcBar
              session={session}
              roleLabel="SUPERVISOR"
              onStatusMessage={(msg) => setLastAgentSpeech(msg)}
            />

            <div className="h-6 w-px bg-black/10 hidden xl:block mx-0.5" />

            <Link
              href="/badge"
              target="_blank"
              className="px-3 py-1.5 rounded-full bg-white/80 hover:bg-white border border-black/10 text-xs font-semibold text-[#141413] flex items-center gap-1.5 transition shadow-2xs"
            >
              <Smartphone className="w-3.5 h-3.5 text-[#FF4C01]" />
              <span>Badge View</span>
              <ExternalLink className="w-3 h-3 text-[#6B6862]" />
            </Link>

            <Link
              href="/props"
              target="_blank"
              className="px-3 py-1.5 rounded-full bg-white/80 hover:bg-white border border-black/10 text-xs font-semibold text-[#141413] flex items-center gap-1.5 transition shadow-2xs"
            >
              <Printer className="w-3.5 h-3.5 text-[#D97706]" />
              <span>Print 3 Demo Props</span>
            </Link>

            <Link
              href="/report"
              target="_blank"
              className="px-3.5 py-1.5 rounded-full bg-[#059669] hover:bg-emerald-700 text-white text-xs font-semibold flex items-center gap-1.5 transition shadow-sm"
            >
              <FileCheck2 className="w-3.5 h-3.5" />
              <span>Export PBT Dossier (PDF)</span>
            </Link>

            <button
              type="button"
              onClick={handleReset}
              title="Reset Inspection Session"
              className="p-2 rounded-full bg-white/80 hover:bg-white border border-black/10 text-[#6B6862] hover:text-[#141413] transition cursor-pointer"
            >
              <RefreshCw className="w-3.5 h-3.5" />
            </button>
          </div>
        </div>
      </header>

      {/* Urgent Supervisor Escalation Alert Banner */}
      {session.supervisorRequested && !session.supervisorConnected && (
        <div className="bg-rose-50/95 backdrop-blur-md border-b border-rose-200 px-6 py-2.5">
          <div className="max-w-[1600px] mx-auto flex items-center justify-between gap-4">
            <div className="flex items-center gap-2.5 text-sm font-semibold text-rose-900">
              <Radio className="w-4 h-4 text-[#E11D48] animate-ping shrink-0" />
              <span>
                URGENT ESCALATION FROM {session.officerName} (
                {session.officerBadgeId}): &ldquo;{session.supervisorReason}
                &rdquo; — Click{" "}
                <span className="underline decoration-[#E11D48]">
                  Join Live Officer Channel (HQ RTC)
                </span>{" "}
                above to enter multi-party Agora call.
              </span>
            </div>
          </div>
        </div>
      )}

      {/* Main Split-Screen Command Grid */}
      <main className="max-w-[1600px] w-full mx-auto flex-1 grid grid-cols-1 lg:grid-cols-12 gap-6 p-4 lg:p-6">
        {/* LEFT COLUMN (5 cols): Live ESP-Mosaico Wi-Fi Camera Feed + Digital Twin + Multilingual Owner Readout + Voice Rig */}
        <section className="lg:col-span-5 flex flex-col gap-5">
          {/* Live ESP-Mosaico Wi-Fi Camera Feed Card */}
          <div className="rounded-3xl bg-white/75 backdrop-blur-xl border border-white/85 shadow-[0_8px_30px_rgba(20,20,19,0.06)] p-5 flex flex-col gap-3.5">
            <div className="flex flex-wrap items-center justify-between gap-2">
              <div className="flex items-center gap-2">
                <span className="w-8 h-8 rounded-xl bg-[#FF4C01]/10 border border-[#FF4C01]/20 flex items-center justify-center">
                  <ScanEye className="w-4 h-4 text-[#FF4C01]" />
                </span>
                <div>
                  <h2 className="text-xs font-black uppercase tracking-wider text-[#141413]">
                    Live ESP-Mosaico Wi-Fi Camera Feed
                  </h2>
                  <p className="text-[11px] text-[#6B6862]">
                    OV3640 real-time preview · Malaysian PBT Vision AI
                  </p>
                </div>
              </div>

              <button
                type="button"
                onClick={toggleWebcam}
                className={`px-3 py-1 rounded-full text-[11px] font-semibold flex items-center gap-1.5 border transition cursor-pointer ${
                  webcamActive
                    ? "bg-emerald-50 border-emerald-300 text-[#059669]"
                    : "bg-white/90 border-black/10 text-[#6B6862] hover:text-[#141413] hover:bg-white"
                }`}
              >
                {webcamActive ? (
                  <>
                    <Video className="w-3.5 h-3.5" /> Webcam Fallback ON
                  </>
                ) : (
                  <>
                    <VideoOff className="w-3.5 h-3.5" /> Laptop Webcam Fallback
                  </>
                )}
              </button>
            </div>

            {/* Device Telemetry Pill Strip (SSID / IP / Volume / Language / Firmware) */}
            <div className="flex flex-wrap items-center gap-1.5 text-[10px] font-mono tabular-nums">
              <span
                className={`px-2.5 py-1 rounded-full border font-semibold flex items-center gap-1 ${
                  session.deviceOnline
                    ? "bg-emerald-50/90 border-emerald-200 text-[#059669]"
                    : "bg-[#FAF9F6] border-black/[0.08] text-[#6B6862]"
                }`}
              >
                {session.deviceOnline ? (
                  <Wifi className="w-3 h-3" />
                ) : (
                  <WifiOff className="w-3 h-3" />
                )}
                {deviceInfo?.ssid || "No Wi-Fi SSID"}
              </span>
              <span className="px-2.5 py-1 rounded-full bg-[#FAF9F6] border border-black/[0.08] text-[#141413]">
                IP {deviceInfo?.ip || "—"}
              </span>
              <span className="px-2.5 py-1 rounded-full bg-[#FAF9F6] border border-black/[0.08] text-[#141413]">
                VOL {deviceInfo?.volume ?? 80}%
              </span>
              <span className="px-2.5 py-1 rounded-full bg-[#FF4C01]/10 border border-[#FF4C01]/20 text-[#FF4C01] font-semibold">
                LANG {deviceInfo?.language || "EN"}
              </span>
              <span className="px-2.5 py-1 rounded-full bg-[#FAF9F6] border border-black/[0.08] text-[#6B6862] flex items-center gap-1">
                <Cpu className="w-3 h-3" />
                {deviceInfo?.firmware || "ESP-Mosaico"}
              </span>
            </div>

            {/* Live Camera Viewport */}
            <div className="relative rounded-2xl overflow-hidden border border-black/10 bg-[#141413] aspect-[16/10] flex items-center justify-center">
              {webcamActive ? (
                <>
                  <video
                    ref={videoRef}
                    autoPlay
                    playsInline
                    muted
                    className="w-full h-full object-cover"
                  />
                  <div className="absolute top-2.5 left-2.5 bg-white/90 backdrop-blur-md px-2.5 py-1 rounded-full text-[10px] font-mono font-semibold text-[#059669] border border-emerald-200 flex items-center gap-1.5">
                    <span className="w-1.5 h-1.5 rounded-full bg-[#059669] animate-pulse" />
                    LAPTOP WEBCAM FALLBACK → VLM
                  </div>
                </>
              ) : hasEspPreview ? (
                <>
                  {/* eslint-disable-next-line @next/next/no-img-element */}
                  <img
                    src={session.latestLivePreviewUrl!}
                    alt="Live ESP-Mosaico Wi-Fi Camera Feed"
                    className="w-full h-full object-cover"
                  />
                  <div className="absolute top-2.5 left-2.5 bg-white/90 backdrop-blur-md px-2.5 py-1 rounded-full text-[10px] font-mono font-semibold text-[#FF4C01] border border-[#FF4C01]/25 flex items-center gap-1.5 shadow-xs">
                    <span className="w-1.5 h-1.5 rounded-full bg-[#FF4C01] animate-pulse" />
                    LIVE ESP-MOSAICO WI-FI STREAM
                  </div>
                  <div className="absolute bottom-2.5 right-2.5 flex items-center gap-1.5">
                    <span className="bg-[#141413]/80 backdrop-blur-md text-white px-2.5 py-1 rounded-full text-[10px] font-mono tabular-nums">
                      {new Date(session.latestLivePreviewAt).toLocaleTimeString(
                        "en-MY",
                        { hour12: false }
                      )}
                    </span>
                    <button
                      type="button"
                      disabled={busy}
                      onClick={() =>
                        handleSnapEvidence(
                          undefined,
                          undefined,
                          session.latestLivePreviewUrl || undefined
                        )
                      }
                      className="px-3 py-1 rounded-full bg-[#FF4C01] hover:bg-[#E54200] disabled:opacity-50 text-white text-[11px] font-semibold flex items-center gap-1 shadow-sm transition cursor-pointer"
                    >
                      <Camera className="w-3 h-3" />
                      {busy ? "Scanning..." : "Inspect Live Frame"}
                    </button>
                  </div>
                </>
              ) : (
                <div className="w-full h-full bg-gradient-to-br from-[#FAF9F6] to-[#F1EDE4] flex flex-col items-center justify-center text-center p-6 gap-2.5">
                  <div className="w-11 h-11 rounded-2xl bg-[#FF4C01]/10 border border-[#FF4C01]/20 flex items-center justify-center">
                    <Camera className="w-5 h-5 text-[#FF4C01]" />
                  </div>
                  <div className="text-xs font-bold text-[#141413]">
                    Awaiting ESP-Mosaico Wi-Fi Camera Stream
                  </div>
                  <p className="text-[11px] text-[#6B6862] max-w-xs leading-relaxed">
                    Frames pushed from ESP-Mosaico (<code className="font-mono text-[#141413]">POST /api/device?preview=1</code>) render live here automatically. You can also toggle Laptop Webcam Fallback above.
                  </p>
                </div>
              )}
            </div>
          </div>

          {/* Wearable ESP-Mosaico Digital Twin */}
          <div className="rounded-3xl bg-white/70 backdrop-blur-xl border border-white/80 shadow-[0_8px_30px_rgba(20,20,19,0.06)] p-5 flex flex-col items-center gap-5">
            <div className="w-full flex items-center justify-between">
              <span className="text-[11px] font-mono uppercase tracking-wider text-[#6B6862] font-semibold">
                Wearable Edge · ESP-Mosaico Live Twin
              </span>
              <button
                type="button"
                onClick={() => setTtsEnabled(!ttsEnabled)}
                className={`px-2.5 py-1 rounded-full text-[11px] font-mono flex items-center gap-1.5 border transition cursor-pointer ${
                  ttsEnabled
                    ? "bg-[#FF4C01]/10 border-[#FF4C01]/25 text-[#FF4C01] font-semibold"
                    : "bg-white/80 border-black/10 text-[#6B6862]"
                }`}
              >
                <Volume2 className="w-3 h-3" />
                Auto-TTS {ttsEnabled ? "ON" : "MUTED"}
              </button>
            </div>

            <MosaicoBadgeBezel
              session={session}
              onSnap={() => handleSnapEvidence()}
              onExplainOwner={handleExplainOwner}
              onEscalate={handleEscalateSupervisor}
              busy={busy}
            />

            {/* Live AI Spoken Response Caption Strip */}
            <div className="w-full rounded-2xl bg-[#FAF9F6]/90 border border-black/[0.06] px-4 py-3">
              <div className="flex items-center gap-1.5 text-[10px] font-mono uppercase tracking-wider text-[#FF4C01] font-semibold mb-1">
                <Sparkles className="w-3 h-3" />
                <span>RondaAI Voice Output (Agora Conversational AI)</span>
              </div>
              <p className="text-xs text-[#141413] font-medium leading-relaxed">
                &ldquo;{lastAgentSpeech}&rdquo;
              </p>
            </div>
          </div>

          {/* Multilingual Shop-Owner AI Readout Panel (BM / EN / ZH / TA) */}
          <div className="rounded-3xl bg-white/75 backdrop-blur-xl border border-white/85 shadow-[0_8px_30px_rgba(20,20,19,0.06)] p-5 flex flex-col gap-3.5">
            <div className="flex items-center justify-between gap-2">
              <div className="flex items-center gap-2">
                <span className="w-8 h-8 rounded-xl bg-[#FF4C01]/10 border border-[#FF4C01]/20 flex items-center justify-center">
                  <Languages className="w-4 h-4 text-[#FF4C01]" />
                </span>
                <div>
                  <h2 className="text-xs font-black uppercase tracking-wider text-[#141413]">
                    Shop-Owner Multilingual AI Readout
                  </h2>
                  <p className="text-[11px] text-[#6B6862]">
                    Plain-language findings &amp; 14-day rectification notice · Auto-speaks on ESP-Mosaico trigger
                  </p>
                </div>
              </div>

              <button
                type="button"
                disabled={!activeReadoutText}
                onClick={() =>
                  activeReadoutText &&
                  speakAloud(activeReadoutText, activeReadoutLang)
                }
                className="px-3 py-1.5 rounded-full bg-[#141413] hover:bg-[#2B2B28] disabled:opacity-35 text-white text-[11px] font-semibold flex items-center gap-1.5 shrink-0 transition cursor-pointer"
              >
                <Volume2 className="w-3.5 h-3.5 text-[#FF4C01]" />
                <span>Read Aloud</span>
              </button>
            </div>

            {/* 4 Language Pills: Bahasa Melayu, English, Mandarin, Tamil */}
            <div className="grid grid-cols-2 sm:grid-cols-4 gap-2">
              {OWNER_LANGUAGES.map((l) => {
                const isActive = activeReadoutLang === l.code && Boolean(activeReadoutText);
                const isLoading = readoutBusyLang === l.code;
                return (
                  <button
                    key={l.code}
                    type="button"
                    disabled={readoutBusyLang !== null}
                    onClick={() => handleExplainOwner(l.code)}
                    className={`px-2.5 py-2 rounded-xl text-[11px] font-semibold border transition cursor-pointer flex flex-col items-center justify-center gap-0.5 ${
                      isActive
                        ? "bg-[#FF4C01] border-[#FF4C01] text-white shadow-[0_4px_12px_rgba(255,76,1,0.22)]"
                        : "bg-white/90 border-black/10 text-[#141413] hover:border-[#FF4C01]/40 hover:bg-[#FF4C01]/[0.05]"
                    }`}
                  >
                    <span>{isLoading ? "Generating..." : l.label}</span>
                    <span
                      className={`text-[9px] font-mono ${
                        isActive ? "text-white/85" : "text-[#6B6862]"
                      }`}
                    >
                      {l.bcp47}
                    </span>
                  </button>
                );
              })}
            </div>

            {/* Generated Owner Readout Box */}
            <div className="rounded-2xl bg-[#FAF9F6] border border-black/[0.06] p-3.5">
              {activeReadoutText ? (
                <div className="space-y-1.5">
                  <div className="flex items-center justify-between text-[10px] font-mono uppercase tracking-wider">
                    <span className="text-[#FF4C01] font-semibold">
                      ACTIVE BRIEFING · {activeReadoutLang}
                    </span>
                    {activeReadout?.timestamp ? (
                      <span className="text-[#6B6862] tabular-nums">
                        {new Date(activeReadout.timestamp).toLocaleTimeString(
                          "en-MY",
                          { hour12: false }
                        )}{" "}
                        MYT
                      </span>
                    ) : null}
                  </div>
                  <p className="text-xs text-[#141413] leading-relaxed font-medium">
                    {activeReadoutText}
                  </p>
                </div>
              ) : (
                <p className="text-xs text-[#6B6862] leading-relaxed">
                  Select a language above (or trigger{" "}
                  <strong className="text-[#141413]">Explain to Owner</strong> on
                  ESP-Mosaico) to generate &amp; speak an accurate 14-day
                  rectification explanation for non-Malay-speaking shop owners.
                </p>
              )}
            </div>
          </div>

          {/* Voice Push-to-Talk + Quick Stage Demo Controls */}
          <div className="rounded-3xl bg-white/70 backdrop-blur-xl border border-white/80 shadow-[0_8px_30px_rgba(20,20,19,0.06)] p-5 flex flex-col gap-3.5">
            <div className="flex items-center justify-between">
              <span className="text-xs font-bold uppercase tracking-wider text-[#141413]">
                Hands-Free Officer Voice &amp; Sensor Controls
              </span>
              <span className="text-[10px] font-mono text-[#6B6862]">
                Prop Scenes + IMU Simulator
              </span>
            </div>

            {/* 1-Click Scene / Sensor Selector for Rehearsal & Live Demo */}
            <div className="grid grid-cols-2 sm:grid-cols-4 gap-2">
              {(
                [
                  {
                    cat: "LICENCE" as const,
                    label: "1. Licence (+4°)",
                  },
                  {
                    cat: "SIGNBOARD" as const,
                    label: "2. Signboard (+36°)",
                  },
                  {
                    cat: "HYGIENE" as const,
                    label: "3. Hygiene (-38°)",
                  },
                ] as const
              ).map((p) => (
                <button
                  key={p.cat}
                  type="button"
                  onClick={() => applyPresetTelemetry(p.cat)}
                  className={`px-2.5 py-2 rounded-xl text-[11px] font-semibold border transition cursor-pointer ${
                    selectedPreset === p.cat
                      ? "bg-[#FF4C01] border-[#FF4C01] text-white shadow-[0_4px_12px_rgba(255,76,1,0.2)]"
                      : "bg-white/85 border-black/10 text-[#6B6862] hover:text-[#141413] hover:bg-white"
                  }`}
                >
                  {p.label}
                </button>
              ))}
              <button
                type="button"
                onClick={() => handleSnapEvidence(1.24)}
                className="px-2.5 py-2 rounded-xl text-[11px] font-semibold border border-amber-300 bg-amber-50/90 hover:bg-amber-100/90 text-[#D97706] transition cursor-pointer"
              >
                Test Blur Gate
              </button>
            </div>

            {/* Sliders for BMI270 Pitch & BMM150 Compass */}
            <div className="grid grid-cols-2 gap-3.5 bg-[#FAF9F6]/90 rounded-2xl p-3 border border-black/[0.06] text-[11px] font-mono tabular-nums">
              <label className="flex flex-col gap-1.5">
                <span className="text-[#6B6862] flex justify-between">
                  <span>BMI270 Pitch</span>
                  <span className="text-[#141413] font-semibold">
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
              <label className="flex flex-col gap-1.5">
                <span className="text-[#6B6862] flex justify-between">
                  <span>BMM150 Compass</span>
                  <span className="text-[#141413] font-semibold">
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

            {/* Officer Voice Command Input + Push-to-Talk */}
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
                className={`px-3.5 py-2 rounded-xl font-semibold text-xs flex items-center gap-1.5 shrink-0 cursor-pointer transition ${
                  listening
                    ? "bg-[#E11D48] text-white animate-pulse"
                    : "bg-[#FF4C01] hover:bg-[#E54200] text-white shadow-[0_4px_12px_rgba(255,76,1,0.2)]"
                }`}
              >
                <Mic className="w-3.5 h-3.5" />
                <span>{listening ? "Listening..." : "Speak"}</span>
              </button>
              <input
                type="text"
                value={voiceInput}
                onChange={(e) => setVoiceInput(e.target.value)}
                placeholder='Speak or type officer voice note (e.g. "Uncovered raw chicken by sink")'
                className="flex-1 rounded-xl bg-white/90 border border-black/10 px-3 py-2 text-xs text-[#141413] placeholder:text-[#6B6862]/70 focus:outline-none focus:border-[#FF4C01]"
              />
              <button
                type="submit"
                disabled={busy || !voiceInput.trim()}
                className="p-2 rounded-xl bg-[#141413] hover:bg-[#2B2B28] disabled:opacity-35 text-white transition cursor-pointer"
              >
                <Send className="w-4 h-4" />
              </button>
            </form>

            {/* 1-Click Scripted Voice Utterance Chips for Smooth Demo Rehearsal */}
            <div className="flex flex-wrap gap-1.5 pt-0.5">
              {[
                "Snap licence",
                "Yes, confirm Class B licence mismatch",
                "Snap signboard",
                "Log missing DBKL permit & BM size on signboard",
                "Uncovered raw chicken beside clogged back sink",
                "Did I miss anything?",
                "Patch in Senior Officer",
              ].map((chip) => (
                <button
                  key={chip}
                  type="button"
                  disabled={busy}
                  onClick={() => sendVoiceTurn(chip)}
                  className="text-[11px] px-2.5 py-1 rounded-full bg-white/80 hover:bg-[#FF4C01]/10 border border-black/10 hover:border-[#FF4C01]/35 text-[#141413] transition cursor-pointer"
                >
                  &ldquo;{chip}&rdquo;
                </button>
              ))}
            </div>
          </div>
        </section>

        {/* RIGHT COLUMN (7 cols): Standard 6-Point Malaysian PBT Checklist + Photo ↔ Finding Evidence Graph + Event Stream */}
        <section className="lg:col-span-7 flex flex-col gap-5">
          {/* 4-Metric Compliance & Chain-of-Custody Strip */}
          <div className="grid grid-cols-2 sm:grid-cols-4 gap-3.5">
            {(["LICENCE", "SIGNBOARD", "HYGIENE"] as const).map((cat) => {
              const item = session.checklist[cat];
              return (
                <div
                  key={cat}
                  className={`rounded-2xl p-4 backdrop-blur-xl border shadow-[0_8px_30px_rgba(20,20,19,0.05)] transition-all ${
                    item.checked
                      ? "bg-emerald-50/75 border-emerald-200/90"
                      : "bg-white/70 border-white/80"
                  }`}
                >
                  <div className="flex items-center justify-between text-xs font-semibold text-[#6B6862]">
                    <span>{item.label}</span>
                    {item.checked ? (
                      <CheckCircle2 className="w-4 h-4 text-[#059669]" />
                    ) : (
                      <span className="text-[10px] font-mono px-2 py-0.5 rounded-full bg-black/[0.05] text-[#6B6862]">
                        PENDING
                      </span>
                    )}
                  </div>
                  <div className="text-sm font-black text-[#141413] mt-1.5">
                    {item.malayLabel}
                  </div>
                  <div className="text-[11px] font-mono text-[#6B6862] mt-0.5 tabular-nums">
                    {item.checked
                      ? `${item.evidenceIds.join(", ")} Photo-Locked`
                      : "Awaiting inspection"}
                  </div>
                </div>
              );
            })}

            <div
              className={`rounded-2xl p-4 backdrop-blur-xl border shadow-[0_8px_30px_rgba(20,20,19,0.05)] transition-all ${
                unboundRecords.length > 0
                  ? "bg-amber-50/85 border-amber-300 animate-pulse"
                  : "bg-white/70 border-white/80"
              }`}
            >
              <div className="flex items-center justify-between text-xs font-semibold text-[#6B6862]">
                <span>Guardrail</span>
                {unboundRecords.length > 0 ? (
                  <AlertTriangle className="w-4 h-4 text-[#D97706]" />
                ) : (
                  <ShieldCheck className="w-4 h-4 text-[#FF4C01]" />
                )}
              </div>
              <div className="text-sm font-black text-[#141413] mt-1.5">
                {unboundRecords.length === 0
                  ? "0 Unbound Notes"
                  : `${unboundRecords.length} Awaiting Proof`}
              </div>
              <div className="text-[11px] font-mono text-[#6B6862] mt-0.5 tabular-nums">
                {lockedCount} Locked Dossier Pair{lockedCount === 1 ? "" : "s"}
              </div>
            </div>
          </div>

          {/* Standard Malaysian PBT Premises Inspection Checklist Card (6 Interactive Statutory Items) */}
          <div className="rounded-3xl bg-white/75 backdrop-blur-xl border border-white/85 shadow-[0_8px_30px_rgba(20,20,19,0.06)] p-5 flex flex-col gap-3.5">
            <div className="flex flex-wrap items-center justify-between gap-2">
              <div>
                <h2 className="text-sm font-black uppercase tracking-wider text-[#141413] flex items-center gap-2">
                  <ClipboardCheck className="w-4 h-4 text-[#FF4C01]" />
                  <span>
                    Standard Malaysian PBT Premises Inspection Checklist
                  </span>
                </h2>
                <p className="text-xs text-[#6B6862] mt-0.5">
                  Auto-updated by Vision AI &amp; voice logs · Click any item to
                  cycle PASS / VIOLATION / PENDING (Wi-Fi synced with
                  ESP-Mosaico).
                </p>
              </div>
              <div className="flex items-center gap-1.5 text-[11px] font-mono tabular-nums">
                <span className="px-2.5 py-1 rounded-full bg-[#FAF9F6] border border-black/10 text-[#141413] font-semibold">
                  {stdInspectedCount}/{standardChecklist.length} Checked
                </span>
                <span className="px-2.5 py-1 rounded-full bg-emerald-50 border border-emerald-200 text-[#059669] font-semibold">
                  {stdPassCount} Pass
                </span>
                <span className="px-2.5 py-1 rounded-full bg-rose-50 border border-rose-200 text-[#E11D48] font-semibold">
                  {stdViolationCount} Violation{stdViolationCount === 1 ? "" : "s"}
                </span>
              </div>
            </div>

            <div className="grid grid-cols-1 md:grid-cols-2 gap-3">
              {standardChecklist.map((item) => (
                <StandardChecklistCard
                  key={item.id}
                  item={item}
                  onCycle={() => handleToggleChecklistItem(item.id)}
                />
              ))}
            </div>
          </div>

          {/* Evidence-Linked Cards List */}
          <div className="rounded-3xl bg-white/70 backdrop-blur-xl border border-white/80 shadow-[0_8px_30px_rgba(20,20,19,0.06)] p-5 flex-1 flex flex-col gap-4">
            <div className="flex items-center justify-between">
              <div>
                <h2 className="text-sm font-black uppercase tracking-wider text-[#141413] flex items-center gap-2">
                  <Link2 className="w-4 h-4 text-[#FF4C01]" />
                  <span>
                    Real-Time Photo ↔ Finding Chain of Custody (Agora RTM Sync)
                  </span>
                </h2>
                <p className="text-xs text-[#6B6862] mt-0.5">
                  Every finding is cryptographically &amp; spatially bound to
                  its supporting photo before the officer leaves the shop.
                </p>
              </div>
            </div>

            {session.evidence.length === 0 ? (
              <div className="flex-1 min-h-[240px] rounded-2xl border-2 border-dashed border-black/10 bg-[#FAF9F6]/60 flex flex-col items-center justify-center text-center p-8 gap-3">
                <div className="w-12 h-12 rounded-2xl bg-[#FF4C01]/10 flex items-center justify-center">
                  <Camera className="w-6 h-6 text-[#FF4C01]" />
                </div>
                <div className="text-sm font-bold text-[#141413]">
                  No Evidence Captured Yet
                </div>
                <p className="text-xs text-[#6B6862] max-w-md leading-relaxed">
                  Snap from your physical{" "}
                  <strong className="text-[#141413]">ESP-Mosaico</strong> over
                  Wi-Fi, tap <strong className="text-[#141413]">SNAP</strong> on
                  the badge twin, or speak a hazard first to trigger the{" "}
                  <strong className="text-[#D97706]">
                    Amber Missing-Photo Guardrail
                  </strong>
                  .
                </p>
              </div>
            ) : (
              <div className="flex flex-col gap-4">
                {session.evidence.map((ev) => (
                  <EvidenceLinkCard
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

          {/* Real-Time System & Agora Event Stream */}
          <div className="rounded-3xl bg-white/70 backdrop-blur-xl border border-white/80 shadow-[0_8px_30px_rgba(20,20,19,0.06)] p-4">
            <div className="text-[11px] font-mono uppercase tracking-wider text-[#6B6862] font-semibold mb-2.5">
              Live Edge ↔ Agora SDRTN Telemetry Log
            </div>
            <div className="max-h-36 overflow-y-auto space-y-1.5 font-mono text-[11px] tabular-nums">
              {session.activityLog.map((log) => (
                <div
                  key={log.id}
                  className="flex items-start gap-2 text-[#141413]"
                >
                  <span className="text-[#6B6862] shrink-0">
                    [{log.timestamp}]
                  </span>
                  <span
                    className={`px-2 py-0.5 rounded-full text-[10px] font-semibold shrink-0 ${
                      log.actor === "AGORA_RTC" || log.actor === "SUPERVISOR"
                        ? "bg-rose-50 text-[#E11D48] border border-rose-200"
                        : log.actor === "ESP_MOSAICO"
                        ? "bg-[#FF4C01]/10 text-[#FF4C01] border border-[#FF4C01]/20"
                        : log.actor === "OFFICER"
                        ? "bg-emerald-50 text-[#059669] border border-emerald-200"
                        : "bg-black/[0.05] text-[#141413] border border-black/10"
                    }`}
                  >
                    {log.actor}
                  </span>
                  <span className="leading-snug text-[#141413]/90">
                    {log.message}
                  </span>
                </div>
              ))}
            </div>
          </div>
        </section>
      </main>
    </div>
  );
}

function StandardChecklistCard({
  item,
  onCycle,
}: {
  item: StandardChecklistItem;
  onCycle: () => void;
}) {
  const isPass = item.status === "PASS";
  const isViolation = item.status === "VIOLATION";

  return (
    <button
      type="button"
      onClick={onCycle}
      title="Click to cycle status: PENDING → PASS → VIOLATION → PENDING"
      className={`text-left rounded-2xl p-3.5 border transition-all cursor-pointer flex flex-col justify-between gap-2 hover:shadow-sm active:scale-[0.99] ${
        isViolation
          ? "bg-rose-50/70 border-rose-300/90 hover:border-rose-400"
          : isPass
          ? "bg-emerald-50/70 border-emerald-300/90 hover:border-emerald-400"
          : "bg-[#FAF9F6]/90 border-black/[0.08] hover:border-[#FF4C01]/35 hover:bg-white"
      }`}
    >
      <div className="flex items-start justify-between gap-2">
        <div className="flex items-center gap-1.5 flex-wrap">
          <span className="px-1.5 py-0.5 rounded-md bg-[#141413] text-white font-mono text-[10px] font-bold">
            {item.code}
          </span>
          <span className="px-2 py-0.5 rounded-full bg-[#FF4C01]/10 border border-[#FF4C01]/20 text-[#FF4C01] font-mono text-[9px] font-bold">
            {item.category}
          </span>
          {item.linkedEvidenceId && (
            <span className="px-2 py-0.5 rounded-full bg-white border border-black/10 text-[#141413] font-mono text-[9px] font-semibold">
              {item.linkedEvidenceId}
            </span>
          )}
        </div>

        <span
          className={`px-2 py-0.5 rounded-full text-[10px] font-mono font-bold shrink-0 flex items-center gap-1 border ${
            isViolation
              ? "bg-[#E11D48] text-white border-[#E11D48]"
              : isPass
              ? "bg-[#059669] text-white border-[#059669]"
              : "bg-white text-[#6B6862] border-black/10"
          }`}
        >
          {isPass && <CheckCircle2 className="w-3 h-3" />}
          {isViolation && <AlertTriangle className="w-3 h-3" />}
          {item.status}
        </span>
      </div>

      <div>
        <div className="text-xs font-extrabold text-[#141413] leading-snug">
          {item.title}
        </div>
        <div className="text-[11px] text-[#6B6862] leading-snug mt-0.5">
          {item.malayTitle}
        </div>
      </div>

      <div className="space-y-1">
        <div className="text-[10px] font-mono text-[#6B6862] leading-snug">
          § {item.lawRef}
        </div>
        {item.note && (
          <div className="text-[10px] text-[#141413]/85 bg-white/80 rounded-lg px-2 py-1 border border-black/[0.05] line-clamp-2">
            {item.note}
          </div>
        )}
      </div>
    </button>
  );
}

function EvidenceLinkCard({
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

  return (
    <div
      className={`rounded-2xl border p-4 transition-all shadow-xs ${
        isLocked
          ? "bg-white/90 border-emerald-300/90"
          : isPendingPhoto
          ? "bg-amber-50/85 border-amber-300"
          : "bg-white/90 border-[#FF4C01]/35"
      }`}
    >
      <div className="grid grid-cols-1 md:grid-cols-11 gap-3.5 items-center">
        {/* LEFT (5 cols): Supporting Photo + Spatial Orientation Proof */}
        <div className="md:col-span-5">
          {ev.photoDataUrl ? (
            <div className="relative rounded-xl overflow-hidden border border-black/10 bg-[#141413]">
              {/* eslint-disable-next-line @next/next/no-img-element */}
              <img
                src={ev.photoDataUrl}
                alt={`${ev.id} evidence`}
                className="w-full h-44 object-cover"
              />
              {ev.spatialProof && (
                <div className="bg-[#FAF9F6] border-t border-black/[0.06] px-3 py-1.5 flex flex-wrap items-center justify-between gap-1 text-[10px] font-mono text-[#141413] tabular-nums">
                  <span className="flex items-center gap-1 font-medium">
                    <Compass className="w-3 h-3 text-[#FF4C01]" />
                    {ev.spatialProof.compassDeg}°{" "}
                    {ev.spatialProof.compassCardinal} ·{" "}
                    {ev.spatialProof.angleLabel}
                  </span>
                  <span className="text-[#059669] font-semibold">
                    IMU {ev.spatialProof.blurCheck}
                  </span>
                </div>
              )}
            </div>
          ) : (
            <div className="h-44 rounded-xl border-2 border-dashed border-amber-400 bg-amber-50/80 flex flex-col items-center justify-center p-4 text-center gap-2">
              <AlertOctagon className="w-7 h-7 text-[#D97706] animate-bounce" />
              <div className="text-xs font-extrabold text-amber-950 uppercase">
                Missing Supporting Photo ({ev.id})
              </div>
              <p className="text-[11px] text-amber-900/80">
                Guardrail active: verbal finding cannot close without photo
                proof.
              </p>
              <button
                type="button"
                onClick={onSnapForPending}
                className="mt-1 px-3 py-1.5 rounded-full bg-[#D97706] hover:bg-amber-700 text-white font-semibold text-xs flex items-center gap-1.5 transition cursor-pointer"
              >
                <Camera className="w-3.5 h-3.5" />
                Snap Supporting Photo Now
              </button>
            </div>
          )}
        </div>

        {/* CENTER (1 col): Bidirectional Link Status Badge */}
        <div className="md:col-span-1 flex flex-col items-center justify-center py-1">
          <div
            className={`w-9 h-9 rounded-full flex items-center justify-center border ${
              isLocked
                ? "bg-emerald-50 border-emerald-300 text-[#059669]"
                : "bg-amber-50 border-amber-300 text-[#D97706] animate-pulse"
            }`}
          >
            <Link2 className="w-4 h-4" />
          </div>
          <span className="text-[9px] font-mono font-semibold mt-1 text-[#6B6862] text-center">
            {isLocked ? "BOUND" : "OPEN"}
          </span>
        </div>

        {/* RIGHT (5 cols): Linked Finding, VLM Extraction, Officer Quote & Bylaw */}
        <div className="md:col-span-5 flex flex-col gap-2">
          <div className="flex flex-wrap items-center justify-between gap-1.5">
            <div className="flex items-center gap-1.5">
              <span className="px-2 py-0.5 rounded-md bg-[#141413] text-white font-mono text-xs font-bold tabular-nums">
                {ev.id}
              </span>
              <span className="px-2 py-0.5 rounded-full bg-[#FF4C01]/10 border border-[#FF4C01]/25 text-[#FF4C01] text-[11px] font-bold">
                {ev.category}
              </span>
            </div>
            <span
              className={`px-2 py-0.5 rounded-full text-[10px] font-mono font-semibold border ${
                ev.severity === "COMPLIANT"
                  ? "bg-emerald-50 text-[#059669] border-emerald-200"
                  : ev.severity === "CRITICAL_HAZARD"
                  ? "bg-rose-50 text-[#E11D48] border-rose-200"
                  : ev.severity === "CLASS_B_VIOLATION"
                  ? "bg-amber-50 text-[#D97706] border-amber-200"
                  : "bg-orange-50 text-[#FF4C01] border-orange-200"
              }`}
            >
              {ev.severity.replace(/_/g, " ")}
            </span>
          </div>

          {ev.vlmSummary && (
            <div className="rounded-xl bg-[#FAF9F6] border border-black/[0.06] p-2.5 text-xs text-[#141413]">
              <span className="text-[10px] font-mono uppercase tracking-wide text-[#FF4C01] font-semibold block mb-0.5">
                Vision AI OCR &amp; Inspection
              </span>
              {ev.vlmSummary}
            </div>
          )}

          {ev.officerVoiceQuote ? (
            <div className="rounded-xl bg-emerald-50/80 border border-emerald-200 p-2.5 text-xs text-emerald-950">
              <span className="text-[10px] font-mono uppercase tracking-wide text-[#059669] font-semibold block mb-0.5">
                Officer Verbatim Voice Transcript
              </span>
              &ldquo;{ev.officerVoiceQuote}&rdquo;
            </div>
          ) : (
            <div className="rounded-xl bg-[#FF4C01]/[0.06] border border-[#FF4C01]/25 p-2.5 flex items-center justify-between gap-2">
              <span className="text-xs text-[#141413] font-medium">
                Awaiting officer voice confirmation...
              </span>
              <button
                type="button"
                onClick={onQuickConfirm}
                className="px-3 py-1 rounded-full bg-[#FF4C01] hover:bg-[#E54200] text-white font-semibold text-[11px] shrink-0 transition cursor-pointer"
              >
                Confirm &amp; Lock
              </button>
            </div>
          )}

          <div className="flex items-center justify-between text-[10px] font-mono text-[#6B6862] pt-0.5 tabular-nums">
            <span className="truncate max-w-[70%]" title={ev.bylawReference}>
              § {ev.bylawReference}
            </span>
            <span className="text-[#059669] font-semibold">
              #{ev.hashSignature}
            </span>
          </div>
        </div>
      </div>
    </div>
  );
}
