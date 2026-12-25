// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { ip4, ip4s, net4 } from "./ipv4";

/**
 * The addresses the DHCP server gives out of the network of @cidr, the ONU's own
 * address with its prefix: the longer run beside that address, from the tenth on
 * where there is room, or null where no address is left.
 */
export function poolFor(cidr: string): { from: string; to: string } | null {
  const n = net4(cidr);
  const gw = ip4(cidr.split("/")[0]?.trim() ?? "");
  if (!n || gw == null || gw <= n.first || gw >= n.last) return null;
  const above = n.last - 1 - gw;
  const below = gw - 1 - n.first;
  if (above === 0 && below === 0) return null;
  let [from, to] = above >= below ? [gw + 1, n.last - 1] : [n.first + 1, gw - 1];
  if (to - from >= 20 && from < n.first + 10) from = n.first + 10;
  return { from: ip4s(from), to: ip4s(to) };
}
