// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>

/*
 * The SFP port, towards the host: the lane, its mode and the traffic on it.
 * A new lane mode can cut the panel off, as the panel comes over this very
 * port, so it is kept only when it is confirmed from the panel within a
 * minute, else the stick goes back to the old one.
 */

import { Check, CircleAlert, RotateCcw, Undo2 } from "lucide-react";
import { useState } from "react";
import { useHwOpt, useHwOptSet, useLaneChange, useSfpLane } from "../api/config";
import { useLive, useTraffic } from "../api/live";
import type { LaneMode } from "../api/types";
import { SaveState, useChangeState } from "../components/Field";
import { Page } from "../components/Page";
import { QueryNote } from "../components/Read";
import { HistoryNote, TrafficChart } from "../components/TrafficChart";
import { Badge, Card, Figure, Stat } from "../components/ui";
import { type Key, useI18n } from "../i18n";
import { useCountdown } from "../lib/countdown";
import { bitrate, integer } from "../lib/format";
import { hostLink, laneMode, linkSpeed, port } from "../lib/state";
import { MgmtCard } from "./system/Mgmt";

/*
 * The lane's modes: the stick's own search, and the four it keeps to, each
 * speed with in-band negotiation and without, named by their speed with
 * their standard's name and the negotiation under it. Each was tested with a
 * host in the same mode.
 */
const MODES: {
  id: LaneMode;
  label: Key;
  hint: Key;
  standard?: string;
  an?: boolean;
}[] = [
  { id: "auto", label: "sfp.modeAuto", hint: "sfp.modeAutoHint" },
  {
    id: "2500basex",
    label: "sfp.mode2500",
    hint: "sfp.mode2500Hint",
    standard: "2500BASE-X",
    an: false,
  },
  {
    id: "hsgmii",
    label: "sfp.mode2500",
    hint: "sfp.modeHsgmiiHint",
    standard: "HiSGMII",
    an: false,
  },
  {
    id: "2500basex-an",
    label: "sfp.mode2500",
    hint: "sfp.mode2500anHint",
    standard: "2500BASE-X",
    an: true,
  },
  {
    id: "1000basex",
    label: "sfp.mode1000",
    hint: "sfp.mode1000Hint",
    standard: "1000BASE-X",
    an: false,
  },
  {
    id: "1000basex-an",
    label: "sfp.mode1000",
    hint: "sfp.mode1000anHint",
    standard: "1000BASE-X",
    an: true,
  },
  {
    id: "sgmii",
    label: "sfp.mode1000",
    hint: "sfp.modeSgmiiHint",
    standard: "SGMII",
    an: true,
  },
];

function LaneCard() {
  const { t, lang } = useI18n();
  const hw = useHwOpt();
  const setHw = useHwOptSet();
  const pauseOn = hw.data?.sfp_pause ?? true;
  /* A mode's whole name: its speed, and with negotiation or without. */
  const modeName = (m: (typeof MODES)[number] | undefined) =>
    !m || m.an == null
      ? t(m?.label ?? "sfp.modeAuto")
      : `${t(m.label)} ${t(m.an ? "sfp.withAn" : "sfp.withoutAn")}`;
  const { data: live, dataUpdatedAt } = useLive();
  const lane = useSfpLane();
  const change = useLaneChange();
  const state = useChangeState(change);
  const link = hostLink(live);
  const sfp = port(live, "sfp");
  const l = lane.data;
  const [pick, setPick] = useState<LaneMode | null>(null);
  const left = useCountdown(l?.trial?.until_s, live?.uptime.up_s, dataUpdatedAt);
  const chosen = pick ?? l?.choice ?? "auto";
  const active = l?.active ?? laneMode(live)?.toLowerCase().replace("base-x", "basex") ?? null;
  const activeMode = MODES.find((m) => m.id === active);

  const apply = () => {
    if (!window.confirm(t("sfp.modeConfirm"))) return;
    change.mutate({ MODE: chosen }, { onSuccess: () => setPick(null) });
  };

  return (
    <Card
      title={t("sfp.link")}
      action={
        <Badge tone={link.up ? "good" : "bad"}>{link.up ? t("sfp.up") : t("sfp.down")}</Badge>
      }
    >
      <div className="grid grid-cols-2 gap-3 sm:grid-cols-4">
        <Figure value={linkSpeed(link.speedMbit, lang) ?? "–"} caption={t("sfp.speed")} />
        <Stat
          label={t("sfp.modeNow")}
          value={activeMode ? t(activeMode.label) : (laneMode(live) ?? "–")}
          sub={
            l?.choice === "auto"
              ? t("sfp.foundByAuto")
              : activeMode?.an != null
                ? t(activeMode.an ? "sfp.withAn" : "sfp.withoutAn")
                : undefined
          }
        />
        <Stat label={t("sfp.mtu")} value={sfp?.mtu ?? "–"} />
        <Stat
          label={t("sfp.stickMac")}
          value={<span className="font-mono text-sm">{sfp?.mac ?? "–"}</span>}
        />
      </div>

      {l?.trial ? (
        <div
          role="alert"
          className="alert alert-warning alert-soft grid-flow-row gap-2 text-base-content sm:grid-flow-col"
        >
          <span className="flex items-start gap-2 text-sm">
            <CircleAlert className="mt-0.5 size-4 shrink-0 text-warning" aria-hidden />
            {t("sfp.trial", {
              mode: modeName(MODES.find((m) => m.id === l.trial?.mode)),
              left: left ?? "…",
            })}
          </span>
          <span className="flex flex-wrap items-center gap-2">
            <button
              type="button"
              className="btn btn-sm btn-primary"
              disabled={change.isPending}
              onClick={() => change.mutate({ KEEP: "1" })}
            >
              <Check className="size-4" />
              {t("sfp.keep")}
            </button>
            <button
              type="button"
              className="btn btn-sm"
              disabled={change.isPending}
              onClick={() => change.mutate({ REVERT: "1" })}
            >
              <Undo2 className="size-4" />
              {t("sfp.revert")}
            </button>
            <SaveState {...state} />
          </span>
        </div>
      ) : (
        <>
          {/* The search across, then a row for each speed: without negotiation, with it. */}
          <div className="grid gap-2 sm:grid-cols-2">
            {MODES.map((m) => (
              <label
                key={m.id}
                title={m.id === "auto" ? undefined : t(m.hint)}
                className={`flex cursor-pointer items-center gap-2 rounded-box border px-3 py-2 ${m.id === "auto" ? "sm:col-span-2" : ""} ${chosen === m.id ? "border-primary bg-primary/5" : "border-base-300"}`}
              >
                <input
                  type="radio"
                  name="lane"
                  className="radio radio-sm radio-primary"
                  checked={chosen === m.id}
                  disabled={!l}
                  onChange={() => setPick(m.id)}
                />
                <span className="grid min-w-0 flex-1 leading-tight">
                  <span className="text-sm font-medium">{t(m.label)}</span>
                  {m.standard ? (
                    <span className="text-xs whitespace-nowrap text-base-content/70">
                      {m.standard} · {t(m.an ? "sfp.withAn" : "sfp.withoutAn")}
                    </span>
                  ) : (
                    <span className="text-xs text-base-content/70">{t(m.hint)}</span>
                  )}
                </span>
                {m.id === active && <Badge tone="good">{t("sfp.modeActive")}</Badge>}
              </label>
            ))}
          </div>
          <div className="flex flex-wrap items-center gap-3">
            <button
              type="button"
              className="btn btn-primary btn-sm"
              disabled={!l || chosen === l.choice || change.isPending}
              onClick={apply}
            >
              <RotateCcw className="size-4" />
              {t("sfp.modeTry")}
            </button>
            <SaveState {...state} />
            <QueryNote reads={lane} missing={t("sfp.modeUnavailable")} />
            <span className="min-w-0 flex-1 basis-64 text-xs text-base-content/70">
              {t("sfp.modeSafety")}
            </span>
          </div>
          <div className="mt-4 border-t border-base-300 pt-4">
            <label className="flex cursor-pointer items-start gap-3">
              <input
                type="checkbox"
                className="toggle toggle-primary toggle-sm mt-0.5"
                checked={pauseOn}
                disabled={hw.isLoading || setHw.isPending}
                onChange={(e) => setHw.mutate({ key: "SFP_PAUSE", on: e.currentTarget.checked })}
              />
              <span className="grid gap-1">
                <span className="text-sm font-medium">{t("sfp.pauseLabel")}</span>
                <span className="text-xs text-base-content/70">{t("sfp.pauseHint")}</span>
                {setHw.isError && (
                  <span className="text-xs text-error">
                    {setHw.error instanceof Error ? setHw.error.message : String(setHw.error)}
                  </span>
                )}
              </span>
            </label>
          </div>
        </>
      )}
    </Card>
  );
}

function PortCounters() {
  const { t, lang } = useI18n();
  const { data: live } = useLive();
  const c = live?.port_counters?.sfp;
  /* Every counter is a number (pond/openapi.json); Orval types the ones it does not name as unknown. */
  const n = (k: string) => integer(c?.[k] as number | undefined, lang);
  return (
    <div className="grid content-start grid-cols-2 gap-3 lg:grid-cols-1">
      <Stat
        label={t("sfp.crcErrors")}
        value={n("rx_crc_errors")}
        tone={c?.rx_crc_errors ? "warn" : undefined}
      />
      <Stat label={t("sfp.drops")} value={n("rx_drops")} />
      <Stat label={t("sfp.pauseIn")} value={n("rx_pause")} />
      <Stat label={t("sfp.pauseOut")} value={n("tx_pause")} />
    </div>
  );
}

export function SfpPage() {
  const { t, lang } = useI18n();
  const traffic = useTraffic();
  const now = traffic.at(-1);

  return (
    <Page title={t("sfp.title")}>
      <div className="grid min-h-0 flex-1 gap-4 lg:grid-rows-[auto_minmax(min-content,1fr)]">
        <div className="grid content-start gap-4 xl:grid-cols-[minmax(0,3fr)_minmax(0,2fr)]">
          <div className="grid content-start">
            <LaneCard />
          </div>
          <div className="grid content-start">
            <MgmtCard part="address" />
          </div>
        </div>
        <Card title={t("sfp.traffic")} action={<HistoryNote />}>
          <div className="grid min-h-0 flex-1 gap-4 sm:grid-cols-[10rem_minmax(0,1fr)] lg:grid-cols-[10rem_minmax(0,1fr)_12rem]">
            <div className="grid content-start grid-cols-2 gap-3 sm:grid-cols-1">
              <Figure value={bitrate(now?.lanDown, lang)} caption={`↓ ${t("sfp.toHost")}`} />
              <Figure value={bitrate(now?.lanUp, lang)} caption={`↑ ${t("sfp.fromHost")}`} />
            </div>
            <TrafficChart data={traffic} down={(r) => r.lanDown} up={(r) => r.lanUp} fill />
            <PortCounters />
          </div>
        </Card>
      </div>
    </Page>
  );
}
