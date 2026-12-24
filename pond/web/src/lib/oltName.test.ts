// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { expect, test } from "vitest";
import { oltName } from "./oltName";

const olt = (vendorId: string | null, equipment: string | null = null) => ({
  vendorId,
  equipment,
  version: null,
});

test("names a known maker and the model it gave", () => {
  expect(oltName(olt("HWTC", "MA5800-X7"))).toBe("Huawei MA5800-X7");
  expect(oltName(olt("HWTC", "MA5600T"))).toBe("Huawei MA5600T");
  expect(oltName(olt("ZTEG"))).toBe("ZTE");
});

test("does not tell the maker twice", () => {
  expect(oltName(olt("HWTC", "Huawei MA5608T"))).toBe("Huawei MA5608T");
});

test("shows the code of a maker it does not know, and nothing for a silent OLT", () => {
  expect(oltName(olt("ABCD"))).toBe("ABCD");
  expect(oltName(olt(null, "  "))).toBeNull();
  expect(oltName(null)).toBeNull();
});
