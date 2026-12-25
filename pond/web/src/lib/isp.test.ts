// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { expect, test } from "vitest";
import { ispOf } from "./isp";

test("the provider as the ONU names it", () => {
  expect(ispOf({ asn: 64500, name: "Example Fibre" })).toEqual({
    asn: 64500,
    name: "Example Fibre",
  });
  expect(ispOf({})).toBeNull();
  expect(ispOf(null)).toBeNull();
});
