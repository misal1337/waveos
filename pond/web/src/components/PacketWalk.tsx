// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Allan & Contributors

import { ArrowRight, Cable, Cpu, Globe, Network, Search } from "lucide-react";
import { useState } from "react";
import { useSfpPvid } from "../api/config";
import type { Live } from "../api/types";
import { useI18n } from "../i18n";
import { traceVlan, type TraceOutcome } from "../lib/packetwalk";
import { fibre, gems, ipoes, sessions, type Tone } from "../lib/state";
import type { VlanPath } from "../lib/vlans";
import { Badge, Card } from "./ui";

const OUTCOME_TONE: Record<TraceOutcome, Tone> = {
  bridged: "good",
  wan: "info",
  lan: "good",
  management: "info",
  dropped: "bad",
};

export function PacketWalk({ paths, live }: { paths: VlanPath[]; live: Live | undefined }) {
  const { t } = useI18n();
  const [query, setQuery] = useState("untagged");
  const sfpPvid = useSfpPvid();
  const f = fibre(live);
  const gemCount = gems(live).length;
  const pvid = sfpPvid.data?.pvid ?? paths.find((p) => p.host === "pvid")?.vid ?? null;
  const isRouter =
    (live?.settings?.lans?.length ?? 0) > 0 || ipoes(live).length > 0 || sessions(live).length > 0;
  const hostPort = live?.ports?.find((p) => p.name === "eth0" || p.name === "sfp");
  const result = traceVlan(query, paths, live, pvid);

  const quickVids = paths.slice(0, 6).map((p) => String(p.vid));

  const nodeCls = (active: boolean, warn = false) =>
    `flex flex-col gap-1 rounded-box border p-3 transition-colors ${
      warn
        ? "border-error/50 bg-error/10"
        : active
          ? "border-primary/60 bg-primary/10"
          : "border-base-300 bg-base-200/30 opacity-75"
    }`;

  const hostActive = result ? result.hostTag !== "none" || result.outcome === "lan" : true;
  const swActive = result != null;
  const cpuActive = result
    ? result.outcome === "management" || result.outcome === "wan" || result.outcome === "lan"
    : isRouter;
  const fibreActive = result
    ? result.outcome === "bridged" ||
      result.outcome === "wan" ||
      (result.outcome === "lan" && result.fibreVid != null)
    : f.state === "o5";
  const dropped = result?.outcome === "dropped";

  return (
    <Card
      title={t("switch.walkTitle")}
      action={
        <Badge tone={isRouter ? "info" : "good"}>
          {t(isRouter ? "switch.walkModeRouter" : "switch.walkModeBridge")}
        </Badge>
      }
    >
      <p className="text-xs text-base-content/70">{t("switch.walkHint")}</p>

      <div className="flex flex-wrap items-center gap-2">
        <label className="input input-sm flex w-48 items-center gap-2">
          <Search className="size-3.5 text-base-content/60" />
          <input
            type="text"
            className="grow font-mono text-xs"
            value={query}
            placeholder={t("switch.walkPlaceholder")}
            onChange={(e) => setQuery(e.currentTarget.value)}
            aria-label={t("switch.walkTitle")}
          />
        </label>
        <div className="flex flex-wrap items-center gap-1">
          <button
            type="button"
            className={`btn btn-xs ${query.trim().toLowerCase() === "untagged" ? "btn-primary" : "btn-ghost"}`}
            onClick={() => setQuery("untagged")}
          >
            {t("switch.walkUntagged")}
          </button>
          {quickVids.map((v) => (
            <button
              key={v}
              type="button"
              className={`btn btn-xs font-mono ${query.trim() === v ? "btn-primary" : "btn-ghost"}`}
              onClick={() => setQuery(v)}
            >
              VLAN {v}
            </button>
          ))}
        </div>
      </div>

      <div className="grid items-center gap-2 lg:grid-cols-[1fr_auto_1fr_auto_1fr_auto_1fr]">
        <div className={nodeCls(hostActive, dropped && result?.hostTag !== "none")}>
          <div className="flex items-center justify-between gap-1 text-xs font-semibold">
            <span className="flex items-center gap-1.5">
              <Cable className="size-3.5 text-primary" />
              {t("switch.walkNodeHost")}
            </span>
            <Badge tone={hostPort?.carrier ? "good" : "neutral"}>
              {hostPort?.speed_mbit ? `${hostPort.speed_mbit}M` : hostPort?.carrier ? "UP" : "DOWN"}
            </Badge>
          </div>
          <span className="font-mono text-[0.7857rem] text-base-content/70">
            {result
              ? result.hostTag === "untagged"
                ? t("switch.walkTagUntagged")
                : result.hostTag === "tagged"
                  ? `VLAN ${result.hostVid} (${t("switch.mTagged")})`
                  : "–"
              : "eth0"}
          </span>
        </div>

        <ArrowRight className="mx-auto hidden size-4 text-base-content/40 lg:block" aria-hidden />

        <div className={nodeCls(swActive, dropped)}>
          <div className="flex items-center justify-between gap-1 text-xs font-semibold">
            <span className="flex items-center gap-1.5">
              <Network className="size-3.5 text-primary" />
              {t("switch.walkNodeSwitch")}
            </span>
            {pvid != null && <span className="font-mono text-[0.7857rem] text-base-content/70">PVID {pvid}</span>}
          </div>
          <span className="font-mono text-[0.7857rem] text-base-content/70">
            {result?.hostVid != null && result?.fibreVid != null && result.hostVid !== result.fibreVid
              ? `VLAN ${result.hostVid} → ${result.fibreVid}`
              : result
                ? result.detail
                : `${paths.length} VLANs`}
          </span>
        </div>

        <ArrowRight className="mx-auto hidden size-4 text-base-content/40 lg:block" aria-hidden />

        <div className={nodeCls(cpuActive)}>
          <div className="flex items-center justify-between gap-1 text-xs font-semibold">
            <span className="flex items-center gap-1.5">
              <Cpu className="size-3.5 text-primary" />
              {t("switch.walkNodeOnu")}
            </span>
          </div>
          <span className="font-mono text-[0.7857rem] text-base-content/70">
            {result?.outcome === "management"
              ? "mgmt (Web/SSH)"
              : result?.outcome === "lan"
                ? `NAT · ${result.lanAddr ?? "eth0"}`
                : result?.outcome === "wan"
                  ? result.wanDev ?? "WAN"
                  : result?.outcome === "bridged"
                    ? t("switch.walkBypass")
                    : "–"}
          </span>
        </div>

        <ArrowRight className="mx-auto hidden size-4 text-base-content/40 lg:block" aria-hidden />

        <div className={nodeCls(fibreActive)}>
          <div className="flex items-center justify-between gap-1 text-xs font-semibold">
            <span className="flex items-center gap-1.5">
              <Globe className="size-3.5 text-primary" />
              {t("switch.walkNodeFibre")}
            </span>
            <Badge tone={f.tone}>{t(`state.${f.stateKey}`)}</Badge>
          </div>
          <span className="font-mono text-[0.7857rem] text-base-content/70">
            {result?.fibreVid != null
              ? `VLAN ${result.fibreVid} · ${result.gems.length ? `GEM ${result.gems.join(",")}` : `${gemCount} GEM`}`
              : `${gemCount} GEM`}
          </span>
        </div>
      </div>

      {result && (
        <div className="flex flex-wrap items-center gap-2 rounded-box border border-base-300 bg-base-200/40 px-3 py-2 text-xs">
          <Badge tone={OUTCOME_TONE[result.outcome]}>
            {t(`switch.walkOutcome_${result.outcome}` as any)}
          </Badge>
          <span className="text-base-content/80">
            {result.outcome === "bridged" &&
              t("switch.walkDescBridged", {
                host: result.hostVid ?? "–",
                fibre: result.fibreVid ?? result.hostVid ?? "–",
              })}
            {result.outcome === "management" &&
              t("switch.walkDescMgmt", { vid: result.hostVid ?? "–" })}
            {result.outcome === "lan" &&
              t("switch.walkDescLan", {
                lan: result.lanAddr ?? "eth0",
                wan: result.wanDev ?? (result.fibreVid != null ? `VLAN ${result.fibreVid}` : "WAN"),
              })}
            {result.outcome === "wan" &&
              t("switch.walkDescWan", {
                dev: result.wanDev ?? `VLAN ${result.fibreVid ?? result.hostVid ?? "–"}`,
              })}
            {result.outcome === "dropped" && t("switch.walkDescDropped", { q: result.query })}
          </span>
        </div>
      )}
    </Card>
  );
}
