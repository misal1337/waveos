// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import type { Live } from "../api/types";
import { ipoes, lans, sessions } from "./state";

export type WanKind = "dhcp" | "static" | "pppoe";

/**
 * What the router form shows before anything is typed: what the ONU has. The PPPoE
 * account and the other connection are kept side by side, so each type shows its
 * own; @kind is the one the home network goes out by.
 */
export function savedWan(live: Live | undefined) {
  const ppp = sessions(live).find((x) => x.id === 1);
  const ip = ipoes(live).find((x) => x.id === 1);
  const conn = lans(live).find((l) => l.vlan === "")?.conn;
  const kind: WanKind = (conn === "ipoe:1" || !ppp) && ip ? ip.kind : "pppoe";
  const fixed = ip?.kind === "static" ? ip : undefined;
  const of = (k: WanKind) => (k === "pppoe" ? ppp : ip);
  return {
    kind,
    user: ppp?.user ?? "",
    secretSet: ppp?.secretSet ?? false,
    service: ppp?.service ?? "",
    family: ppp?.family ?? ("both" as const),
    pppDns: ppp?.dnsSet ?? "",
    dslite: ppp?.dslite ?? false,
    aftr: ppp?.aftr ?? "",
    address: fixed?.address ?? "",
    gateway: fixed?.gateway ?? "",
    dns: fixed?.dnsSet ?? "",
    dhcpDns: ip?.kind === "dhcp" ? ip.dnsSet : "",
    vlan: (k: WanKind) => of(k)?.vlan ?? "",
    mac: (k: WanKind) => of(k)?.mac ?? "",
    /** The MAC address of the connection beside @k: two of one VLAN may not have two. */
    otherMac: (k: WanKind) => (k === "pppoe" ? ip : ppp)?.mac ?? "",
  };
}
