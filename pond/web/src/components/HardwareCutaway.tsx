// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 ReefOS Contributors

/*
 * Unified interactive architectural cutaway & live traffic view of the
 * Ubiquiti Wave Fiber ONU:
 *   SC/APC Fibre -> RTL8290C BOSA -> RTL9601D SoC (GPON MAC, HW Switch, Lexra
 *   LX5281 CPU, with 64 MB RAM and 16 MB SPI NOR Flash) -> RTL8221B 2.5GbE PHY
 *   -> RJ45 Router, plus physical LAN/PON/PWR LEDs and live OLT GEM channels.
 * Every block displays live telemetry from pond and navigates to its detail
 * page on click. Inspired by Peter-Pon's "Under the hood" view.
 */

import { Link, useNavigate } from "@tanstack/react-router";
import type { CSSProperties, KeyboardEvent, ReactNode } from "react";
import type { Rates } from "../api/live";
import type { Banks, Firmware, Live } from "../api/types";
import { useI18n } from "../i18n";
import { bitrate, dbmText, decimal, integer, percent } from "../lib/format";
import {
  fibre as fibreView,
  type GemView,
  gems as gemViews,
  hostLink,
  LIGHT_TONE,
  laneMode,
  linkSpeed,
  memory,
  session as sessionView,
  type Tone,
  thermal,
} from "../lib/state";
import { useGemText } from "./Gem";

const TONE_STROKE: Record<Tone, string> = {
  good: "var(--color-success)",
  warn: "var(--color-warning)",
  bad: "var(--color-error)",
  info: "var(--color-info)",
  neutral: "var(--color-base-300)",
};

const USE_ACCENT: Record<GemView["use"] | "multicast", string> = {
  session: "border-l-primary",
  bridged: "border-l-info",
  ends: "border-l-base-300",
  multicast: "border-l-secondary",
};

const DL_COLOR = "var(--color-down)";
const UL_COLOR = "var(--color-up)";

/*
 * The dots of a line: one speed on every line and at any traffic, since a new
 * duration would put each dot elsewhere in the middle of its way. Traffic
 * shows in their size and light, which change without a jump. They start on
 * their way, and are the page's only sign of life, so that a system which
 * asks for less motion has them too: they are few, small and steady.
 */
const DOT_SPEED = 26; /* units of the drawing a second */
const DOT_GAP = 26;

function onActivate(go: () => void) {
  return (e: KeyboardEvent<SVGGElement>) => {
    if (e.key === "Enter" || e.key === " ") {
      e.preventDefault();
      go();
    }
  };
}

function FlowTrace({
  x1,
  x2,
  y,
  color,
  bps,
  active,
  reverse = false,
}: {
  x1: number;
  x2: number;
  y: number;
  color: string;
  bps: number;
  active: boolean;
  reverse?: boolean;
}) {
  const from = reverse ? x2 : x1;
  const to = reverse ? x1 : x2;
  const way = Math.abs(x2 - x1);
  const count = Math.max(2, Math.round(way / DOT_GAP));
  const secs = way / DOT_SPEED;
  const level = bps > 25e6 ? 1 : bps > 100_000 ? 0.85 : 0.6;

  return (
    <g>
      <line
        x1={x1}
        y1={y}
        x2={x2}
        y2={y}
        stroke={color}
        strokeWidth={active ? 2.5 : 1.5}
        strokeOpacity={active ? 0.55 : 0.2}
        strokeDasharray={active ? undefined : "4 4"}
        strokeLinecap="round"
      />
      {active && (
        <g fill={color} className="flow-dots" style={{ opacity: level }}>
          {Array.from({ length: count }, (_, idx) => (
            <circle
              key={`${x1}-${x2}-${y}-${idx}`}
              className="flow-dot"
              cx={from}
              cy={y}
              r={3}
              style={
                {
                  "--way": `${to - from}px`,
                  animationDuration: `${secs}s`,
                  animationDelay: `${(-idx / count) * secs}s`,
                } as CSSProperties
              }
            />
          ))}
        </g>
      )}
    </g>
  );
}

/** Both ways between two parts of the upright drawing. */
function UprightTrace({
  down,
  up,
  downBps,
  upBps,
}: {
  down: boolean;
  up: boolean;
  downBps: number;
  upBps: number;
}) {
  return (
    <svg viewBox="0 0 60 36" className="mx-auto block h-9 w-15" aria-hidden="true">
      <g transform="translate(18 0) rotate(90)">
        <FlowTrace x1={0} x2={36} y={0} color={DL_COLOR} bps={downBps} active={down} />
      </g>
      <g transform="translate(42 0) rotate(90)">
        <FlowTrace x1={0} x2={36} y={0} color={UL_COLOR} bps={upBps} active={up} reverse />
      </g>
    </svg>
  );
}

/** One part of the upright drawing: what it is, and its figures at the right. */
function UprightPart({
  to,
  name,
  sub,
  tone,
  children,
}: {
  to: string;
  name: ReactNode;
  sub: ReactNode;
  tone: Tone;
  children: ReactNode;
}) {
  return (
    <Link
      to={to}
      className="flex items-center justify-between gap-3 rounded-xl border-2 bg-base-200 px-4 py-3 transition-colors hover:bg-base-300/60"
      style={{ borderColor: TONE_STROKE[tone] }}
    >
      <span className="min-w-0">
        <span className="block text-sm font-semibold">{name}</span>
        <span className="block text-xs text-base-content/70">{sub}</span>
      </span>
      <span className="tabular shrink-0 text-right text-xs text-base-content/70 [&>b]:block [&>b]:text-sm [&>b]:font-semibold [&>b]:text-base-content">
        {children}
      </span>
    </Link>
  );
}

export function HardwareCutaway({
  live,
  rate,
  firmware,
  banks,
}: {
  live: Live | undefined;
  rate: Rates | undefined;
  firmware: Firmware | undefined;
  banks: Banks | undefined;
}) {
  const { t, lang } = useI18n();
  const navigate = useNavigate();
  const gemText = useGemText();
  const go = (to: string) => () => navigate({ to });

  const isSfp = /dfp-34x|sfp/i.test(live?.model ?? "");
  const f = fibreView(live);
  const s = sessionView(live);
  const link = hostLink(live);
  const mem = memory(live);
  const th = thermal(live);
  const lane = laneMode(live);
  const channels = gemViews(live);

  const downBps = rate?.wanDown ?? 0;
  const upBps = rate?.wanUp ?? 0;
  const cpuBusy = rate?.cpuBusy ?? null;
  const hwOffload = Boolean(rate && downBps + upBps > 20e6 && rate.cpuFrames < 200);

  const bosaTemp = f.temperature;
  const bosaTempTone: Tone =
    bosaTemp == null ? "neutral" : bosaTemp >= 85 ? "bad" : bosaTemp >= 78 ? "warn" : "good";
  const dieTemp = th?.dieC ?? null;
  const dieTempTone: Tone = th?.tone ?? "neutral";
  const cpuTone: Tone =
    cpuBusy == null ? "neutral" : cpuBusy > 0.85 ? "bad" : cpuBusy > 0.65 ? "warn" : "info";
  const memTone: Tone =
    mem == null ? "neutral" : mem.share > 0.85 ? "bad" : mem.share > 0.65 ? "warn" : "good";

  const memAvailMib =
    live?.memory?.available_kb != null ? (live.memory.available_kb / 1024).toFixed(1) : null;
  const memTotalMib =
    live?.memory?.total_kb != null ? Math.round(live.memory.total_kb / 1024) : isSfp ? 32 : 64;

  const runningBankIdx = firmware?.running ?? banks?.selection?.active_bank ?? null;
  const runningBankLabel =
    runningBankIdx === 0 ? "System A" : runningBankIdx === 1 ? "System B" : "SPI NOR";
  const versionText = live?.image?.version ?? firmware?.banks?.[runningBankIdx ?? 0]?.version ?? "";

  const totalFlashMib = banks?.partitions?.length
    ? Math.round(banks.partitions.reduce((acc, p) => acc + p.size_b, 0) / (1024 * 1024))
    : isSfp
      ? 8
      : 16;

  const gemCount = channels.length;
  const onuId = f.onuId;
  const eqd = live?.onu?.eqd;
  const biasMa = live?.optics?.bias_ma;
  const opticalActive = f.rxDbm != null;
  const uplinkActive = f.connected;
  const lanActive = link.up;
  const socName = "RTL9601D · GPON SoC";

  return (
    <div className="@container space-y-4">
      {/* Where the drawing would be too small to read, its parts from top to bottom. */}
      <div className="mx-auto max-w-md @min-[760px]:hidden">
        <UprightPart
          to="/switch/fibre"
          name={t("hardware.fibre")}
          sub="SC/APC · OLT"
          tone={LIGHT_TONE[f.quality]}
        >
          <b>{dbmText(f.rxDbm, lang)}</b>
          {f.state.toUpperCase()} · {f.connected ? t("hardware.online") : t(`state.${f.stateKey}`)}
        </UprightPart>
        <UprightTrace down={opticalActive} up={uplinkActive} downBps={downBps} upBps={upBps} />
        <UprightPart
          to="/switch/fibre"
          name={isSfp ? "BOSA" : "RTL8290C · BOSA"}
          sub={t("hardware.bosaSub")}
          tone={bosaTempTone}
        >
          <b>↓ {dbmText(f.rxDbm, lang)}</b>
          <b>↑ {dbmText(f.txDbm, lang)}</b>
          {bosaTemp != null ? `${decimal(bosaTemp, 1, lang)} °C` : "–"}
        </UprightPart>
        <UprightTrace down={opticalActive} up={uplinkActive} downBps={downBps} upBps={upBps} />
        <UprightPart to="/switch/vlans" name={socName} sub={t("hardware.switch")} tone="info">
          <b>
            ↓ {bitrate(rate?.wanDown, lang)} · ↑ {bitrate(rate?.wanUp, lang)}
          </b>
          {dieTemp != null ? `${decimal(dieTemp, 0, lang)} °C` : "–"}
        </UprightPart>
        <UprightTrace
          down={lanActive}
          up={lanActive && uplinkActive}
          downBps={downBps}
          upBps={upBps}
        />
        <UprightPart
          to="/switch/sfp"
          name={isSfp ? "SFP SerDes" : "RTL8221B"}
          sub={isSfp ? t("hardware.sfpHostLane") : "2.5GbE PHY"}
          tone={lanActive ? "good" : "bad"}
        >
          <b>{linkSpeed(link.speedMbit, lang) ?? "–"}</b>
          {lane ?? "2500Base-X"}
        </UprightPart>
        <UprightTrace
          down={lanActive}
          up={lanActive && uplinkActive}
          downBps={downBps}
          upBps={upBps}
        />
        <UprightPart
          to="/switch/sfp"
          name={t("hardware.router")}
          sub={isSfp ? "SFP Host" : "RJ45 LAN"}
          tone={lanActive ? "good" : "neutral"}
        >
          <b>{lanActive ? t("sfp.up") : t("sfp.down")}</b>
        </UprightPart>
      </div>
      <div className="hidden @min-[760px]:block">
        <svg
          viewBox="0 0 1120 336"
          role="img"
          aria-label={t("hardware.aria")}
          className="mx-auto block h-auto w-full max-w-[76rem] select-none"
        >
          <defs>
            <filter id="hw-glow" x="-60%" y="-60%" width="220%" height="220%">
              <feGaussianBlur stdDeviation="2.2" result="blur" />
              <feMerge>
                <feMergeNode in="blur" />
                <feMergeNode in="SourceGraphic" />
              </feMerge>
            </filter>
          </defs>
          {/* Outer PCB / Chassis Frame */}
          <rect
            x={136}
            y={12}
            width={848}
            height={286}
            rx={16}
            fill="var(--color-base-200)"
            fillOpacity={0.6}
            stroke="var(--color-base-300)"
            strokeWidth={1.5}
          />
          <text
            x={156}
            y={33}
            className="fill-current text-[11px] font-bold tracking-wider uppercase opacity-80"
          >
            {live?.model ?? "WaveOS GPON ONU"} · {isSfp ? "GPON SFP 2.5G" : "GPON 2.5GbE"}
          </text>

          {/* Physical Wave Fiber ONU LEDs (LAN · PON · PWR); SFP sticks have no chassis LEDs */}
          {!isSfp && (
            <g
              transform="translate(680, 30)"
              className="fill-current text-[10px] font-semibold tracking-wider opacity-85"
            >
              <circle
                cx={0}
                cy={-3.5}
                r={3.5}
                fill={lanActive ? "var(--color-success)" : "var(--color-base-300)"}
                filter={lanActive ? "url(#hw-glow)" : undefined}
                className={lanActive && downBps + upBps > 50_000 ? "hw-led-pulse" : undefined}
              />
              <text x={8} y={0}>
                LAN
              </text>
              <circle
                cx={52}
                cy={-3.5}
                r={3.5}
                fill={TONE_STROKE[f.tone]}
                filter="url(#hw-glow)"
                className={!f.connected ? "hw-led-pulse" : undefined}
              />
              <text x={60} y={0}>
                PON
              </text>
              <circle
                cx={106}
                cy={-3.5}
                r={3.5}
                fill="var(--color-success)"
                filter="url(#hw-glow)"
              />
              <text x={114} y={0}>
                PWR
              </text>
            </g>
          )}

          {/* GPON State Pill */}
          <g transform="translate(862, 20)">
            <rect
              x={0}
              y={0}
              width={106}
              height={20}
              rx={10}
              fill={TONE_STROKE[f.tone]}
              fillOpacity={0.16}
              stroke={TONE_STROKE[f.tone]}
              strokeWidth={1}
            />
            <circle
              cx={12}
              cy={10}
              r={3.5}
              fill={TONE_STROKE[f.tone]}
              filter="url(#hw-glow)"
              className={!f.connected ? "hw-led-pulse" : undefined}
            />
            <text x={22} y={13.5} className="fill-current text-[10.5px] font-semibold">
              {f.state.toUpperCase()} ·{" "}
              {f.connected ? t("hardware.online") : t(`state.${f.stateKey}`)}
            </text>
          </g>

          {/* Bus traces: RAM & Flash -> RTL9601D SoC */}
          <line
            x1={466}
            y1={108}
            x2={466}
            y2={126}
            stroke="var(--color-base-content)"
            strokeOpacity={0.25}
            strokeWidth={2}
            strokeDasharray="3 3"
          />
          <line
            x1={690}
            y1={108}
            x2={690}
            y2={126}
            stroke="var(--color-base-content)"
            strokeOpacity={0.25}
            strokeWidth={2}
            strokeDasharray="3 3"
          />

          {/* Optical traces: SC/APC Fibre <-> RTL8290C BOSA */}
          <FlowTrace
            x1={108}
            x2={154}
            y={170}
            color={DL_COLOR}
            bps={downBps}
            active={opticalActive}
          />
          <FlowTrace
            x1={108}
            x2={154}
            y={212}
            color={UL_COLOR}
            bps={upBps}
            active={uplinkActive}
            reverse
          />

          {/* Internal traces: BOSA <-> RTL9601D SoC */}
          <FlowTrace
            x1={334}
            x2={366}
            y={170}
            color={DL_COLOR}
            bps={downBps}
            active={opticalActive}
          />
          <FlowTrace
            x1={334}
            x2={366}
            y={212}
            color={UL_COLOR}
            bps={upBps}
            active={uplinkActive}
            reverse
          />

          {/* Internal traces: RTL9601D SoC <-> RTL8221B PHY */}
          <FlowTrace x1={796} x2={826} y={170} color={DL_COLOR} bps={downBps} active={lanActive} />
          <FlowTrace
            x1={796}
            x2={826}
            y={212}
            color={UL_COLOR}
            bps={upBps}
            active={lanActive && uplinkActive}
            reverse
          />

          {/* Ethernet traces: RTL8221B PHY <-> RJ45 Router */}
          <FlowTrace x1={968} x2={1012} y={170} color={DL_COLOR} bps={downBps} active={lanActive} />
          <FlowTrace
            x1={968}
            x2={1012}
            y={212}
            color={UL_COLOR}
            bps={upBps}
            active={lanActive && uplinkActive}
            reverse
          />

          {/* 1. Left External: SC/APC Fibre */}
          {/* biome-ignore lint/a11y/useSemanticElements: SVG group acts as interactive link */}
          <g
            role="button"
            tabIndex={0}
            onClick={go("/switch/fibre")}
            onKeyDown={onActivate(go("/switch/fibre"))}
            className="cursor-pointer outline-none [&:focus-visible>rect:first-of-type]:stroke-[3] [&:hover>rect:first-of-type]:fill-[var(--color-base-200)]"
          >
            <title>{t("hardware.tipFibre")}</title>
            <rect
              x={12}
              y={134}
              width={96}
              height={116}
              rx={12}
              fill="var(--color-base-100)"
              stroke={TONE_STROKE[LIGHT_TONE[f.quality]]}
              strokeWidth={1.8}
            />
            <rect x={104} y={162} width={4} height={60} rx={2} fill={UL_COLOR} />
            <text x={24} y={156} className="fill-current text-[12px] font-semibold">
              {t("hardware.fibre")}
            </text>
            <text x={24} y={171} className="fill-current text-[10px] font-medium opacity-80">
              SC/APC · OLT
            </text>
            <text x={24} y={198} className="tabular fill-current text-[13px] font-semibold">
              {f.rxDbm != null ? dbmText(f.rxDbm, lang) : t("light.none")}
            </text>
            <text x={24} y={216} fill={DL_COLOR} className="fill-current text-[10px] opacity-85">
              1490 nm ↓
            </text>
            <text x={24} y={234} fill={UL_COLOR} className="fill-current text-[10px] opacity-85">
              1310 nm ↑
            </text>
          </g>

          {/* 2. Top Row: RAM · DDR */}
          {/* biome-ignore lint/a11y/useSemanticElements: SVG group acts as interactive link */}
          <g
            role="button"
            tabIndex={0}
            onClick={go("/system")}
            onKeyDown={onActivate(go("/system"))}
            className="cursor-pointer outline-none [&:focus-visible>rect:first-of-type]:stroke-[3] [&:hover>rect:first-of-type]:fill-[var(--color-base-200)]"
          >
            <title>{t("hardware.tipRam")}</title>
            <rect
              x={366}
              y={46}
              width={200}
              height={62}
              rx={10}
              fill="var(--color-base-100)"
              stroke={TONE_STROKE[memTone]}
              strokeWidth={1.5}
            />
            <text x={380} y={66} className="fill-current text-[12px] font-semibold">
              RAM · {memTotalMib} MB DDR
            </text>
            <text
              x={380}
              y={82}
              className="tabular fill-current text-[11px] font-medium opacity-85"
            >
              {memAvailMib != null ? `${memAvailMib} MiB ${t("hardware.available")}` : "–"}
            </text>
            <rect x={380} y={91} width={172} height={5} rx={2.5} fill="var(--color-base-300)" />
            <rect
              x={380}
              y={91}
              width={Math.max(4, Math.round(172 * (mem?.share ?? 0)))}
              height={5}
              rx={2.5}
              fill={TONE_STROKE[memTone]}
            />
          </g>

          {/* 3. Top Row: Flash · SPI NOR */}
          {/* biome-ignore lint/a11y/useSemanticElements: SVG group acts as interactive link */}
          <g
            role="button"
            tabIndex={0}
            onClick={go("/system/software")}
            onKeyDown={onActivate(go("/system/software"))}
            className="cursor-pointer outline-none [&:focus-visible>rect:first-of-type]:stroke-[3] [&:hover>rect:first-of-type]:fill-[var(--color-base-200)]"
          >
            <title>{t("hardware.tipFlash")}</title>
            <rect
              x={586}
              y={46}
              width={210}
              height={62}
              rx={10}
              fill="var(--color-base-100)"
              stroke="var(--color-info)"
              strokeWidth={1.5}
            />
            <text x={600} y={66} className="fill-current text-[12px] font-semibold">
              Flash · {totalFlashMib} MB SPI NOR
            </text>
            <text x={600} y={84} className="tabular fill-current text-[11px] opacity-80">
              {runningBankLabel}
              {versionText ? ` · ${versionText}` : ""}
            </text>
            <text x={600} y={99} className="fill-current text-[10px] font-medium opacity-80">
              {banks?.partitions?.length
                ? `${banks.partitions.length} MTD ${t("hardware.partitions")}`
                : "A/B dual-bank"}
            </text>
          </g>

          {/* 4. RTL8290C · BOSA Optics */}
          {/* biome-ignore lint/a11y/useSemanticElements: SVG group acts as interactive link */}
          <g
            role="button"
            tabIndex={0}
            onClick={go("/switch/fibre")}
            onKeyDown={onActivate(go("/switch/fibre"))}
            className="group cursor-pointer outline-none [&:focus-visible>rect:first-of-type]:stroke-[3] [&:hover>rect:first-of-type]:fill-[var(--color-base-200)]"
          >
            <title>{isSfp ? t("hardware.tipBosaSfp") : t("hardware.tipBosa")}</title>
            <rect
              x={154}
              y={126}
              width={180}
              height={154}
              rx={12}
              fill="var(--color-base-100)"
              stroke={TONE_STROKE[bosaTempTone]}
              strokeWidth={1.8}
            />
            <text x={168} y={148} className="fill-current text-[12.5px] font-semibold">
              {isSfp ? "GN25L95 · BOSA" : "RTL8290C · BOSA"}
            </text>
            <text x={168} y={163} className="fill-current text-[10px] font-medium opacity-80">
              {t("hardware.bosaSub")}
            </text>

            {/* Photodiode mini box */}
            <rect
              x={166}
              y={173}
              width={156}
              height={32}
              rx={7}
              className="group-hover:fill-[var(--color-base-300)]"
              fill="var(--color-base-200)"
              fillOpacity={0.85}
            />
            <circle cx={177} cy={189} r={3.5} fill={DL_COLOR} />
            <text x={186} y={186} className="fill-current text-[10px] font-medium opacity-80">
              RX · 1490 nm
            </text>
            <text x={186} y={199} className="tabular fill-current text-[11.5px] font-semibold">
              {f.rxDbm != null ? dbmText(f.rxDbm, lang) : "–"}
            </text>

            {/* Laser mini box */}
            <rect
              x={166}
              y={211}
              width={156}
              height={32}
              rx={7}
              className="group-hover:fill-[var(--color-base-300)]"
              fill="var(--color-base-200)"
              fillOpacity={0.85}
            />
            <circle cx={177} cy={227} r={3.5} fill={UL_COLOR} />
            <text x={186} y={224} className="fill-current text-[10px] font-medium opacity-80">
              TX · 1310 nm {biasMa != null ? `· ${decimal(biasMa, 1, lang)} mA` : ""}
            </text>
            <text x={186} y={237} className="tabular fill-current text-[11.5px] font-semibold">
              {f.txDbm != null ? dbmText(f.txDbm, lang) : "–"}
            </text>

            {/* BOSA temperature footer */}
            <text x={168} y={266} className="tabular fill-current text-[11px] opacity-80">
              {t("hardware.bosaTemp")}:{" "}
              <tspan className="font-semibold">
                {bosaTemp != null ? `${decimal(bosaTemp, 1, lang)} °C` : "–"}
              </tspan>
            </text>
          </g>

          {/* 5. RTL9601D · Realtek GPON SoC Package */}
          <g>
            <rect
              x={366}
              y={126}
              width={430}
              height={154}
              rx={12}
              fill="var(--color-base-100)"
              stroke="var(--color-primary)"
              strokeOpacity={0.65}
              strokeWidth={1.8}
            />
            <text x={380} y={147} className="fill-current text-[12.5px] font-semibold">
              RTL9601D · GPON SoC
            </text>
            <text
              x={782}
              y={147}
              textAnchor="end"
              className="tabular fill-current text-[11px] font-medium opacity-80"
            >
              SoC {dieTemp != null ? `${decimal(dieTemp, 0, lang)} °C` : "–"}
            </text>

            {/* 5a. GPON MAC (GTC) */}
            {/* biome-ignore lint/a11y/useSemanticElements: SVG group acts as interactive link */}
            <g
              role="button"
              tabIndex={0}
              onClick={go("/switch/fibre")}
              onKeyDown={onActivate(go("/switch/fibre"))}
              className="cursor-pointer outline-none [&:focus-visible>rect:first-of-type]:stroke-[2.5] [&:hover>rect:first-of-type]:fill-[var(--color-base-200)]"
            >
              <title>{t("hardware.tipGpon")}</title>
              <rect
                x={378}
                y={158}
                width={130}
                height={110}
                rx={9}
                fill="var(--color-base-200)"
                fillOpacity={0.75}
                stroke={TONE_STROKE[f.tone]}
                strokeWidth={1.4}
              />
              <text x={389} y={177} className="fill-current text-[11.5px] font-semibold">
                GPON MAC
              </text>
              <text x={389} y={191} className="fill-current text-[10px] font-medium opacity-80">
                2.49G ↓ · 1.24G ↑
              </text>
              <text x={389} y={214} className="tabular fill-current text-[12.5px] font-semibold">
                {f.state.toUpperCase()}
                {onuId != null ? ` · ID ${onuId}` : ""}
              </text>
              <text x={389} y={232} className="tabular fill-current text-[10.5px] opacity-75">
                {gemCount > 0 ? `${gemCount} GEMs` : t("hardware.noGems")}
              </text>
              <text
                x={389}
                y={248}
                className="tabular fill-current text-[10px] font-medium opacity-80"
              >
                {eqd != null ? `EqD ${integer(eqd, lang)}` : ""}
              </text>
            </g>

            {/* 5b. HW Switch / Packet Engine */}
            {/* biome-ignore lint/a11y/useSemanticElements: SVG group acts as interactive link */}
            <g
              role="button"
              tabIndex={0}
              onClick={go("/switch/vlans")}
              onKeyDown={onActivate(go("/switch/vlans"))}
              className="cursor-pointer outline-none [&:focus-visible>rect:first-of-type]:stroke-[2.5] [&:hover>rect:first-of-type]:fill-[var(--color-base-200)]"
            >
              <title>{t("hardware.tipSwitch")}</title>
              <rect
                x={518}
                y={158}
                width={134}
                height={110}
                rx={9}
                fill="var(--color-base-200)"
                fillOpacity={0.75}
                stroke={hwOffload ? TONE_STROKE.good : "var(--color-base-300)"}
                strokeWidth={1.4}
              />
              <text x={529} y={177} className="fill-current text-[11.5px] font-semibold">
                {t("hardware.switch")}
              </text>
              <text x={529} y={191} className="fill-current text-[10px] font-medium opacity-80">
                {hwOffload ? t("overview.inHardware") : "ASIC L2/VLAN"}
              </text>
              <text x={529} y={215} fill={DL_COLOR} className="tabular text-[11.5px] font-semibold">
                ↓ {bitrate(downBps, lang)}
              </text>
              <text x={529} y={235} fill={UL_COLOR} className="tabular text-[11.5px] font-semibold">
                ↑ {bitrate(upBps, lang)}
              </text>
              <text
                x={529}
                y={254}
                className="tabular fill-current text-[10px] font-medium opacity-80"
              >
                {rate ? `${integer(rate.cpuFrames, lang)} fps CPU` : ""}
              </text>
            </g>

            {/* 5c. Lexra LX5281 CPU */}
            {/* biome-ignore lint/a11y/useSemanticElements: SVG group acts as interactive link */}
            <g
              role="button"
              tabIndex={0}
              onClick={go("/system")}
              onKeyDown={onActivate(go("/system"))}
              className="cursor-pointer outline-none [&:focus-visible>rect:first-of-type]:stroke-[2.5] [&:hover>rect:first-of-type]:fill-[var(--color-base-200)]"
            >
              <title>{t("hardware.tipCpu")}</title>
              <rect
                x={662}
                y={158}
                width={122}
                height={110}
                rx={9}
                fill="var(--color-base-200)"
                fillOpacity={0.75}
                stroke={
                  TONE_STROKE[
                    dieTempTone === "bad" || dieTempTone === "warn" ? dieTempTone : cpuTone
                  ]
                }
                strokeWidth={1.4}
              />
              <text x={673} y={177} className="fill-current text-[11.5px] font-semibold">
                LX5281 CPU
              </text>
              <text x={673} y={191} className="fill-current text-[10px] font-medium opacity-80">
                MIPS · Linux 6.18
              </text>
              <text x={673} y={220} className="tabular fill-current text-[17px] font-bold">
                {cpuBusy != null ? percent(cpuBusy, lang) : "–"}
              </text>
              <rect x={673} y={234} width={100} height={5} rx={2.5} fill="var(--color-base-300)" />
              <rect
                x={673}
                y={234}
                width={Math.max(4, Math.round(100 * (cpuBusy ?? 0)))}
                height={5}
                rx={2.5}
                fill={TONE_STROKE[cpuTone]}
              />
              <text
                x={673}
                y={254}
                className="tabular fill-current text-[10px] font-medium opacity-80"
              >
                {t("hardware.cpuLoad")}
              </text>
            </g>
          </g>

          {/* 6. RTL8221B · 2.5GbE PHY */}
          {/* biome-ignore lint/a11y/useSemanticElements: SVG group acts as interactive link */}
          <g
            role="button"
            tabIndex={0}
            onClick={go("/switch/sfp")}
            onKeyDown={onActivate(go("/switch/sfp"))}
            className="cursor-pointer outline-none [&:focus-visible>rect:first-of-type]:stroke-[3] [&:hover>rect:first-of-type]:fill-[var(--color-base-200)]"
          >
            <title>{isSfp ? t("hardware.tipPhySfp") : t("hardware.tipPhy")}</title>
            <rect
              x={826}
              y={126}
              width={142}
              height={154}
              rx={12}
              fill="var(--color-base-100)"
              stroke={TONE_STROKE[lanActive ? "good" : "bad"]}
              strokeWidth={1.8}
            />
            {!isSfp && <rect x={964} y={162} width={4} height={60} rx={2} fill="#3b82f6" />}
            <text x={840} y={148} className="fill-current text-[12.5px] font-semibold">
              {isSfp ? "SFP SerDes" : "RTL8221B"}
            </text>
            <text x={840} y={163} className="fill-current text-[10px] font-medium opacity-80">
              {isSfp ? t("hardware.sfpHostLane") : "2.5GbE PHY"}
            </text>
            <text x={840} y={196} className="tabular fill-current text-[14px] font-bold">
              {linkSpeed(link.speedMbit, lang) ?? "–"}
            </text>
            <text x={840} y={214} className="fill-current text-[10.5px] opacity-75">
              {lane ?? "2500Base-X"}
            </text>
            <circle cx={845} cy={244} r={3.5} fill={TONE_STROKE[lanActive ? "good" : "bad"]} />
            <text x={854} y={248} className="fill-current text-[10.5px] opacity-80">
              {lanActive ? t("sfp.up") : t("sfp.down")}
            </text>
          </g>

          {/* Golden SFP edge contact fingers on the module right edge (SFP targets only) */}
          {isSfp && (
            <g className="select-none" aria-hidden="true">
              <rect
                x={976}
                y={156}
                width={20}
                height={72}
                rx={3}
                fill="var(--color-base-200)"
                stroke="var(--color-base-300)"
                strokeWidth={1}
              />
              {[0, 1, 2, 3, 4, 5].map((pin) => (
                <rect
                  key={pin}
                  x={978}
                  y={160 + pin * 11}
                  width={16}
                  height={7}
                  rx={1.5}
                  fill="#eab308"
                  stroke="#a16207"
                  strokeWidth={0.6}
                  opacity={lanActive ? 0.95 : 0.6}
                />
              ))}
              <text
                x={986}
                y={242}
                textAnchor="middle"
                className="fill-current text-[9px] font-medium opacity-75"
              >
                SFP edge
              </text>
            </g>
          )}

          {/* 7. Right External: Router / Host */}
          {/* biome-ignore lint/a11y/useSemanticElements: SVG group acts as interactive link */}
          <g
            role="button"
            tabIndex={0}
            onClick={go("/switch/sfp")}
            onKeyDown={onActivate(go("/switch/sfp"))}
            className="cursor-pointer outline-none [&:focus-visible>rect:first-of-type]:stroke-[3] [&:hover>rect:first-of-type]:fill-[var(--color-base-200)]"
          >
            <title>{isSfp ? t("hardware.tipRouterSfp") : t("hardware.tipRouter")}</title>
            <rect
              x={1012}
              y={134}
              width={96}
              height={116}
              rx={12}
              fill="var(--color-base-100)"
              stroke={TONE_STROKE[lanActive ? "good" : "neutral"]}
              strokeWidth={1.8}
            />
            <text x={1024} y={158} className="fill-current text-[12px] font-semibold">
              {t("hardware.router")}
            </text>
            <text x={1024} y={174} className="fill-current text-[10px] font-medium opacity-80">
              {isSfp ? "SFP Host" : "RJ45 LAN"}
            </text>
            <text x={1024} y={204} className="tabular fill-current text-[12px] font-semibold">
              {lanActive ? (linkSpeed(link.speedMbit, lang) ?? t("sfp.up")) : t("sfp.down")}
            </text>
            <text x={1024} y={224} className="tabular fill-current text-[9.5px] opacity-75">
              {s.up && s.address
                ? s.address
                : lanActive
                  ? t("hardware.connected")
                  : t("hardware.noLink")}
            </text>
          </g>

          {/* Legend Footer */}
          <g transform="translate(16, 322)">
            <circle cx={6} cy={-4} r={4} fill={DL_COLOR} />
            <text x={16} y={0} className="fill-current text-[11px] font-medium opacity-85">
              1490 nm · {t("hardware.legendDown")}
            </text>
            <circle cx={210} cy={-4} r={4} fill={UL_COLOR} />
            <text x={220} y={0} className="fill-current text-[11px] font-medium opacity-85">
              1310 nm · {t("hardware.legendUp")}
            </text>
            <text
              x={1088}
              y={0}
              textAnchor="end"
              className="fill-current text-[11px] font-medium opacity-80"
            >
              {t("hardware.clickHint")}
            </text>
          </g>
        </svg>
      </div>

      {/* Live OLT GEM Channels Grid (merged from Diagram.tsx) */}
      {channels.length > 0 && (
        <div className="border-t border-base-300/80 pt-3">
          <div className="mb-2 flex items-center justify-between text-xs text-base-content/70">
            <span className="font-medium">{t("diagram.gems", { n: channels.length })}</span>
            <Link to="/operator/channels" className="text-primary hover:underline">
              {t("nav.channels")} →
            </Link>
          </div>
          <div className="grid gap-2 sm:grid-cols-2 lg:grid-cols-4">
            {channels.map((v) => {
              const r = rate?.gems[v.gem.name];
              const accent = USE_ACCENT[v.gem.multicast ? "multicast" : v.use];
              const dir =
                v.gem.direction === "downstream" ? "↓" : v.gem.direction === "upstream" ? "↑" : "↕";
              return (
                <Link
                  key={v.gem.name}
                  to="/operator/channels"
                  className={`flex flex-col gap-0.5 rounded-lg border border-base-300/80 border-l-4 bg-base-200/50 px-3 py-2 text-xs transition-colors hover:border-primary/70 hover:bg-base-200 ${accent}`}
                >
                  <div className="flex items-center justify-between gap-1 font-medium">
                    <span className="tabular">
                      {v.gem.port_id} {dir} {gemText.use(v)}
                    </span>
                    {v.gem.tcont != null && (
                      <span className="rounded bg-base-300/70 px-1.5 py-0.5 text-[0.7143rem] font-medium text-base-content/75 tabular">
                        T{v.gem.tcont}
                      </span>
                    )}
                  </div>
                  <div className="flex items-center gap-3 tabular text-[0.7857rem] text-base-content/75">
                    <span style={{ color: r?.down ? DL_COLOR : undefined }}>
                      ↓ {bitrate(r?.down ?? 0, lang)}
                    </span>
                    {v.gem.direction !== "downstream" && (
                      <span style={{ color: r?.up ? UL_COLOR : undefined }}>
                        ↑ {bitrate(r?.up ?? 0, lang)}
                      </span>
                    )}
                  </div>
                </Link>
              );
            })}
          </div>
        </div>
      )}
    </div>
  );
}
