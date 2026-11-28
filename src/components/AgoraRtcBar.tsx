"use client";

import React, { useEffect, useRef, useState } from "react";
import {
  Headphones,
  Mic,
  MicOff,
  PhoneCall,
  PhoneOff,
  Radio,
  Sparkles,
  Volume2,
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
      // Cleanup WebRTC session on unmount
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
        // Fallback demo simulation if AGORA_APP_ID not yet in .env.local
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
          "Simulated RTC room active (add AGORA_APP_ID & AGORA_APP_CERTIFICATE in .env.local for live cloud audio)."
        );
        onStatusMessage?.("Supervisor bridge active (Demo simulation mode).");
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
    <div className="flex flex-col gap-1.5">
      <div className="flex flex-wrap items-center gap-2">
        {/* Start / Stop Agora Cloud Conversational AI Agent */}
        <div className="flex items-center gap-1.5">
          <button
            type="button"
            disabled={agentBusy}
            onClick={toggleConvoAiAgent}
            className={`px-3.5 py-1.5 rounded-full text-xs font-semibold flex items-center gap-1.5 border transition cursor-pointer ${
              session.agoraAgentRunning
                ? "bg-emerald-50/90 border-emerald-300/80 text-[#059669] hover:bg-emerald-100/80"
                : "bg-[#FF4C01] hover:bg-[#E54200] border-[#FF4C01] text-white shadow-[0_4px_14px_rgba(255,76,1,0.22)]"
            }`}
          >
            <Sparkles className="w-3.5 h-3.5" />
            <span>
              {agentBusy
                ? "Connecting..."
                : session.agoraAgentRunning
                ? "Agora ConvoAI: ONLINE"
                : "Start Agora ConvoAI"}
            </span>
          </button>

          <button
            type="button"
            onClick={() => setShowTunnelBox(!showTunnelBox)}
            title="Configure HTTPS Tunnel URL for Agora Cloud Tool Webhooks"
            className="px-2.5 py-1.5 rounded-full text-[11px] font-mono bg-white/80 hover:bg-white border border-black/10 text-[#6B6862] hover:text-[#141413] transition cursor-pointer"
          >
            Webhook
          </button>
        </div>

        {/* Join / Leave Live Multi-Party Agora RTC Audio Channel */}
        {!rtcJoined ? (
          <button
            type="button"
            disabled={rtcBusy}
            onClick={joinAgoraRtcChannel}
            className={`px-3.5 py-1.5 rounded-full text-xs font-semibold flex items-center gap-1.5 transition cursor-pointer ${
              session.supervisorRequested
                ? "bg-[#E11D48] hover:bg-rose-700 text-white ring-2 ring-rose-300 animate-pulse shadow-sm"
                : "bg-[#141413] hover:bg-[#2B2B28] text-white shadow-sm"
            }`}
          >
            <PhoneCall className="w-3.5 h-3.5" />
            <span>
              {rtcBusy
                ? "Joining RTC..."
                : roleLabel === "SUPERVISOR"
                ? "Join Live Officer Channel (HQ RTC)"
                : "Join Agora Audio Channel"}
            </span>
          </button>
        ) : (
          <div className="flex items-center gap-1.5 bg-rose-50/95 border border-rose-200 rounded-full px-3 py-1 shadow-xs">
            <Radio className="w-3.5 h-3.5 text-[#E11D48] animate-pulse" />
            <span className="text-xs font-semibold text-rose-900 tabular-nums">
              RTC LIVE ({remoteCount + 1} in room)
            </span>
            <button
              type="button"
              onClick={toggleMute}
              className="p-1 rounded-full bg-white hover:bg-rose-100/70 border border-rose-200/80 text-[#141413] transition cursor-pointer"
              title={micMuted ? "Unmute Mic" : "Mute Mic"}
            >
              {micMuted ? (
                <MicOff className="w-3.5 h-3.5 text-[#D97706]" />
              ) : (
                <Mic className="w-3.5 h-3.5 text-[#059669]" />
              )}
            </button>
            <button
              type="button"
              onClick={leaveAgoraRtcChannel}
              className="px-2.5 py-0.5 rounded-full bg-[#E11D48] hover:bg-rose-700 text-white text-[11px] font-semibold flex items-center gap-1 transition cursor-pointer"
            >
              <PhoneOff className="w-3 h-3" />
              Leave
            </button>
          </div>
        )}
      </div>

      {showTunnelBox && (
        <div className="flex items-center gap-2 bg-white/85 backdrop-blur-md border border-black/10 rounded-xl p-2 text-xs shadow-sm">
          <Headphones className="w-4 h-4 text-[#FF4C01] shrink-0" />
          <input
            type="url"
            value={tunnelUrl}
            onChange={(e) => setTunnelUrl(e.target.value)}
            placeholder="Optional tunnel for cloud webhooks: https://xxx.trycloudflare.com"
            className="flex-1 bg-[#FAF9F6] border border-black/10 rounded-lg px-2.5 py-1 text-xs font-mono text-[#141413] placeholder:text-[#6B6862]/70 focus:outline-none focus:border-[#FF4C01]"
          />
        </div>
      )}

      {errorBanner && (
        <div className="flex items-center justify-between gap-2 rounded-xl bg-amber-50/95 border border-amber-200 px-3 py-1.5 text-[11px] text-amber-900">
          <span className="flex items-center gap-1.5">
            <Volume2 className="w-3.5 h-3.5 text-[#D97706] shrink-0" />
            {errorBanner}
          </span>
          <button
            type="button"
            onClick={() => setErrorBanner(null)}
            className="text-amber-700 hover:text-amber-950 font-bold cursor-pointer"
          >
            ✕
          </button>
        </div>
      )}
    </div>
  );
}
