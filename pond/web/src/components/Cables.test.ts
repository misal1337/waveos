// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { expect, test } from "vitest";
import { along, busy } from "./Cables";

test("a cable starts and ends where it is drawn", () => {
  const c: [number, number][] = [
    [0, 0],
    [0, 10],
    [20, 10],
    [20, 20],
  ];
  expect(along(c, 0, 0)).toEqual([0, 0]);
  expect(along(c, 1, 0)).toEqual([20, 20]);
});

test("a rate looks busier the higher it is, and a silent one not at all", () => {
  expect(busy(0)).toBe(0);
  expect(busy(1e6)).toBeLessThan(busy(1e8));
  expect(busy(1e12)).toBe(1);
});
