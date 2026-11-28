"use client";

import React from "react";
import { DEMO_PROP_PRESETS } from "@/lib/demo-props";
import { Printer } from "lucide-react";

/**
 * 3 Full-Page Printable A4 Physical Demo Props (/props)
 * Print and tape at eye-level (Licence), high-up (Signboard), and table-level (Hygiene) for your 2-min demo video!
 */
export default function PrintableDemoPropsPage() {
  const propsList = [
    DEMO_PROP_PRESETS.LICENCE,
    DEMO_PROP_PRESETS.SIGNBOARD,
    DEMO_PROP_PRESETS.HYGIENE,
  ];

  return (
    <div className="min-h-screen bg-slate-900 text-white py-8 px-4 print:bg-white print:p-0">
      <div className="max-w-4xl mx-auto mb-6 flex items-center justify-between bg-slate-800 border border-slate-700 px-5 py-3.5 rounded-xl print:hidden">
        <div>
          <h1 className="text-sm font-black">
            3 Printable A4 Booth Props for RondaAI Video &amp; Stage Demo
          </h1>
          <p className="text-xs text-slate-300">
            Tape Prop 1 at eye-level, Prop 2 overhead (+36° tilt), and Prop 3
            low on a table (-38° tilt) to showcase physical IMU spatial tagging!
          </p>
        </div>
        <button
          type="button"
          onClick={() => window.print()}
          className="px-4 py-2 rounded-lg bg-amber-400 hover:bg-amber-300 text-slate-950 font-extrabold text-xs flex items-center gap-1.5 cursor-pointer"
        >
          <Printer className="w-4 h-4" />
          Print All 3 A4 Props
        </button>
      </div>

      <div className="max-w-4xl mx-auto space-y-8 print:space-y-0">
        {propsList.map((prop, idx) => (
          <div
            key={prop.key}
            className="bg-white text-slate-900 rounded-xl p-6 shadow-xl print:rounded-none print:shadow-none print:min-h-screen print:break-after-page flex flex-col justify-between"
          >
            <div className="flex items-center justify-between border-b border-slate-200 pb-2 mb-4 print:hidden">
              <span className="text-xs font-mono font-bold text-slate-600">
                STAGE PROP #{idx + 1} — {prop.title}
              </span>
              <span className="text-xs font-mono text-sky-700">
                Target Pitch: {prop.pitchDeg >= 0 ? `+${prop.pitchDeg}°` : `${prop.pitchDeg}°`}
              </span>
            </div>
            {/* eslint-disable-next-line @next/next/no-img-element */}
            <img
              src={prop.svgDataUrl}
              alt={prop.title}
              className="w-full h-auto rounded-lg border border-slate-300"
            />
            <p className="text-[11px] font-mono text-slate-500 mt-3 text-center">
              RondaAI Physical AI Hackathon Malaysia Prop · {prop.bylawReference}
            </p>
          </div>
        ))}
      </div>
    </div>
  );
}
