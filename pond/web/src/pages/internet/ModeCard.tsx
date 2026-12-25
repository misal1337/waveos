// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Allan & Contributors

/*
 * Operating Mode switcher (Bridge / SFU vs. Router / HGU) shown at the top of
 * Internet -> WAN.
 *
 * Designed like a standard ISP ONT:
 * - Bridge (SFU): shows the management IP only.
 * - Router (HGU): single form for WAN (DHCP, Static IP, or PPPoE + VLAN +
 *   optional MAC clone) and LAN (gateway IP/subnet — may match the Bridge
 *   management IP, e.g. 192.168.1.1/24 — + DHCP On/Off).
 * - Apply saves the configuration and puts it in force, without a restart.
 */

import { Check, ExternalLink, Network, Router } from "lucide-react";
import { useMemo, useState } from "react";
import { request } from "../../api/client";
import {
  useChanges,
  useIpoeChange,
  useLanChange,
  useMgmt,
  useSessionChange,
  useSfpPvid,
} from "../../api/config";
import { getSettings } from "../../api/gen/pond";
import { useLive } from "../../api/live";
import type { Family } from "../../api/types";
import { Field } from "../../components/Field";
import { Badge, Card } from "../../components/ui";
import { useI18n } from "../../i18n";
import { ip4, net4 } from "../../lib/ipv4";
import { ip6 } from "../../lib/ipv6";
import { kept } from "../../lib/keep";
import { poolFor } from "../../lib/pool";
import { savedWan, type WanKind } from "../../lib/savedWan";
import { SERVICE_NAME } from "../../lib/schemas";
import { lans } from "../../lib/state";
import { internetVlan } from "../../lib/vlans";
import { conns } from "./conns";
import { FAMILY, useServices } from "./shared";
import { useVlanKind, VlanField, vlanOptions } from "./VlanField";

type Selected = "bridge" | "router";

/* "a b" of the two boxes; empty for the provider's own. */
const joinDns = (one: string, two: string) =>
  [one, two]
    .map((x) => x.trim())
    .filter(Boolean)
    .join(" ");

/* DNS 1 and DNS 2, each in a box of its own. */
function DnsFields({
  value: [one, two],
  onChange,
  hint,
}: {
  value: readonly [string, string];
  onChange: (v: [string, string]) => void;
  hint: string;
}) {
  const { t } = useI18n();
  const bad = (x: string) => (validDns(x) ? undefined : t("internet.modeDnsBad"));
  return (
    <div className="grid grid-cols-2 content-start items-start gap-3">
      <Field
        label="DNS 1"
        hint={hint}
        mono
        value={one}
        onInput={(e) => onChange([e.currentTarget.value, two])}
        error={bad(one)}
      />
      <Field
        label="DNS 2"
        mono
        value={two}
        onInput={(e) => onChange([one, e.currentTarget.value])}
        error={bad(two)}
      />
    </div>
  );
}

const validDns = (x: string) => x.trim() === "" || ip4(x.trim()) != null;

/* The saved "a b" as the two boxes. */
const splitDns = (x: string): [string, string] => {
  const [one = "", two = ""] = x.split(/\s+/).filter(Boolean);
  return [one, two];
};

/* A gateway of DS-Lite: a host's name, or an IPv6 address; "" for the operator's. */
const validAftr = (s: string) =>
  s === "" ||
  ip6(s) != null ||
  (s.length <= 63 && /[a-z]/i.test(s) && /^[a-z0-9-]+(\.[a-z0-9-]+)*$/i.test(s));

async function retry<T>(fn: () => Promise<T>): Promise<T> {
  for (let i = 0; ; i++) {
    try {
      return await fn();
    } catch (e) {
      if (i >= 3) throw e;
      await new Promise((r) => setTimeout(r, 800));
    }
  }
}

/* Whether a connection of this kind can have IPv6 for the home network. */
const has6 = (kind: WanKind, family: Family) => kind === "pppoe" && family !== "ipv4";

export function ModeCard() {
  const { t } = useI18n();
  const { data: live } = useLive();
  const mgmt = useMgmt().data;
  const pvid = useSfpPvid().data;
  const kindOf = useVlanKind();
  const { list: services, ready } = useServices();
  const options = useMemo(() => vlanOptions(services), [services]);
  const list = conns(live);
  const allLans = lans(live);

  const isBridge = list.length === 0 && allLans.length === 0;
  const isRouter = list.length > 0 && allLans.length > 0;
  const untaggedLan = allLans.find((l) => l.vlan === "");
  const mgmtAddr = mgmt?.address ?? "192.168.1.1/24";
  const mgmtIp = mgmtAddr.split("/")[0] ?? "192.168.1.1";

  const [selected, setSelected] = useState<Selected | null>(null);
  const mode: Selected = selected ?? (isRouter ? "router" : "bridge");

  /* What is typed; until then each field shows what the ONU has. */
  const saved = savedWan(live);
  const [typedKind, setWanKind] = useState<WanKind | null>(null);
  const [typedVlan, setVlan] = useState<string | null>(null);
  const [typedMac, setWanMac] = useState<string | null>(null);
  const [typedUser, setPppUser] = useState<string | null>(null);
  const [pppPass, setPppPass] = useState("");
  const [typedService, setService] = useState<string | null>(null);
  const [typedFamily, setFamily] = useState<Family | null>(null);
  const [typedPppDns, setPppDns] = useState<[string, string] | null>(null);
  const [typedDslite, setDslite] = useState<boolean | null>(null);
  const [typedAftr, setAftr] = useState<string | null>(null);
  const [typedAddr, setStaticAddr] = useState<string | null>(null);
  const [typedGw, setStaticGw] = useState<string | null>(null);
  const [typedDns, setStaticDns] = useState<[string, string] | null>(null);
  const [typedDhcpDns, setDhcpDns] = useState<[string, string] | null>(null);
  const wanKind = typedKind ?? saved.kind;
  const wanMac = typedMac ?? saved.mac(wanKind);
  const pppUser = typedUser ?? saved.user;
  const service = typedService ?? saved.service;
  const family = typedFamily ?? saved.family;
  const pppDns = typedPppDns ?? splitDns(saved.pppDns);
  const dslite = typedDslite ?? saved.dslite;
  const aftr = typedAftr ?? saved.aftr;
  const staticAddr = typedAddr ?? saved.address;
  const staticGw = typedGw ?? saved.gateway;
  const staticDns = typedDns ?? splitDns(saved.dns);
  const dhcpDns = typedDhcpDns ?? splitDns(saved.dhcpDns);
  const ipDns = wanKind === "static" ? staticDns : dhcpDns;
  /* The password is never read back: the one the ONU has stays unless another is typed. */
  const passKept = saved.secretSet && pppUser.trim() === saved.user;
  const [err, setErr] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const [done, setDone] = useState<{ target: Selected; ip: string } | null>(null);

  const ipoe = useIpoeChange();
  const session = useSessionChange();
  const lan = useLanChange();
  const changes = useChanges();

  const defaultLanAddr = mgmt?.gateway ? "192.168.100.1/24" : mgmtAddr;
  /* The home network is set on its own page; a new one starts with this address. */
  const lanAddr = untaggedLan?.address || defaultLanAddr;
  const gwIp = lanAddr.split("/")[0]?.trim() ?? "";
  const pool = poolFor(lanAddr);

  /* The connection's, or the VLAN page's, until another is typed. */
  const vlan = typedVlan ?? (saved.vlan(wanKind) || internetVlan(pvid, mgmt?.vlan));
  const vlanValid = vlan === "" || (/^\d+$/.test(vlan) && +vlan >= 1 && +vlan <= 4094);
  const cleanMac = wanMac.trim().replace(/-/g, ":").toUpperCase();
  const macValid = cleanMac === "" || /^([0-9A-F]{2}:){5}[0-9A-F]{2}$/.test(cleanMac);
  const serviceValid = SERVICE_NAME.test(service.trim());
  const pppValid =
    wanKind !== "pppoe" ||
    (pppUser.trim() !== "" &&
      (pppPass !== "" || passKept) &&
      serviceValid &&
      pppDns.every(validDns) &&
      (family !== "ipv6" || !dslite || validAftr(aftr.trim())));
  const staticNet = net4(staticAddr);
  const staticGwNum = ip4(staticGw.trim());
  const staticValid =
    wanKind !== "static" ||
    (staticNet != null &&
      staticGwNum != null &&
      staticGwNum > staticNet.first &&
      staticGwNum < staticNet.last);
  const ipDnsValid = wanKind === "pppoe" || ipDns.every(validDns);

  const canApplyRouter =
    vlanValid && vlan !== "" && macValid && pppValid && staticValid && ipDnsValid && !busy;

  const applyRouter = async () => {
    setErr(null);
    setBusy(true);
    try {
      const connKey = wanKind === "pppoe" ? "pppoe:1" : "ipoe:1";
      /* The other type's connection stays saved; in one VLAN it may not have a MAC of its own. */
      const other = saved.otherMac(wanKind);
      if (cleanMac && other && other.toUpperCase() !== cleanMac)
        await retry(() => (wanKind === "pppoe" ? ipoe : session).mutateAsync({ ID: "1", MAC: "" }));
      if (wanKind === "pppoe") {
        await retry(() =>
          session.mutateAsync({
            ID: "1",
            USER: pppUser.trim(),
            SECRET: pppPass || undefined,
            VLAN: vlan,
            GEM: "auto",
            MAC: cleanMac,
            FAMILY: family,
            DNS_SET: joinDns(...pppDns),
            ...(family === "ipv6"
              ? { DSLITE: dslite ? "on" : "off", ...(dslite ? { AFTR: aftr.trim() } : {}) }
              : {}),
            SERVICE: service.trim(),
            /* The ONU keeps the address: its own network goes out by it. */
            PASS: "off",
            HOST_VLAN: "",
          }),
        );
      } else if (wanKind === "static") {
        await retry(() =>
          ipoe.mutateAsync({
            ID: "1",
            KIND: "static",
            VLAN: vlan,
            GEM: "auto",
            MAC: cleanMac,
            FAMILY: "ipv4",
            ADDRESS: staticAddr.trim(),
            GATEWAY: staticGw.trim(),
            DNS: joinDns(...ipDns),
          }),
        );
      } else {
        await retry(() =>
          ipoe.mutateAsync({
            ID: "1",
            KIND: "dhcp",
            VLAN: vlan,
            GEM: "auto",
            MAC: cleanMac,
            FAMILY: "both",
            DNS: joinDns(...ipDns),
          }),
        );
      }

      /* The connection had no IPv6 to give, so none was asked for: now it has. */
      const gains6 = has6(wanKind, family) && !has6(saved.kind, saved.family);
      await retry(() =>
        lan.mutateAsync(
          untaggedLan?.id === 1
            ? {
                ID: "1",
                CONN: connKey,
                ...(gains6 ? { IPV6: "on" } : {}),
                /* A router gives addresses, always: without them the one behind it gets none. */
                ...(untaggedLan.dhcp
                  ? {}
                  : { DHCP: "on", POOL_FROM: pool?.from, POOL_TO: pool?.to }),
              }
            : {
                ID: "1",
                CONN: connKey,
                NAME: "HOME",
                VLAN: "",
                ADDRESS: lanAddr,
                DHCP: "on",
                POOL_FROM: pool?.from,
                POOL_TO: pool?.to,
                LEASE: "86400",
                IPV6: has6(wanKind, family) ? "on" : "off",
              },
        ),
      );

      await kept(
        () => changes.mutateAsync({ CONFIRM: "1" }),
        async () => (await getSettings()).value,
        connKey,
      );
      setPppPass("");
      setDone({ target: "router", ip: gwIp });
    } catch (e) {
      setErr(e instanceof Error ? e.message || String(e) : String(e));
    } finally {
      setBusy(false);
    }
  };

  const applyBridge = async () => {
    if (!window.confirm(t("internet.modeBridgeConfirm"))) return;
    setErr(null);
    setBusy(true);
    try {
      await request<{ ok: boolean }>("/api/system/bridge-mode", "");
      setDone({ target: "bridge", ip: mgmtIp });
    } catch (e) {
      setErr(e instanceof Error ? e.message || String(e) : String(e));
    } finally {
      setBusy(false);
    }
  };

  const showRouterForm = mode === "router" && live != null && !done;
  const showBridgeConfirm = mode === "bridge" && !isBridge && !done;

  return (
    <Card title={t("internet.modeTitle")}>
      <p className="mb-3 text-xs text-base-content/70">{t("internet.modeHint")}</p>

      <div className="grid gap-3 md:grid-cols-2">
        <button
          type="button"
          disabled={busy}
          onClick={() => {
            setDone(null);
            setSelected("bridge");
            setErr(null);
          }}
          className={`flex flex-col gap-1 rounded-box border p-3 text-left transition-colors ${
            mode === "bridge"
              ? "border-primary bg-primary/5"
              : "border-base-300 hover:bg-base-200/50"
          }`}
        >
          <div className="flex w-full items-center justify-between gap-2">
            <span className="flex items-center gap-2 font-semibold">
              <Network className="size-4" />
              {t("internet.modeBridge")}
            </span>
            {isBridge && <Badge tone="info">{t("internet.modeActive")}</Badge>}
          </div>
          <p className="text-xs text-base-content/70">{t("internet.modeBridgeHint")}</p>
        </button>

        <button
          type="button"
          disabled={busy}
          onClick={() => {
            setDone(null);
            setSelected("router");
            setErr(null);
          }}
          className={`flex flex-col gap-1 rounded-box border p-3 text-left transition-colors ${
            mode === "router"
              ? "border-primary bg-primary/5"
              : "border-base-300 hover:bg-base-200/50"
          }`}
        >
          <div className="flex w-full items-center justify-between gap-2">
            <span className="flex items-center gap-2 font-semibold">
              <Router className="size-4" />
              {t("internet.modeRouter")}
            </span>
            {isRouter && <Badge tone="good">{t("internet.modeActive")}</Badge>}
          </div>
          <p className="text-xs text-base-content/70">
            {isRouter && untaggedLan
              ? t("internet.modeRouterRunning", {
                  ip: untaggedLan.address.split("/")[0] ?? "",
                })
              : t("internet.modeRouterHint")}
          </p>
        </button>
      </div>

      {showBridgeConfirm && (
        <div className="mt-4 flex flex-wrap items-center justify-between gap-3 rounded-box border border-base-300 bg-base-200/40 p-4">
          <div className="grid gap-1">
            <span className="text-sm font-semibold">{t("internet.modeMgmtOnly")}</span>
            <p className="text-xs text-base-content/70">
              {t("internet.modeMgmtOnlyHint", { ip: mgmtAddr })}
            </p>
          </div>
          <button
            type="button"
            className="btn btn-primary btn-sm"
            disabled={busy}
            onClick={applyBridge}
          >
            <Check className="size-4" />
            {busy ? t("internet.saving") : t("internet.modeApply")}
          </button>
        </div>
      )}

      {showRouterForm && (
        <div className="mt-4 grid gap-4 rounded-box border border-base-300 bg-base-200/40 p-4">
          <div>
            <section
              className="grid content-start gap-4 lg:grid-cols-2 lg:gap-x-8"
              aria-labelledby="mode-wan"
            >
              <h3
                id="mode-wan"
                className="border-b border-base-300 pb-2 font-semibold lg:col-span-full"
              >
                {t("internet.modeWanType")}
              </h3>
              <div className="join grid grid-cols-3 lg:col-span-full">
                {(["pppoe", "dhcp", "static"] as const).map((k) => (
                  <button
                    key={k}
                    type="button"
                    aria-pressed={wanKind === k}
                    className={`btn btn-sm join-item ${wanKind === k ? "btn-primary" : ""}`}
                    onClick={() => setWanKind(k)}
                  >
                    {k === "dhcp" ? "DHCP" : k === "static" ? t("internet.modeStatic") : "PPPoE"}
                  </button>
                ))}
              </div>
              {wanKind === "pppoe" && (
                <>
                  <Field
                    label={t("internet.user")}
                    value={pppUser}
                    onInput={(e) => setPppUser(e.currentTarget.value)}
                  />
                  <Field
                    label={t("internet.modePassword")}
                    secret
                    value={pppPass}
                    placeholder={passKept ? t("internet.passwordSaved") : undefined}
                    hint={passKept ? t("internet.passwordKept") : undefined}
                    onInput={(e) => setPppPass(e.currentTarget.value)}
                  />
                  <div className="grid gap-1">
                    <span className="text-sm font-semibold">{t("internet.family")}</span>
                    <div className="join grid grid-cols-3">
                      {(["both", "ipv4", "ipv6"] as const).map((f) => (
                        <button
                          key={f}
                          type="button"
                          aria-pressed={family === f}
                          className={`btn btn-sm join-item ${family === f ? "btn-primary" : ""}`}
                          onClick={() => setFamily(f)}
                        >
                          {t(FAMILY[f])}
                        </button>
                      ))}
                    </div>
                  </div>
                  {family === "ipv6" && (
                    <div className="grid content-start gap-1">
                      <span className="text-sm font-semibold">{t("internet.dslite")}</span>
                      <div className="join grid grid-cols-2">
                        {([false, true] as const).map((on) => (
                          <button
                            key={String(on)}
                            type="button"
                            aria-pressed={dslite === on}
                            className={`btn btn-sm join-item ${dslite === on ? "btn-primary" : ""}`}
                            onClick={() => setDslite(on)}
                          >
                            {on ? "DS-Lite" : t("internet.modeOff")}
                          </button>
                        ))}
                      </div>
                    </div>
                  )}
                  {family === "ipv6" && dslite && (
                    <Field
                      label={t("internet.aftr")}
                      placeholder="aftr.example.net"
                      hint={t("internet.aftrHint")}
                      mono
                      value={aftr}
                      onInput={(e) => setAftr(e.currentTarget.value)}
                      error={!validAftr(aftr.trim()) ? t("internet.aftrBad") : undefined}
                    />
                  )}
                  <DnsFields value={pppDns} onChange={setPppDns} hint={t("internet.modeDnsHint")} />
                </>
              )}
              {wanKind === "dhcp" && (
                <DnsFields value={dhcpDns} onChange={setDhcpDns} hint={t("internet.modeDnsHint")} />
              )}
              {wanKind === "static" && (
                <>
                  <Field
                    label={t("internet.modeStaticIp")}
                    placeholder="198.51.100.10/24"
                    mono
                    value={staticAddr}
                    onInput={(e) => setStaticAddr(e.currentTarget.value)}
                    error={staticAddr !== "" && !staticNet ? t("internet.modeLanIpBad") : undefined}
                  />
                  <Field
                    label={t("internet.modeStaticGw")}
                    placeholder="198.51.100.1"
                    mono
                    value={staticGw}
                    onInput={(e) => setStaticGw(e.currentTarget.value)}
                  />
                  <DnsFields
                    value={staticDns}
                    onChange={setStaticDns}
                    hint={t("internet.modeDnsHintStatic")}
                  />
                </>
              )}
              <VlanField
                value={vlan}
                onChange={setVlan}
                onBlur={() => {}}
                options={options}
                use={kindOf}
                known={ready && options.length > 0}
                error={vlan !== "" && !vlanValid ? t("form.vlan") : undefined}
              />
              {wanKind === "pppoe" && (
                <Field
                  label={t("internet.service")}
                  hint={t("internet.serviceHint")}
                  value={service}
                  onInput={(e) => setService(e.currentTarget.value)}
                  error={!serviceValid ? t("internet.serviceBad") : undefined}
                />
              )}
              <Field
                label={t("internet.modeMac")}
                hint={t("internet.modeMacHint")}
                placeholder="00:00:5E:00:53:01"
                mono
                value={wanMac}
                onInput={(e) => setWanMac(e.currentTarget.value)}
                error={!macValid ? t("internet.modeMacBad") : undefined}
              />
            </section>
          </div>

          <div className="flex flex-wrap items-center gap-3">
            <button
              type="button"
              className="btn btn-primary btn-sm"
              disabled={!canApplyRouter}
              onClick={applyRouter}
            >
              <Check className="size-4" />
              {busy ? t("internet.saving") : t("internet.modeApply")}
            </button>
            <span className="text-xs text-base-content/70">{t("internet.modeNote")}</span>
          </div>
        </div>
      )}

      {done && (
        <div role="status" className="alert alert-success alert-soft mt-4 text-base-content">
          <Check className="size-4 shrink-0 text-success" aria-hidden />
          <span className="text-sm">
            {done.target === "router"
              ? t("internet.modeDoneRouter", { ip: done.ip })
              : t("internet.modeDoneBridge", { ip: done.ip })}
          </span>
          <a href={`https://${done.ip}/`} className="btn btn-sm btn-primary" rel="noreferrer">
            {`https://${done.ip}`}
            <ExternalLink className="size-3.5" />
          </a>
        </div>
      )}

      {err && (
        <div role="alert" className="alert alert-error alert-soft mt-4 text-sm text-base-content">
          {err}
        </div>
      )}
    </Card>
  );
}
