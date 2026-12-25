// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { expect, test } from "vitest";
import { ApiError } from "../api/client";
import { kept } from "./keep";

const trial = [{ name: "settings", until_s: 300 }];
const full = {
  sessions: [],
  ipoe: [{ id: 1 }],
  lans: [{ id: 1, conn: "ipoe:1" }],
  applying: false,
};
const now = async () => {};
// biome-ignore lint/suspicious/noExplicitAny: a part of the settings
const run = (o: any, c: () => Promise<unknown>, conn = "ipoe:1") =>
  kept(c, async () => o.s, conn, now);

test("confirmed by the form itself", async () => {
  const o = { s: { ...full, trials: trial } as object };
  let n = 0;
  await run(o, async () => {
    n++;
    o.s = { ...full, trials: [] };
  });
  expect(n).toBe(1);
});
test("confirmed by the page's bar first: no failure", async () => {
  await run({ s: { ...full, trials: [] } }, async () => {
    throw new ApiError(409, "changes");
  });
});
test("the bar comes between the reading and the confirmation", async () => {
  const o = { s: { ...full, trials: trial } as object };
  await run(o, async () => {
    o.s = { ...full, trials: [] };
    throw new ApiError(409, "changes");
  });
});
test("still being applied: it waits", async () => {
  const o = { s: { ...full, trials: trial, applying: true } as object };
  let reads = 0;
  await kept(
    async () => {
      o.s = { ...full, trials: [] };
    },
    async () => {
      if (++reads === 3) o.s = { ...full, trials: trial };
      // biome-ignore lint/suspicious/noExplicitAny: a part of the settings
      return o.s as any;
    },
    "ipoe:1",
    now,
  );
  expect(reads).toBe(4);
});
test("the network was not kept: it fails, no restart", async () => {
  await expect(run({ s: { ...full, lans: [], trials: [] } }, now)).rejects.toThrow();
});
test("the network of another connection does not count", async () => {
  await expect(run({ s: { ...full, trials: [] } }, now, "pppoe:1")).rejects.toThrow();
});
test("the ONU cannot store it: it fails", async () => {
  await expect(
    run({ s: { ...full, trials: trial } }, async () => {
      throw new ApiError(500, "changes", "x");
    }),
  ).rejects.toThrow();
});
