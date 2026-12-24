// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The panel beside the overview: the ONU itself with its state, how it is
 * connected (as a bridge, or by its own connection), and the provider.
 */

import { Link } from "@tanstack/react-router";
import { ArrowDown, ArrowUp, Globe } from "lucide-react";
import { type ReactNode, useState } from "react";
import { useMgmt } from "../api/config";
import { useLive, useTraffic } from "../api/live";
import { useI18n } from "../i18n";
import { deviceName } from "../lib/deviceName";
import { bitrate, bytes, dbmText, decimal, duration, percent } from "../lib/format";
import { type Isp, logoOf, useIsp } from "../lib/isp";
import { madeOf } from "../lib/kernel";
import { fibre, hostLink, LIGHT_TONE, linkSpeed, memory, session, thermal } from "../lib/state";
import { conns } from "../pages/internet/conns";
import { DeviceLights } from "./DeviceLights";
import { Dot } from "./ui";

function Line({
  name,
  below,
  children,
}: {
  name: ReactNode;
  /** Said by a card right below on a phone, which leaves it out here. */
  below?: boolean;
  children: ReactNode;
}) {
  return (
    <div className={`flex items-baseline justify-between gap-3 ${below ? "max-sm:hidden" : ""}`}>
      <dt className="shrink-0 text-base-content/60">{name}</dt>
      <dd className="tabular min-w-0 truncate text-right font-medium">{children}</dd>
    </div>
  );
}

const KIND = { pppoe: "PPPoE", static: "internet.tabStatic", dhcp: "DHCP" } as const;

/** Both ways of the traffic, up in blue and down in green. */
export function UpDown({ up, down }: { up?: number; down?: number }) {
  const { lang } = useI18n();
  return (
    <span className="tabular inline-flex items-center gap-2 whitespace-nowrap">
      <span className="inline-flex items-center text-up">
        <ArrowUp className="size-3" />
        {bitrate(up, lang)}
      </span>
      <span className="inline-flex items-center text-down">
        <ArrowDown className="size-3" />
        {bitrate(down, lang)}
      </span>
    </span>
  );
}

/* The provider's logo, or a globe while there is none. */
function Logo({ isp, className }: { isp: Isp | null; className: string }) {
  const [bad, setBad] = useState(0);
  return isp && bad !== isp.asn ? (
    <img
      src={logoOf(isp)}
      alt=""
      referrerPolicy="no-referrer"
      className={`soft-in rounded-md ${className}`}
      onError={() => setBad(isp.asn)}
    />
  ) : (
    <Globe className={`text-base-content/60 ${className}`} />
  );
}

export function StatusPanel() {
  const { t, lang } = useI18n();
  const { data: live } = useLive();
  const now = useTraffic().at(-1);
  const mgmt = useMgmt().data;
  const f = fibre(live);
  const s = session(live);
  /* A bridge has no line of its own: the browser's may be another. */
  const isp = useIsp(s.up);
  const link = hostLink(live);
  const mem = memory(live);
  const th = thermal(live);
  const kinds = [...new Set(conns(live).map((c) => c.kind))].map((k) =>
    k === "static" ? t(KIND.static) : KIND[k],
  );
  const cpu = now?.cpuBusy;
  const made = madeOf(live?.kernel);

  return (
    <aside className="grid grid-cols-[minmax(0,1fr)] content-start gap-4 p-5 text-xs sm:max-lg:mx-auto sm:max-lg:max-w-3xl sm:max-lg:grid-cols-2 sm:max-lg:gap-10">
      <div className="grid content-start gap-4">
        <div className="grid gap-4 max-sm:flex max-sm:items-center">
          <Link to="/switch/fibre" className="group mx-auto block max-sm:mx-0">
            <DeviceLights className="size-36 max-sm:size-20 transition-transform duration-300 group-hover:scale-105" />
          </Link>
          <div className="-mt-2 grid gap-0.5 text-center max-sm:mt-0 max-sm:text-left">
            <p className="truncate text-sm font-semibold">
              {deviceName(live?.hostname || "wave-fiber-onu")}
            </p>
            <p className="text-base-content/60">
              {live ? t("overview.upFor", { time: duration(live.uptime.up_s, lang) }) : "–"}
            </p>
          </div>
        </div>
        <div className="flex justify-around gap-2 rounded-lg bg-base-300/60 px-3 py-2">
          <span className="flex items-center gap-1.5">
            <Dot tone={f.tone} />
            {t("nav.fibre")}
          </span>
          <span className="flex items-center gap-1.5">
            <Dot tone={link.up ? "good" : "bad"} />
            LAN {linkSpeed(link.speedMbit, lang) ?? ""}
          </span>
        </div>
        <Link
          to="/internet/wan"
          className="grid grid-cols-2 rounded-lg border border-base-300 bg-base-200 text-center text-sm transition-colors hover:border-primary"
        >
          <span className="rounded-lg bg-base-300/60 py-1.5 font-medium">WAN1</span>
          <span className="py-1.5 text-base-content/70">
            {s.configured ? kinds.join(", ") : t("overview.bridge")}
          </span>
        </Link>
      </div>
      <div className="grid content-start gap-4">
        <dl className="grid gap-2">
          {s.configured ? (
            <>
              <Line name="WAN IP">
                <span key={s.address} className="soft-in">
                  {s.address ?? "–"}
                </span>
              </Line>
              {s.prefix && <Line name="IPv6">{s.prefix}</Line>}
            </>
          ) : (
            <Line name="LAN IP">
              <span key={mgmt?.address} className="soft-in">
                {mgmt?.address?.split("/")[0] ?? "–"}
              </span>
            </Line>
          )}
          <Line name={t("overview.received")} below>
            <span className="inline-flex items-center gap-1.5">
              <Dot tone={LIGHT_TONE[f.quality]} />
              {dbmText(f.rxDbm, lang)}
            </span>
          </Line>
          <Line name={`${t("overview.cpu")} / ${t("overview.ram")}`} below>
            {cpu == null ? "–" : percent(cpu, lang)}
            {mem && ` · ${bytes(mem.usedBytes, lang)} / ${bytes(mem.totalBytes, lang)}`}
          </Line>
          {th?.dieC != null && (
            <Line name={t("overview.temp")} below>{`${decimal(th.dieC, 0, lang)} °C`}</Line>
          )}
        </dl>
        <hr className="border-base-300" />
        {s.configured && (
          <div className="flex items-center gap-2" title={isp ? `AS${isp.asn}` : undefined}>
            <Logo isp={isp} className="size-6" />
            <span key={isp?.asn} className="soft-in min-w-0 truncate text-sm font-semibold">
              {isp?.name ?? t("overview.isp")}
            </span>
          </div>
        )}
        <dl className="grid gap-2">
          <Line name={t("overview.traffic")}>
            <UpDown up={now?.wanUp} down={now?.wanDown} />
          </Line>
        </dl>
        <hr className="border-base-300" />
        <Link to="/system/software" className="group">
          <dl className="grid gap-2">
            <Line name={live?.image?.name?.split(" ")[0] || "WaveOS"}>
              {live?.image?.version || live?.image?.build || "–"}
            </Line>
            <Line name="Linux">{made.linux ?? "–"}</Line>
            {made.buildroot && <Line name="Buildroot">{made.buildroot}</Line>}
          </dl>
        </Link>
      </div>
    </aside>
  );
}
