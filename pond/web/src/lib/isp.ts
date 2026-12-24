// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * Whose line the internet comes over: the name and AS number of the provider,
 * as the public address of this browser tells them. The browser asks, not the
 * ONU, which has no internet of its own as a bridge. Kept for the visit, so
 * that a page opened does not ask again.
 */

import { useQuery } from "@tanstack/react-query";

export interface Isp {
  asn: number;
  name: string;
}

const KEY = "waveos-isp";

/* The words of a company's name that say nothing of who it is. */
const LEGAL =
  /[\s,.]+(pvt|private|ltd|limited|llc|inc|corp|corporation|gmbh|s\.?a\.?|plc|co|company|as|ag|bv)\.?$/i;

/** A provider's name without the legal form at its end. */
export function shortName(name: string): string {
  /* Some give their whole postal address after the name. */
  let s = (name.split(",")[0] ?? "").trim();
  while (LEGAL.test(s)) s = s.replace(LEGAL, "").trim();
  return s || name.trim();
}

/** The provider an answer names, or null when it names none. */
export function ispOf(x: unknown): Isp | null {
  const { asn, asOrganization } = (x ?? {}) as { asn?: unknown; asOrganization?: unknown };
  const n = Number(asn);
  return Number.isInteger(n) && n > 0 && typeof asOrganization === "string" && asOrganization
    ? { asn: n, name: shortName(asOrganization) }
    : null;
}

export const logoOf = (isp: Isp) => `https://static.ui.com/asn/${isp.asn}_101x101.png`;

async function ask(): Promise<Isp | null> {
  try {
    const kept = sessionStorage.getItem(KEY);
    if (kept) return JSON.parse(kept) as Isp;
  } catch {
    /* no storage: ask */
  }
  const r = await fetch("https://speed.cloudflare.com/meta", {
    referrerPolicy: "origin", // no answer without one
    signal: AbortSignal.timeout(8000),
  });
  const isp = r.ok ? ispOf(await r.json()) : null;
  try {
    if (isp) sessionStorage.setItem(KEY, JSON.stringify(isp));
  } catch {
    /* kept for this page only */
  }
  return isp;
}

/** The provider, asked for once the line is up; null while unknown. */
export function useIsp(on: boolean): Isp | null {
  return (
    useQuery({
      queryKey: ["isp"],
      queryFn: ask,
      enabled: on,
      retry: false,
      staleTime: Number.POSITIVE_INFINITY,
    }).data ?? null
  );
}
