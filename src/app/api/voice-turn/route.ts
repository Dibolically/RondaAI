import { NextResponse } from "next/server";
import { getSession } from "@/lib/store";
import { processOfficerUtterance } from "@/lib/voice-router";

export async function POST(req: Request) {
  try {
    const body = await req.json();
    const utterance = String(body?.utterance || "").trim();
    if (!utterance) {
      return NextResponse.json(
        { ok: false, error: "Empty utterance" },
        { status: 400 }
      );
    }

    const result = await processOfficerUtterance(utterance);
    return NextResponse.json({
      ok: true,
      ...result,
      session: getSession(),
    });
  } catch (error) {
    const message =
      error instanceof Error ? error.message : "Voice turn processing failed";
    return NextResponse.json({ ok: false, error: message }, { status: 500 });
  }
}
