// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { expect, test } from "vitest";
import { type Bars, ponLights, signalBars } from "./lights";

const s = (b: Bars) => b.map((x) => (x === "off" ? "-" : x[0])).join("");

test("the lights follow the received light", () => {
  const at = (dbm: number) => s(signalBars(dbm));
  expect([-28.1, -28, -26.1, -26, -11.1, -11, -8.1, -8].map(at)).toEqual([
    "r--",
    "w--",
    "w--",
    "ww-",
    "ww-",
    "www",
    "www",
    "rww",
  ]);
});

test("no signal is red, no authority is red and the signal in turn", () => {
  const at = (connected: boolean, rxDbm: number | null) =>
    ponLights({ present: true, connected, rxDbm }).map(s);
  expect(at(true, -11.7)).toEqual(["ww-"]);
  expect(at(false, null)).toEqual(["rrr"]);
  expect(at(false, -20)).toEqual(["rrr", "ww-"]);
  expect(ponLights(null).map(s)).toEqual(["---"]);
});
