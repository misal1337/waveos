// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { expect, test } from "vitest";
import { ip4, net4 } from "./ipv4";
import { poolFor } from "./pool";

test("the usual network", () => {
  expect(poolFor("192.168.2.1/24")).toEqual({ from: "192.168.2.10", to: "192.168.2.254" });
});
test("the ONU at the network's end, or in it", () => {
  expect(poolFor("192.168.2.254/24")).toEqual({ from: "192.168.2.10", to: "192.168.2.253" });
  expect(poolFor("192.168.2.100/24")).toEqual({ from: "192.168.2.101", to: "192.168.2.254" });
});
test("the smallest network has one address for the router", () => {
  expect(poolFor("10.0.0.1/30")).toEqual({ from: "10.0.0.2", to: "10.0.0.2" });
  expect(poolFor("10.0.0.2/30")).toEqual({ from: "10.0.0.1", to: "10.0.0.1" });
});
test("every address of every network has a pool in it, without the ONU's own", () => {
  for (const len of [22, 24, 27, 29, 30]) {
    const n = net4(`172.16.0.0/${len}`);
    if (!n) throw new Error("no network");
    for (let i = 1; i < n.last - n.first; i++) {
      const own = `172.16.${i >> 8}.${i & 255}`;
      const p = poolFor(`${own}/${len}`);
      const [f, t, o] = [ip4(p?.from ?? "") ?? 0, ip4(p?.to ?? "") ?? 0, ip4(own) ?? 0];
      if (!(f > n.first && t < n.last && f <= t && (o < f || o > t))) throw new Error(own);
    }
  }
});
