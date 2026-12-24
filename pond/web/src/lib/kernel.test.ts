// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { expect, test } from "vitest";
import { madeOf } from "./kernel";

test("the kernel's line names its version and Buildroot's", () => {
  const line =
    "Linux version 6.18.70 (a@b) (mips-gcc.br_real (Buildroot 2025.02.18) 14.4.0) Thu Sep 10 2026";
  expect(madeOf(line)).toEqual({ linux: "6.18.70", buildroot: "2025.02.18" });
  expect(madeOf(undefined)).toEqual({ linux: null, buildroot: null });
});
