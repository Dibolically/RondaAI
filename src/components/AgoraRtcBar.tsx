"use client";

import React, { useEffect, useRef, useState } from "react";
import {
  Headphones,
  Link2,
  Mic,
  MicOff,
  PhoneCall,
  PhoneOff,
  Radio,
  Sparkles,
  Volume2,
  X,
} from "lucide-react";
import type { InspectionSession } from "@/lib/types";

interface Props {
  session: InspectionSession;
  roleLabel?: "SUPERVISOR" | "OFFICER_BADGE";
  onStatusMessage?: (msg: string) => void;
}

export function AgoraRtcBar({
  session,
  roleLabel = "SUPERVISOR",
  onStatusMessage,
}: Props) {
  const [rtcJoined, setRtcJoined] = useState(false);
  const [micMuted, setMicMuted] = useState(false);
  const [remoteCount, setRemoteCount] = useState(0);
  const [agentBusy, setAgentBusy] = useState(false);
  const [rtcBusy, setRtcBusy] = useState(false);
  const [tunnelUrl, setTunnelUrl] = useState("");
  const [showTunnelBox, setShowTunnelBox] = useState(false);
  const [errorBanner, setErrorBanner] = useState<string | null>(null);

  const clientRef = useRef<unknown>(null);
  const localAudioRef = useRef<{
    setEnabled: (enabled: boolean) => Promise<void>;
    close: () => void;
  } | null>(null);

  useEffect(() => {
    return () => {
      if (localAudioRef.current) {
        try {
          localAudioRef.current.close();
        } catch {
          // ignore
        }
      }
      const c = clientRef.current as { leave?: () => Promise<void> } | null;
      if (c?.leave) {
        c.leave().catch(() => undefined);
      }
    };
  }, []);

  async function joinAgoraRtcChannel() {
    setRtcBusy(true);
    setErrorBanner(null);
    try {
      const uid =
        roleLabel === "SUPERVISOR"
          ? Math.floor(500000 + Math.random() * 90000)
          : Math.floor(200000 + Math.random() * 90000);

      const tokenRes = await fetch("/api/agora", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          action: "token",
          channelName: session.channelName,
          uid,
        }),
      });
      const tokenJson = await tokenRes.json();

      if (!tokenJson.ok) {
        setRtcJoined(true);
        if (roleLabel === "SUPERVISOR") {
          await fetch("/api/state", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({
              action: "supervisor_status",
              connected: true,
            }),
          });
        }
        setErrorBanner(
          "Simulated RTC room active. Add AGORA_APP_ID and AGORA_APP_CERTIFICATE in .env.local for live cloud audio."
        );
        onStatusMessage?.("Supervisor bridge active (demo simulation mode).");
        return;
      }

      const AgoraRTC = (await import("agora-rtc-sdk-ng")).default;
      const client = AgoraRTC.createClient({ mode: "rtc", codec: "vp8" });
      clientRef.current = client;

      client.on("user-published", async (user, mediaType) => {
        await client.subscribe(user, mediaType);
        if (mediaType === "audio") {
          user.audioTrack?.play();
        }
        setRemoteCount(client.remoteUsers.length);
      });

      client.on("user-unpublished", () => {
        setRemoteCount(client.remoteUsers.length);
      });

      client.on("user-left", () => {
        setRemoteCount(client.remoteUsers.length);
      });

      await client.join(
        tokenJson.appId,
        tokenJson.channelName,
        tokenJson.token,
        tokenJson.uid
      );

      const micTrack = await AgoraRTC.createMicrophoneAudioTrack({
        AEC: true,
        ANS: true,
        AGC: true,
      });
      localAudioRef.current = micTrack;
      await client.publish([micTrack]);

      setRtcJoined(true);
      setRemoteCount(client.remoteUsers.length);

      if (roleLabel === "SUPERVISOR") {
        await fetch("/api/state", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({
            action: "supervisor_status",
            connected: true,
          }),
        });
      }
      onStatusMessage?.(
        `Joined live Agora RTC channel "${tokenJson.channelName}" (UID ${tokenJson.uid}).`
      );
    } catch (err) {
      const msg = err instanceof Error ? err.message : "RTC join failed";
      setErrorBanner(msg);
    } finally {
      setRtcBusy(false);
    }
  }

  async function leaveAgoraRtcChannel() {
    try {
      if (localAudioRef.current) {
        localAudioRef.current.close();
        localAudioRef.current = null;
      }
      const c = clientRef.current as { leave?: () => Promise<void> } | null;
      if (c?.leave) {
        await c.leave();
      }
      clientRef.current = null;
    } finally {
      setRtcJoined(false);
      setRemoteCount(0);
      if (roleLabel === "SUPERVISOR") {
        await fetch("/api/state", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({
            action: "supervisor_status",
            connected: false,
          }),
        });
      }
    }
  }

  async function toggleMute() {
    if (!localAudioRef.current) {
      setMicMuted(!micMuted);
      return;
    }
    const nextMuted = !micMuted;
    await localAudioRef.current.setEnabled(!nextMuted);
    setMicMuted(nextMuted);
  }

  async function toggleConvoAiAgent() {
    setAgentBusy(true);
    setErrorBanner(null);
    try {
      const action = session.agoraAgentRunning ? "stop" : "start";
      const res = await fetch("/api/agora", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          action,
          channelName: session.channelName,
          publicWebhookUrl: tunnelUrl.trim() || undefined,
        }),
      });
      const json = await res.json();
      if (!json.ok) {
        setErrorBanner(json.error || "Could not start Agora ConvoAI agent");
      } else {
        onStatusMessage?.(
          action === "start"
            ? `Agora Conversational AI Agent active (${json.agentId})`
            : "Agora Conversational AI Agent stopped"
        );
      }
    } catch (err) {
      setErrorBanner(
        err instanceof Error ? err.message : "Agora request failed"
      );
    } finally {
      setAgentBusy(false);
    }
  }

  return (
    <div className="relative flex items-center gap-1.5">
      {/* Start / Stop Agora Cloud Conversational AI Agent */}
      <button
        type="button"
        disabled={agentBusy}
        onClick={toggleConvoAiAgent}
        className={`h-9 px-3 rounded-lg text-xs font-medium flex items-center gap-1.5 border transition-[background-color,border-color,color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer disabled:opacity-50 ${
          session.agoraAgentRunning
            ? "bg-emerald-500/[0.1] border-emerald-600/25 text-[#047857] hover:bg-emerald-500/[0.16]"
            : "bg-white/90 hover:bg-white border-[#141413]/[0.12] text-[#141413]"
        }`}
      >
        {session.agoraAgentRunning ? (
          <span className="w-1.5 h-1.5 rounded-full bg-[#059669] shrink-0" />
        ) : (
          <Sparkles className="w-3.5 h-3.5 text-[#FF4C01] shrink-0" />
        )}
        <span>
          {agentBusy
            ? "Connecting..."
            : session.agoraAgentRunning
            ? "ConvoAI Live"
            : "Agora ConvoAI"}
        </span>
      </button>

      <button
        type="button"
        onClick={() => setShowTunnelBox((prev) => !prev)}
        title="Configure HTTPS webhook tunnel URL"
        aria-label="Configure HTTPS webhook tunnel URL"
        aria-expanded={showTunnelBox}
        className={`h-9 w-9 rounded-lg border flex items-center justify-center transition-[background-color,border-color,color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer ${
          showTunnelBox || tunnelUrl.trim()
            ? "bg-[#FF4C01]/[0.08] border-[#FF4C01]/35 text-[#C83800]"
            : "bg-white/90 hover:bg-white border-[#141413]/[0.12] text-[#5C5953] hover:text-[#141413]"
        }`}
      >
        <Link2 className="w-3.5 h-3.5" />
      </button>

      {/* Join / Leave Live Multi-Party Agora RTC Audio Channel */}
      {!rtcJoined ? (
        <button
          type="button"
          disabled={rtcBusy}
          onClick={joinAgoraRtcChannel}
          className={`h-9 px-3 rounded-lg text-xs font-medium flex items-center gap-1.5 transition-[background-color,border-color,color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer disabled:opacity-50 ${
            session.supervisorRequested
              ? "bg-[#BE123C] hover:bg-[#9F1239] text-white"
              : "bg-[#141413] hover:bg-[#2A2A27] text-white"
          }`}
        >
          <PhoneCall className="w-3.5 h-3.5 shrink-0" />
          <span>
            {rtcBusy
              ? "Joining..."
              : roleLabel === "SUPERVISOR"
              ? "HQ RTC"
              : "Audio RTC"}
          </span>
        </button>
      ) : (
        <div className="h-9 inline-flex items-center gap-1.5 bg-rose-500/[0.1] border border-rose-600/25 rounded-lg px-2.5">
          <Radio className="w-3.5 h-3.5 text-[#BE123C] shrink-0" />
          <span className="text-xs font-semibold text-[#881337] tabular-nums">
            Live{" "}
            <span className="font-mono text-[11px]">({remoteCount + 1})</span>
          </span>
          <button
            type="button"
            onClick={toggleMute}
            className="h-6 w-6 rounded-md bg-white hover:bg-[#F6F4EE] border border-[#141413]/[0.1] text-[#141413] flex items-center justify-center transition-[background-color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
            title={micMuted ? "Unmute microphone" : "Mute microphone"}
            aria-label={micMuted ? "Unmute microphone" : "Mute microphone"}
          >
            {micMuted ? (
              <MicOff className="w-3.5 h-3.5 text-[#9A5200]" />
            ) : (
              <Mic className="w-3.5 h-3.5 text-[#047857]" />
            )}
          </button>
          <button
            type="button"
            onClick={leaveAgoraRtcChannel}
            className="h-6 px-2 rounded-md bg-[#BE123C] hover:bg-[#9F1239] text-white text-[11px] font-medium flex items-center gap-1 transition-[background-color] duration-[180ms] ease-[cubic-bezier(0.22,1,0.36,1)] cursor-pointer"
          >
            <PhoneOff className="w-3 h-3" />
            <span>Leave</span>
          </button>
        </div>
      )}

      {/* Anchored popover for Webhook URL and Status Notices (keeps header single-row) */}
      {(showTunnelBox || errorBanner) && (
        <div className="absolute right-0 top-full mt-2 z-40 w-[340px] max-w-[calc(100vw-2rem)] flex flex-col gap-2">
          {showTunnelBox && (
            <div className="rounded-xl bg-white/95 backdrop-blur-xl border border-[#141413]/[0.12] p-3 flex flex-col gap-2">
              <div className="flex items-center justify-between gap-2">
                <span className="text-xs font-semibold text-[#141413] flex items-center gap-1.5">
                  <Headphones className="w-3.5 h-3.5 text-[#FF4C01]" />
                  <span>Agora Cloud Webhook URL</span>
                </span>
                <button
                  type="button"
                  onClick={() => setShowTunnelBox(false)}
                  aria-label="Close webhook configuration"
                  className="h-6 w-6 rounded-md text-[#5C5953] hover:text-[#141413] hover:bg-[#141413]/[0.05] flex items-center justify-center cursor-pointer"
                >
                  <X className="w-3.5 h-3.5" />
                </button>
              </div>
              <input
                type="url"
                value={tunnelUrl}
                onChange={(e) => setTunnelUrl(e.target.value)}
                placeholder="https://example.trycloudflare.com"
                className="h-9 w-full bg-[#F6F4EE] border border-[#141413]/[0.12] rounded-lg px-2.5 text-xs font-mono text-[#141413] placeholder:text-[#5C5953]/70 focus:border-[#FF4C01]"
              />
            </div>
          )}

          {errorBanner && (
            <div className="rounded-xl bg-amber-50 border border-amber-600/25 px-3 py-2.5 flex items-start justify-between gap-2.5 text-xs text-amber-950">
              <span className="flex items-start gap-2 leading-snug">
                <Volume2 className="w-3.5 h-3.5 text-[#9A5200] shrink-0 mt-0.5" />
                <span>{errorBanner}</span>
              </span>
              <button
                type="button"
                onClick={() => setErrorBanner(null)}
                aria-label="Dismiss notice"
                className="h-5 w-5 rounded text-amber-900 hover:bg-amber-200/60 flex items-center justify-center shrink-0 cursor-pointer"
              >
                <X className="w-3.5 h-3.5" />
              </button>
            </div>
          )}
        </div>
      )}
    </div>
  );
}
