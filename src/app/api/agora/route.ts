import { NextResponse } from "next/server";
import {
  generateConvoAiUnifiedToken,
  generateRtcJoinToken,
  startRondaAgoraAgent,
  stopRondaAgoraAgent,
} from "@/lib/agora-agent";
import { getSession } from "@/lib/store";

export async function POST(req: Request) {
  try {
    const body = await req.json();
    const action = body?.action as string;
    const session = getSession();
    const channelName = body?.channelName || session.channelName;

    if (action === "token") {
      const uid = Number(body?.uid) || Math.floor(100000 + Math.random() * 800000);
      const tokenData = generateRtcJoinToken({ channelName, uid });
      const convoToken = generateConvoAiUnifiedToken({
        channelName,
        account: String(uid),
      });
      return NextResponse.json({
        ok: true,
        ...tokenData,
        convoToken,
      });
    }

    if (action === "start") {
      const started = await startRondaAgoraAgent({
        channelName,
        publicWebhookUrl: body?.publicWebhookUrl,
      });
      return NextResponse.json({
        ok: true,
        ...started,
        session: getSession(),
      });
    }

    if (action === "stop") {
      await stopRondaAgoraAgent();
      return NextResponse.json({
        ok: true,
        session: getSession(),
      });
    }

    return NextResponse.json(
      { ok: false, error: `Unknown Agora action: ${action}` },
      { status: 400 }
    );
  } catch (error) {
    const message =
      error instanceof Error ? error.message : "Agora request failed";
    return NextResponse.json({ ok: false, error: message }, { status: 500 });
  }
}
