// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * Whose line the ONU's own connection is. The ONU asks over that line itself: this
 * browser may go out by another provider's, and then named the wrong one.
 */

import { useQuery } from "@tanstack/react-query";
import { request } from "../api/client";

export interface Isp {
  asn: number;
  name: string;
}

/** The provider an answer names, or null when it names none. */
export function ispOf(x: unknown): Isp | null {
  const { asn, name } = (x ?? {}) as { asn?: unknown; name?: unknown };
  return typeof name === "string" && name ? { asn: Number(asn) || 0, name } : null;
}

export const logoOf = (isp: Isp) => `https://static.ui.com/asn/${isp.asn}_101x101.png`;

/** The provider of the connection at @address, null while unknown or without one. */
export function useIsp(address: string | null): Isp | null {
  return (
    useQuery({
      queryKey: ["isp", address],
      queryFn: async () => ispOf(await request("/api/isp")),
      enabled: address != null,
      refetchInterval: (q) => (q.state.data ? 600_000 : 5_000),
    }).data ?? null
  );
}
