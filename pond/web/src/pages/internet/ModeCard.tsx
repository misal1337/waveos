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
 * - Apply & Reboot saves the configuration, commits it to /config, and cleanly
 *   reboots the ONU (~25 s) so there are no mid-trial disconnects or netifd
 *   bounce races.
 */

import { Check, ExternalLink, Network, RotateCcw, Router } from "lucide-react";
import { useMemo, useState } from "react";
import { request } from "../../api/client";
import {
  useChanges,
  useIpoeChange,
  useLanChange,
  useMgmt,
  useRestart,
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

function validIpList(s: string): boolean {
  const parts = s.trim().split(/\s+/).filter(Boolean);
  return parts.length === 0 || parts.every((p) => ip4(p) != null);
}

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
const has6 = (kind: WanKind, family: Family) =>
  kind === "dhcp" || (kind === "pppoe" && family !== "ipv4");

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
  const [typedPppDns, setPppDns] = useState<string | null>(null);
  const [typedAddr, setStaticAddr] = useState<string | null>(null);
  const [typedGw, setStaticGw] = useState<string | null>(null);
  const [typedDns, setStaticDns] = useState<string | null>(null);
  const wanKind = typedKind ?? saved.kind;
  const wanMac = typedMac ?? saved.mac(wanKind);
  const pppUser = typedUser ?? saved.user;
  const service = typedService ?? saved.service;
  const family = typedFamily ?? saved.family;
  const pppDns = typedPppDns ?? saved.pppDns;
  const staticAddr = typedAddr ?? saved.address;
  const staticGw = typedGw ?? saved.gateway;
  const staticDns = typedDns ?? saved.dns;
  /* The password is never read back: the one the ONU has stays unless another is typed. */
  const passKept = saved.secretSet && pppUser.trim() === saved.user;
  const [err, setErr] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const [rebooting, setRebooting] = useState<{ target: Selected; ip: string } | null>(null);

  const ipoe = useIpoeChange();
  const session = useSessionChange();
  const lan = useLanChange();
  const changes = useChanges();
  const restart = useRestart();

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
    (pppUser.trim() !== "" && (pppPass !== "" || passKept) && serviceValid && validIpList(pppDns));
  const staticNet = net4(staticAddr);
  const staticGwNum = ip4(staticGw.trim());
  const staticValid =
    wanKind !== "static" ||
    (staticNet != null &&
      staticGwNum != null &&
      staticGwNum > staticNet.first &&
      staticGwNum < staticNet.last &&
      validIpList(staticDns));

  const canApplyRouter = vlanValid && vlan !== "" && macValid && pppValid && staticValid && !busy;

  const applyRouterAndReboot = async () => {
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
            DNS_SET: pppDns.trim().split(/\s+/).join(" "),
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
            DNS: staticDns.trim(),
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
          }),
        );
      }

      /* The connection had no IPv6 to give, so none was asked for: now it has. */
      const gains6 = has6(wanKind, family) && !has6(saved.kind, saved.family);
      await retry(() =>
        lan.mutateAsync(
          untaggedLan?.id === 1
            ? { ID: "1", CONN: connKey, ...(gains6 ? { IPV6: "on" } : {}) }
            : {
                ID: "1",
                CONN: connKey,
                NAME: "HOME",
                VLAN: "",
                ADDRESS: lanAddr,
                /* A router gives addresses, always: without them the one behind it gets none. */
                DHCP: "on",
                POOL_FROM: pool?.from,
                POOL_TO: pool?.to,
                LEASE: "86400",
                IPV6: has6(wanKind, family) ? "on" : "off",
                IPV6_SUBNET: "0",
              },
        ),
      );

      await kept(
        () => changes.mutateAsync({ CONFIRM: "1" }),
        async () => (await getSettings()).value,
        connKey,
      );
      setRebooting({ target: "router", ip: gwIp });
      try {
        await restart.mutateAsync();
      } catch {
        /* Expected if the connection drops as the ONU restarts or flips PVID. */
      }
    } catch (e) {
      setErr(e instanceof Error ? e.message || String(e) : String(e));
    } finally {
      setBusy(false);
    }
  };

  const applyBridgeAndReboot = async () => {
    if (!window.confirm(t("internet.modeBridgeConfirm"))) return;
    setErr(null);
    setBusy(true);
    try {
      await request<{ ok: boolean }>("/api/system/bridge-mode", "");
      setRebooting({ target: "bridge", ip: mgmtIp });
    } catch (e) {
      setErr(e instanceof Error ? e.message || String(e) : String(e));
    } finally {
      setBusy(false);
    }
  };

  const showRouterForm = mode === "router" && live != null && !rebooting;
  const showBridgeConfirm = mode === "bridge" && !isBridge && !rebooting;

  return (
    <Card title={t("internet.modeTitle")}>
      <p className="mb-3 text-xs text-base-content/70">{t("internet.modeHint")}</p>

      <div className="grid gap-3 md:grid-cols-2">
        <button
          type="button"
          disabled={busy || !!rebooting}
          onClick={() => {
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
          disabled={busy || !!rebooting}
          onClick={() => {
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
            onClick={applyBridgeAndReboot}
          >
            <RotateCcw className="size-4" />
            {busy ? t("internet.saving") : t("internet.modeApplyReboot")}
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
                  <Field
                    label={t("internet.modeStaticDns")}
                    placeholder="192.0.2.53 198.51.100.53"
                    mono
                    value={pppDns}
                    onInput={(e) => setPppDns(e.currentTarget.value)}
                    error={!validIpList(pppDns) ? t("internet.modeDnsBad") : undefined}
                  />
                </>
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
                  <Field
                    label={t("internet.modeStaticDns")}
                    placeholder="192.0.2.53 198.51.100.53"
                    mono
                    value={staticDns}
                    onInput={(e) => setStaticDns(e.currentTarget.value)}
                    error={!validIpList(staticDns) ? t("internet.modeDnsBad") : undefined}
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
              onClick={applyRouterAndReboot}
            >
              <RotateCcw className="size-4" />
              {busy ? t("internet.saving") : t("internet.modeApplyReboot")}
            </button>
            <span className="text-xs text-base-content/70">
              {t("internet.modeRebootNote", { ip: gwIp || mgmtIp })}
            </span>
          </div>
        </div>
      )}

      {rebooting && (
        <div role="status" className="alert alert-success alert-soft mt-4 text-base-content">
          <Check className="size-4 shrink-0 text-success" aria-hidden />
          <span className="text-sm">
            {rebooting.target === "router"
              ? t("internet.modeRebootRouter", { ip: rebooting.ip })
              : t("internet.modeRebootBridge", { ip: rebooting.ip })}
          </span>
          <a href={`https://${rebooting.ip}/`} className="btn btn-sm btn-primary" rel="noreferrer">
            {`https://${rebooting.ip}`}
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
