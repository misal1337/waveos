// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { expect, test } from "vitest";
import { deviceName } from "./deviceName";

test("a host name reads as a name", () => {
  expect(deviceName("wave-fiber-onu")).toBe("Wave Fiber ONU");
  expect(deviceName("office_onu-2")).toBe("Office ONU 2");
  expect(deviceName("MyBox")).toBe("MyBox");
});
