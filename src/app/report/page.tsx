"use client";

import React, { useEffect, useState } from "react";
import { Printer, ShieldCheck } from "lucide-react";
import type { InspectionSession } from "@/lib/types";

export default function OfficialInspectionReportPage() {
  const [session, setSession] = useState<InspectionSession | null>(null);

  useEffect(() => {
    fetch("/api/state", { cache: "no-store" })
      .then((r) => r.json())
      .then(setSession)
      .catch(() => undefined);
  }, []);

  if (!session) {
    return (
      <div className="min-h-screen bg-white text-[#141413] flex items-center justify-center font-mono text-sm">
        Generating Official PBT Inspection Dossier...
      </div>
    );
  }

  const lockedEvidence = session.evidence.filter((e) => e.status === "LOCKED");
  const allEvidence = session.evidence;
  const standardChecklist = session.standardChecklist || [];
  const passCount = standardChecklist.filter((i) => i.status === "PASS").length;
  const violationCount = standardChecklist.filter(
    (i) => i.status === "VIOLATION"
  ).length;

  return (
    <div className="min-h-screen bg-[#F7F5F0] text-[#141413] py-8 px-4 print:bg-white print:p-0">
      {/* Top Action Bar (Hidden in Print/PDF) */}
      <div className="max-w-4xl mx-auto mb-6 flex items-center justify-between bg-[#141413] text-white px-5 py-3.5 rounded-2xl shadow-lg print:hidden">
        <div className="flex items-center gap-2.5 text-sm font-bold">
          <ShieldCheck className="w-5 h-5 text-[#FF4C01]" />
          <span>Official Evidence-Linked PBT Site Inspection Dossier</span>
        </div>
        <button
          type="button"
          onClick={() => window.print()}
          className="px-4 py-2 rounded-full bg-[#FF4C01] hover:bg-[#E54200] text-white font-bold text-xs flex items-center gap-1.5 transition cursor-pointer"
        >
          <Printer className="w-4 h-4" />
          Print / Save Official PDF
        </button>
      </div>

      {/* Official A4 Document Sheet */}
      <div className="max-w-4xl mx-auto bg-white border border-black/10 rounded-2xl shadow-xl p-8 md:p-10 print:shadow-none print:border-none print:rounded-none">
        {/* Municipal Letterhead */}
        <div className="border-b-4 border-[#141413] pb-4 flex items-start justify-between gap-4">
          <div>
            <div className="text-xs font-mono uppercase tracking-widest text-[#6B6862]">
              Pihak Berkuasa Tempatan · Malaysia
            </div>
            <h1 className="text-2xl font-black uppercase tracking-tight text-[#141413] mt-0.5">
              {session.councilName}
            </h1>
            <p className="text-sm font-bold text-[#141413]/80">
              JABATAN PENGUATKUASAAN &amp; PELESENAN PREMIS — SITE INSPECTION
              &amp; COMPOUND DOSSIER
            </p>
          </div>
          <div className="text-right font-mono text-xs text-[#141413]/80 tabular-nums">
            <div className="font-bold text-[#141413]">{session.sessionId}</div>
            <div>Date: {new Date().toLocaleDateString("en-MY")}</div>
            <div>Time Started: {session.startedAt} MYT</div>
            <div className="mt-1 inline-block px-2 py-0.5 bg-[#FF4C01] text-white font-bold rounded-xs">
              RondaAI · ESP-MOSAICO VERIFIED
            </div>
          </div>
        </div>

        {/* Premises & Officer Metadata Table */}
        <div className="grid grid-cols-2 gap-4 my-6 text-xs border border-black/15 rounded-xl p-4 bg-[#FAF9F6]">
          <div>
            <div className="text-[#6B6862] uppercase font-bold text-[10px]">
              Inspected Premises
            </div>
            <div className="font-bold text-sm text-[#141413] mt-0.5">
              {session.premisesName}
            </div>
            <div className="text-[#141413]/80 mt-0.5">
              {session.premisesAddress}
            </div>
            <div className="font-mono text-[#141413]/80 mt-1">
              Licence Ref: {session.licenceNumber}
            </div>
          </div>
          <div>
            <div className="text-[#6B6862] uppercase font-bold text-[10px]">
              Inspecting Officer &amp; Edge Hardware
            </div>
            <div className="font-bold text-sm text-[#141413] mt-0.5">
              {session.officerName} ({session.officerBadgeId})
            </div>
            <div className="text-[#141413]/80 mt-0.5">
              Hardware: {session.deviceInfo?.firmware || "Espressif ESP-Mosaico"}{" "}
              (OV3640 + BMI270 + BMM150)
              {session.deviceInfo?.ip ? ` · IP ${session.deviceInfo.ip}` : ""}
            </div>
            <div className="font-mono text-[#141413]/80 mt-1">
              Agora RTC Channel: {session.channelName}
            </div>
          </div>
        </div>

        {/* 6-Item Standard Malaysian PBT Premises Checklist Table */}
        <div className="mb-7 break-inside-avoid">
          <div className="flex items-center justify-between border-b-2 border-[#141413] pb-1.5 mb-3">
            <h2 className="text-sm font-black uppercase tracking-wider text-[#141413]">
              Standard Malaysian PBT Premises Inspection Checklist (6 Statutory
              Items)
            </h2>
            <span className="font-mono text-[11px] font-bold text-[#6B6862] tabular-nums">
              PASS: {passCount} · VIOLATION: {violationCount} · PENDING:{" "}
              {standardChecklist.length - passCount - violationCount}
            </span>
          </div>

          <div className="overflow-hidden border border-black/15 rounded-lg">
            <table className="w-full text-left border-collapse text-xs">
              <thead>
                <tr className="bg-[#FAF9F6] border-b border-black/15 text-[10px] font-mono uppercase tracking-wider text-[#6B6862]">
                  <th className="py-2.5 px-3 w-16">Code</th>
                  <th className="py-2.5 px-3">Inspection Item (EN / BM)</th>
                  <th className="py-2.5 px-3">Statutory Reference</th>
                  <th className="py-2.5 px-3 w-24 text-center">Status</th>
                  <th className="py-2.5 px-3 w-36">Evidence / Notes</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-black/10">
                {standardChecklist.map((item) => (
                  <tr key={item.id} className="align-top">
                    <td className="py-2.5 px-3 font-mono font-bold text-[#141413]">
                      {item.code}
                    </td>
                    <td className="py-2.5 px-3">
                      <div className="font-bold text-[#141413]">
                        {item.title}
                      </div>
                      <div className="text-[11px] text-[#6B6862]">
                        {item.malayTitle}
                      </div>
                    </td>
                    <td className="py-2.5 px-3 font-mono text-[10px] text-[#141413]/80">
                      {item.lawRef}
                    </td>
                    <td className="py-2.5 px-3 text-center">
                      <span
                        className={`inline-block px-2 py-0.5 rounded font-mono text-[10px] font-bold ${
                          item.status === "PASS"
                            ? "bg-emerald-100 text-emerald-900 border border-emerald-300"
                            : item.status === "VIOLATION"
                            ? "bg-rose-100 text-rose-900 border border-rose-300"
                            : "bg-slate-100 text-slate-700 border border-slate-300"
                        }`}
                      >
                        {item.status}
                      </span>
                    </td>
                    <td className="py-2.5 px-3 text-[10px] text-[#141413]/80">
                      {item.linkedEvidenceId && (
                        <div className="font-mono font-bold text-[#141413]">
                          Ref: {item.linkedEvidenceId}
                        </div>
                      )}
                      {item.note ? (
                        <div className="mt-0.5 leading-snug">{item.note}</div>
                      ) : (
                        <span className="text-[#6B6862]">—</span>
                      )}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </div>

        {/* Multilingual Owner Readout Record (if delivered) */}
        {(session.lastOwnerReadout?.text || session.ownerExplanationText) && (
          <div className="mb-7 border border-[#FF4C01]/30 bg-[#FAF9F6] rounded-xl p-4 text-xs break-inside-avoid">
            <div className="font-mono text-[10px] font-bold uppercase tracking-wider text-[#FF4C01] mb-1">
              Multilingual Shop-Owner Briefing Delivered (
              {session.lastOwnerReadout?.language ||
                session.ownerExplanationLang}
              )
            </div>
            <p className="text-[#141413] leading-relaxed">
              {session.lastOwnerReadout?.text || session.ownerExplanationText}
            </p>
          </div>
        )}

        {/* Evidence-Bound Findings */}
        <h2 className="text-sm font-black uppercase tracking-wider border-b-2 border-[#141413] pb-1.5 mb-4">
          Photo-Bound Inspection Findings ({lockedEvidence.length} Locked /{" "}
          {allEvidence.length} Total)
        </h2>

        {allEvidence.length === 0 ? (
          <p className="text-sm text-[#6B6862] italic py-8 text-center">
            No findings recorded in current session yet. Capture evidence in the
            Command Portal first.
          </p>
        ) : (
          <div className="space-y-5">
            {allEvidence.map((ev) => (
              <div
                key={ev.id}
                className="border border-black/15 rounded-xl p-4 grid grid-cols-12 gap-4 break-inside-avoid"
              >
                <div className="col-span-5">
                  {ev.photoDataUrl ? (
                    // eslint-disable-next-line @next/next/no-img-element
                    <img
                      src={ev.photoDataUrl}
                      alt={ev.id}
                      className="w-full h-40 object-cover rounded-lg border border-black/15"
                    />
                  ) : (
                    <div className="w-full h-40 rounded-lg border-2 border-dashed border-amber-500 flex items-center justify-center text-xs font-bold text-amber-700">
                      NO SUPPORTING PHOTO ATTACHED
                    </div>
                  )}
                  {ev.spatialProof && (
                    <div className="mt-1.5 font-mono text-[10px] text-[#6B6862]">
                      Compass: {ev.spatialProof.compassDeg}°{" "}
                      {ev.spatialProof.compassCardinal} |{" "}
                      {ev.spatialProof.angleLabel} | IMU:{" "}
                      {ev.spatialProof.blurCheck}
                    </div>
                  )}
                </div>

                <div className="col-span-7 flex flex-col justify-between text-xs">
                  <div className="space-y-2">
                    <div className="flex items-center justify-between">
                      <span className="font-mono font-black text-sm text-[#141413]">
                        {ev.id} · {ev.category}
                      </span>
                      <span className="px-2 py-0.5 rounded bg-[#141413] text-white font-mono text-[10px] font-bold">
                        {ev.severity.replace(/_/g, " ")}
                      </span>
                    </div>

                    <div>
                      <span className="font-bold text-[#6B6862] block">
                        Vision AI Verification:
                      </span>
                      <p className="text-[#141413]">
                        {ev.vlmSummary || "Pending frame analysis"}
                      </p>
                    </div>

                    <div>
                      <span className="font-bold text-[#6B6862] block">
                        Inspecting Officer Verbatim Finding:
                      </span>
                      <p className="italic font-medium text-[#141413]">
                        &ldquo;
                        {ev.officerVoiceQuote || "Pending confirmation"}
                        &rdquo;
                      </p>
                    </div>

                    <div className="font-mono text-[11px] text-[#141413]/85">
                      <strong>By-Law Citation:</strong> {ev.bylawReference}
                    </div>
                  </div>

                  <div className="pt-2 mt-2 border-t border-black/10 flex items-center justify-between font-mono text-[10px] text-[#6B6862]">
                    <span>Captured: {ev.capturedAt} MYT</span>
                    <span>Chain Hash: SHA256-{ev.hashSignature}</span>
                  </div>
                </div>
              </div>
            ))}
          </div>
        )}

        {/* Signatures */}
        <div className="grid grid-cols-2 gap-8 mt-10 pt-6 border-t-2 border-black/15 text-xs break-inside-avoid">
          <div>
            <div className="h-12 border-b border-black/35 mb-1.5" />
            <div className="font-bold text-[#141413]">{session.officerName}</div>
            <div className="text-[#6B6862]">
              Inspecting Officer ({session.officerBadgeId})
            </div>
          </div>
          <div>
            <div className="h-12 border-b border-black/35 mb-1.5" />
            <div className="font-bold text-[#141413]">
              Senior Enforcement Supervisor / Shop Representative
            </div>
            <div className="text-[#6B6862]">
              14-Day Rectification Notice Acknowledged
            </div>
          </div>
        </div>
      </div>
    </div>
  );
}
