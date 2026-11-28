"use client";

import React, { useEffect, useRef, useState } from "react";
import { MosaicoBadgeBezel } from "@/components/MosaicoBadgeBezel";
import { AgoraRtcBar } from "@/components/AgoraRtcBar";
import { Mic } from "lucide-react";
import type { InspectionSession } from "@/lib/types";

/**
 * Standalone Smartphone / Wearable Companion View (/badge)
 * Uses real rear camera + real phone IMU/Compass + Vibration API + Agora WebRTC!
 */
export default function WearableBadgeCompanionPage() {
  const [session, setSession] = useState<InspectionSession | null>(null);
  const [busy, setBusy] = useState(false);
  const [sensorsEnabled, setSensorsEnabled] = useState(false);
  const [pitch, setPitch] = useState(4);
  const [compass, setCompass] = useState(48);
  const [gyro, setGyro] = useState(0.1);
  const videoRef = useRef<HTMLVideoElement | null>(null);

  useEffect(() => {
    const pullState = () =>
      fetch("/api/state", { cache: "no-store" })
        .then((r) => r.json())
        .then(setSession)
        .catch(() => undefined);

    pullState();
    const pollId = setInterval(pullState, 2000);

    const es = new EventSource("/api/events");
    es.onmessage = (evt) => {
      try {
        setSession(JSON.parse(evt.data));
      } catch {
        // ignore
      }
    };
    return () => {
      clearInterval(pollId);
      es.close();
    };
  }, []);

  const enableHardwareSensors = async () => {
    try {
      const stream = await navigator.mediaDevices.getUserMedia({
        video: { facingMode: "environment", width: 640, height: 480 },
      });
      if (videoRef.current) {
        videoRef.current.srcObject = stream;
      }
    } catch {
      // fallback to preset frames if camera denied
    }

    // Request iOS/Android DeviceOrientation if gated
    const DOEvent = DeviceOrientationEvent as unknown as {
      requestPermission?: () => Promise<string>;
    };
    if (typeof DOEvent?.requestPermission === "function") {
      await DOEvent.requestPermission().catch(() => undefined);
    }

    window.addEventListener("deviceorientation", (e) => {
      if (typeof e.beta === "number") {
        // Holding phone vertically (~90 deg beta) = 0 deg eye-level pitch
        setPitch(Math.round(e.beta - 90));
      }
      if (typeof e.alpha === "number") {
        setCompass(Math.round((360 - e.alpha) % 360));
      }
    });

    window.addEventListener("devicemotion", (e) => {
      const r = e.rotationRate;
      if (r) {
        const rms =
          Math.sqrt(
            (r.alpha || 0) ** 2 + (r.beta || 0) ** 2 + (r.gamma || 0) ** 2
          ) / 120;
        setGyro(Number(rms.toFixed(2)));
      }
    });

    setSensorsEnabled(true);
  };

  const snapFromBadge = async () => {
    setBusy(true);
    try {
      let photoDataUrl: string | undefined;
      if (videoRef.current && videoRef.current.videoWidth > 0) {
        const c = document.createElement("canvas");
        c.width = videoRef.current.videoWidth;
        c.height = videoRef.current.videoHeight;
        c.getContext("2d")?.drawImage(videoRef.current, 0, 0);
        photoDataUrl = c.toDataURL("image/jpeg", 0.82);
      }

      const res = await fetch("/api/device", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          photo_data_url: photoDataUrl,
          pitch_deg: pitch,
          compass_deg: compass,
          gyro_rms: gyro,
        }),
      });
      const json = await res.json();
      if (json.spokenReply && "speechSynthesis" in window) {
        window.speechSynthesis.cancel();
        window.speechSynthesis.speak(
          new SpeechSynthesisUtterance(json.spokenReply)
        );
      }
    } finally {
      setBusy(false);
    }
  };

  const dictateVoice = () => {
    const SpeechRec =
      (window as unknown as { SpeechRecognition?: new () => unknown })
        .SpeechRecognition ||
      (window as unknown as { webkitSpeechRecognition?: new () => unknown })
        .webkitSpeechRecognition;
    if (!SpeechRec) return;
    const rec = new SpeechRec() as {
      lang: string;
      onresult: (e: { results: { 0: { transcript: string } }[] }) => void;
      start: () => void;
    };
    rec.lang = "en-US";
    rec.onresult = async (ev) => {
      const transcript = ev.results?.[0]?.[0]?.transcript;
      if (!transcript) return;
      const res = await fetch("/api/voice-turn", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ utterance: transcript }),
      });
      const json = await res.json();
      if (json.spokenReply && "speechSynthesis" in window) {
        window.speechSynthesis.speak(
          new SpeechSynthesisUtterance(json.spokenReply)
        );
      }
    };
    rec.start();
  };

  if (!session) {
    return (
      <div className="min-h-screen bg-black flex items-center justify-center text-slate-400 font-mono text-xs">
        Syncing Badge HUD...
      </div>
    );
  }

  return (
    <div className="min-h-screen bg-slate-950 flex flex-col items-center justify-center p-4 gap-4">
      <video ref={videoRef} autoPlay playsInline muted className="hidden" />

      {!sensorsEnabled && (
        <button
          type="button"
          onClick={enableHardwareSensors}
          className="px-4 py-2 rounded-xl bg-sky-500 text-slate-950 font-extrabold text-xs cursor-pointer"
        >
          Activate Rear Camera + Live IMU/Compass Sensors
        </button>
      )}

      <MosaicoBadgeBezel
        session={session}
        onSnap={snapFromBadge}
        onExplainOwner={async (lang) => {
          await fetch("/api/state", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ action: "explain_owner", language: lang }),
          });
        }}
        onEscalate={async () => {
          await fetch("/api/state", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ action: "escalate_supervisor" }),
          });
        }}
        busy={busy}
      />

      <div className="flex items-center gap-2">
        <button
          type="button"
          onClick={dictateVoice}
          className="px-4 py-2.5 rounded-xl bg-emerald-500 text-slate-950 font-extrabold text-xs flex items-center gap-1.5 cursor-pointer"
        >
          <Mic className="w-4 h-4" />
          Push-to-Talk Note
        </button>
        <AgoraRtcBar session={session} roleLabel="OFFICER_BADGE" />
      </div>
    </div>
  );
}
