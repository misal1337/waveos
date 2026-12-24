// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>

/* The first page: is it working, what the hardware is doing, how the traffic flows. */

import { useQuery } from "@tanstack/react-query";
import { Link } from "@tanstack/react-router";
import { Activity, ChevronRight, Cpu, EthernetPort, Globe } from "lucide-react";
import { type ReactNode, useMemo } from "react";
import { banksQuery, useFirmware, useOmci } from "../api/config";
import { useLive, useTraffic } from "../api/live";
import { BridgePicture } from "../components/BridgePicture";
import { HardwareCutaway } from "../components/HardwareCutaway";
import { ArcGauge, FlashMap, OpticalRangeBar, SharedFiberBar } from "../components/OverviewGauges";
import { StatusPanel } from "../components/StatusPanel";
import { Badge, Card, Figure } from "../components/ui";
import { useI18n } from "../i18n";
import { dbmText, decimal, duration, integer, percent } from "../lib/format";
import { oltName } from "../lib/oltName";
import { Mib, unit } from "../lib/omci";
import {
  fibre,
  hostLink,
  LIGHT_TONE,
  laneMode,
  linkSpeed,
  memory,
  session,
  type Tone,
  thermal,
} from "../lib/state";
import { conns, KINDS } from "./internet/conns";

function Tile({
  to,
  icon,
  title,
  badge,
  children,
}: {
  to: string;
  icon: ReactNode;
  title: string;
  badge?: ReactNode;
  children: ReactNode;
}) {
  return (
    <Link
      to={to}
      className="card group border border-base-300 bg-base-100 transition-colors hover:border-primary focus-visible:outline-2 focus-visible:outline-primary"
    >
      <div className="card-body gap-1.5 p-4">
        <div className="flex items-center gap-2 text-sm font-medium text-base-content/70">
          {icon}
          <span className="flex-1">{title}</span>
          {badge}
          <ChevronRight className="size-4 opacity-0 transition-opacity group-hover:opacity-60" />
        </div>
        {children}
      </div>
    </Link>
  );
}

/** A thin bar for a share, with its words on one line; @text replaces the share's percentage. */
function Bar({
  label,
  share,
  tone,
  text,
}: {
  label: string;
  share: number | null;
  tone: Tone;
  text?: string;
}) {
  const { lang } = useI18n();
  const cls = {
    good: "bg-success",
    warn: "bg-warning",
    bad: "bg-error",
    info: "bg-info",
    neutral: "bg-base-content/40",
  }[tone];
  return (
    <div className="grid grid-cols-[3.5rem_minmax(0,1fr)_3rem] items-center gap-2 text-xs">
      <span className="text-base-content/70">{label}</span>
      <span className="h-1.5 overflow-hidden rounded-full bg-base-300">
        <span
          className={`block h-full rounded-full transition-[width] duration-700 ${cls}`}
          style={{ width: `${Math.round((share ?? 0) * 100)}%` }}
        />
      </span>
      <span className="tabular text-right">
        {share == null ? "–" : (text ?? percent(share, lang))}
      </span>
    </div>
  );
}

const KIND_WORD = {
  pppoe: "internet.tabPppoe",
  static: "internet.tabStatic",
  dhcp: "internet.tabDhcp",
} as const;

const shareTone = (v: number | null): Tone =>
  v == null ? "neutral" : v > 0.85 ? "bad" : v > 0.65 ? "warn" : "info";

export function Overview() {
  const { t, lang } = useI18n();
  const { data: live } = useLive();
  const { data: firmware } = useFirmware();
  const { data: banks } = useQuery(banksQuery);
  const traffic = useTraffic();
  const now = traffic.at(-1);
  const omci = useOmci().data;
  const olt = useMemo(() => (omci ? unit(new Mib(omci)).olt : null), [omci]);

  const f = fibre(live);
  const s = session(live);
  /* How the ONU connects itself, when it is no bridge: each kind of its connections once. */
  const modes = KINDS.filter((k) => conns(live).some((c) => c.kind === k))
    .map((k) => t(KIND_WORD[k]))
    .join(", ");
  const link = hostLink(live);
  const mem = memory(live);
  const th = thermal(live);
  const lane = laneMode(live);

  const hardware = now && now.wanDown + now.wanUp > 20e6 && now.cpuFrames < 200;
  const netTone: Tone = s.configured ? (s.up ? "good" : "warn") : f.connected ? "info" : "bad";

  const bosaC = f.temperature;
  const bosaTone: Tone =
    bosaC == null ? "neutral" : bosaC >= 85 ? "bad" : bosaC >= 78 ? "warn" : "good";
  const dieC = th?.dieC ?? null;
  const dieTone: Tone = th?.tone ?? "neutral";
  const memAvailMib = live?.memory?.available_kb != null ? live.memory.available_kb / 1024 : null;
  const memTotalMib = live?.memory?.total_kb != null ? live.memory.total_kb / 1024 : 64;
  const memFreeShare = memAvailMib != null && memTotalMib > 0 ? memAvailMib / memTotalMib : null;

  return (
    <div className="flex flex-1 max-lg:flex-col">
      <h1 className="sr-only">{t("overview.title")}</h1>
      <div className="shrink-0 border-base-300 bg-base-100 max-lg:border-b lg:w-80 lg:border-r">
        <StatusPanel />
      </div>
      <div className="min-w-0 flex-1 p-4 sm:p-6">
        {/*
         * Scrollable multi-section overview: KPI tiles, interactive Wave Fiber
         * hardware cutaway, traffic path & GEM channels, and
         * Under-the-Hood gauges + 16 MB SPI NOR flash map.
         */}
        <div className="grid gap-4 pb-6">
          <div className="grid gap-3 sm:grid-cols-2 xl:grid-cols-4">
            <Tile
              to="/switch/fibre"
              icon={<Activity className="size-4" />}
              title={t("overview.fibre")}
              badge={<Badge tone={f.tone}>{t(`state.${f.stateKey}`)}</Badge>}
            >
              <Figure
                value={dbmText(f.rxDbm, lang).replace(" dBm", "")}
                unit="dBm"
                tone={LIGHT_TONE[f.quality]}
                caption={
                  f.txDbm != null
                    ? `${t("overview.received")} · TX ${dbmText(f.txDbm, lang)}`
                    : `${t("overview.received")} · ${t(`light.${f.quality}`)}`
                }
              />
              <OpticalRangeBar rxDbm={f.rxDbm} quality={f.quality} />
              {omci && f.connected && (
                <div className="mt-1 flex min-w-0 gap-2 text-xs">
                  <span className="shrink-0 text-base-content/70">{t("overview.olt")}</span>
                  <span className="truncate font-medium" title={olt?.version ?? undefined}>
                    {oltName(olt) ?? t("overview.oltSilent")}
                  </span>
                </div>
              )}
            </Tile>

            <Tile
              to="/internet/wan"
              icon={<Globe className="size-4" />}
              title={t("overview.internet")}
              badge={
                <Badge tone={netTone}>
                  {s.configured
                    ? s.up
                      ? t("internet.up")
                      : t("internet.down")
                    : t(f.connected ? "overview.bridge" : "internet.off")}
                </Badge>
              }
            >
              {s.configured ? (
                <dl className="grid grid-cols-[2.75rem_minmax(0,1fr)] items-baseline gap-x-2 gap-y-0.5">
                  <dt className="text-xs text-base-content/70">{t("overview.mode")}</dt>
                  <dd className="text-lg font-semibold">{modes}</dd>
                  <dt className="text-xs text-base-content/70">IPv4</dt>
                  <dd className="tabular truncate text-lg font-semibold" title={s.address ?? ""}>
                    {s.address ?? "–"}
                  </dd>
                  <dt className="text-xs text-base-content/70">IPv6</dt>
                  <dd className="tabular truncate text-sm font-semibold" title={s.prefix ?? ""}>
                    {s.prefix ?? "–"}
                  </dd>
                  <dd className="col-span-2 text-xs text-base-content/70">
                    {t(s.routed ? "internet.staysRouter" : "overview.handedTo")}
                  </dd>
                </dl>
              ) : (
                <BridgePicture />
              )}
            </Tile>

            <Tile
              to="/switch/sfp"
              icon={<EthernetPort className="size-4" />}
              title={t("overview.sfp")}
              badge={
                <Badge tone={link.up ? "good" : "bad"}>
                  {link.up ? t("sfp.up") : t("sfp.down")}
                </Badge>
              }
            >
              <Figure
                value={linkSpeed(link.speedMbit, lang) ?? "–"}
                caption={lane ? `${t("overview.linkSpeed")} · ${lane}` : t("overview.linkSpeed")}
              />
            </Tile>

            <Tile to="/system" icon={<Cpu className="size-4" />} title={t("overview.device")}>
              <Figure
                value={live ? duration(live.uptime.up_s, lang) : "–"}
                caption={t("overview.uptime")}
              />
              <div className="mt-1 grid gap-1">
                <Bar
                  label={t("overview.cpu")}
                  share={now?.cpuBusy ?? null}
                  tone={shareTone(now?.cpuBusy ?? null)}
                />
                <Bar
                  label={t("overview.ram")}
                  share={mem?.share ?? null}
                  tone={shareTone(mem?.share ?? null)}
                />
                {th && (
                  <Bar
                    label={t("overview.temp")}
                    share={th.share}
                    tone={th.tone}
                    text={th.dieC != null ? `${decimal(th.dieC, 0, lang)} °C` : undefined}
                  />
                )}
              </div>
            </Tile>
          </div>

          <Card
            title={t("hardware.title")}
            action={<span className="text-xs text-base-content/70">{t("hardware.subtitle")}</span>}
          >
            <HardwareCutaway live={live} rate={now} firmware={firmware} banks={banks} />
          </Card>

          <Card
            title={t("overview.traffic")}
            action={
              now &&
              (hardware ? (
                <span className="flex items-center gap-2">
                  <span className="hidden text-xs text-base-content/70 sm:inline">
                    {t("overview.inHardwareHint", { frames: integer(now.cpuFrames, lang) })}
                  </span>
                  <Badge tone="good">{t("overview.inHardware")}</Badge>
                </span>
              ) : (
                <span className="text-xs text-base-content/70">
                  {t("overview.viaCpu", { frames: integer(now.cpuFrames, lang) })}
                </span>
              ))
            }
          >
            <SharedFiberBar rate={now} />
          </Card>

          <Card
            title={t("hardware.underHood")}
            action={
              <span className="text-xs text-base-content/70">{t("hardware.underHoodHint")}</span>
            }
          >
            <div className="space-y-5">
              <div className="grid grid-cols-2 gap-3 lg:grid-cols-4">
                <ArcGauge
                  label={t("hardware.gaugeCpu")}
                  valueText={now?.cpuBusy != null ? decimal(now.cpuBusy * 100, 1, lang) : "–"}
                  unit="%"
                  sublabel="Lexra LX5281"
                  share={now?.cpuBusy ?? null}
                  tone={shareTone(now?.cpuBusy ?? null)}
                  minLabel="0%"
                  maxLabel="100%"
                />
                <ArcGauge
                  label={t("hardware.gaugeSocTemp")}
                  valueText={dieC != null ? decimal(dieC, 0, lang) : "–"}
                  unit="°C"
                  sublabel="RTL9601D"
                  share={dieC != null ? Math.min(1, dieC / 110) : null}
                  tone={dieTone}
                  minLabel="0 °C"
                  maxLabel="110 °C"
                />
                <ArcGauge
                  label={t("hardware.gaugeBosaTemp")}
                  valueText={bosaC != null ? decimal(bosaC, 1, lang) : "–"}
                  unit="°C"
                  sublabel="RTL8290C"
                  share={bosaC != null ? Math.min(1, bosaC / 100) : null}
                  tone={bosaTone}
                  minLabel="0 °C"
                  maxLabel="100 °C"
                />
                <ArcGauge
                  label={t("hardware.gaugeRam")}
                  valueText={memAvailMib != null ? decimal(memAvailMib, 1, lang) : "–"}
                  unit="MiB"
                  sublabel={t("hardware.available")}
                  share={memFreeShare}
                  tone={
                    memFreeShare == null
                      ? "neutral"
                      : memFreeShare < 0.15
                        ? "bad"
                        : memFreeShare < 0.3
                          ? "warn"
                          : "good"
                  }
                  minLabel="0"
                  maxLabel={`${Math.round(memTotalMib)} MiB`}
                />
              </div>

              <FlashMap banks={banks} firmware={firmware} />
            </div>
          </Card>
        </div>
      </div>
    </div>
  );
}
