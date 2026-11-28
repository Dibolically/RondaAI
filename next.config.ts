import type { NextConfig } from "next";

const extraOrigins: string[] = [
  "*.trycloudflare.com",
  "*.ngrok-free.app",
  "establishing-wireless-ownership-tokyo.trycloudflare.com",
  "localhost",
  "127.0.0.1",
  "10.2.0.2",
];

if (process.env.PUBLIC_WEBHOOK_URL) {
  try {
    const parsedHost = new URL(process.env.PUBLIC_WEBHOOK_URL).host;
    if (parsedHost && !extraOrigins.includes(parsedHost)) {
      extraOrigins.push(parsedHost);
    }
  } catch {
    // ignore malformed URL
  }
}

const nextConfig: NextConfig = {
  allowedDevOrigins: extraOrigins,
  turbopack: {
    rules: {
      "*.css": {
        loaders: ["@tailwindcss/turbopack"],
        as: "*.css",
      },
    },
  },
};

export default nextConfig;
