import { processOfficerUtterance } from "@/lib/voice-router";

function extractMessageText(content: unknown): string {
  if (typeof content === "string") return content;
  if (Array.isArray(content)) {
    return content
      .map((part) => {
        if (typeof part === "string") return part;
        if (part && typeof part === "object" && "text" in part) {
          return String((part as { text?: unknown }).text || "");
        }
        return "";
      })
      .join(" ")
      .trim();
  }
  return "";
}

export async function OPTIONS() {
  return new Response(null, {
    status: 204,
    headers: {
      "Access-Control-Allow-Origin": "*",
      "Access-Control-Allow-Methods": "POST, OPTIONS",
      "Access-Control-Allow-Headers": "Content-Type, Authorization",
    },
  });
}

/**
 * OpenAI-compatible Server-Sent Events (SSE) Custom LLM endpoint for Agora BotStation / Agent Studio.
 * Works with both Base URL `https://<tunnel>/api/llm` and Full URL `https://<tunnel>/api/llm/chat/completions`.
 */
export async function POST(req: Request) {
  const body = await req.json().catch(() => ({}));
  const messages = Array.isArray(body?.messages) ? body.messages : [];
  const lastUserMessage = [...messages]
    .reverse()
    .find((m: { role?: string }) => m?.role === "user");

  const userText =
    extractMessageText(lastUserMessage?.content) || "Audit status";

  const { spokenReply } = await processOfficerUtterance(userText);

  if (body?.stream === false) {
    return Response.json(
      {
        id: `chatcmpl-${Date.now()}`,
        object: "chat.completion",
        created: Math.floor(Date.now() / 1000),
        model: body?.model || "ronda-inspector-v1",
        choices: [
          {
            index: 0,
            message: { role: "assistant", content: spokenReply },
            finish_reason: "stop",
          },
        ],
      },
      { headers: { "Access-Control-Allow-Origin": "*" } }
    );
  }

  const encoder = new TextEncoder();
  const id = `chatcmpl-${Date.now()}`;
  const created = Math.floor(Date.now() / 1000);
  const modelName = body?.model || "ronda-inspector-v1";

  const stream = new ReadableStream({
    start(controller) {
      const chunk = {
        id,
        object: "chat.completion.chunk",
        created,
        model: modelName,
        choices: [
          {
            index: 0,
            delta: { role: "assistant", content: spokenReply },
            finish_reason: null,
          },
        ],
      };
      const doneChunk = {
        id,
        object: "chat.completion.chunk",
        created,
        model: modelName,
        choices: [
          {
            index: 0,
            delta: {},
            finish_reason: "stop",
          },
        ],
      };

      controller.enqueue(encoder.encode(`data: ${JSON.stringify(chunk)}\n\n`));
      controller.enqueue(
        encoder.encode(`data: ${JSON.stringify(doneChunk)}\n\n`)
      );
      controller.enqueue(encoder.encode("data: [DONE]\n\n"));
      controller.close();
    },
  });

  return new Response(stream, {
    headers: {
      "Content-Type": "text/event-stream",
      "Cache-Control": "no-cache",
      Connection: "keep-alive",
      "X-Accel-Buffering": "no",
      "Access-Control-Allow-Origin": "*",
    },
  });
}
