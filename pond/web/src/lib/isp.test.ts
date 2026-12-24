// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { expect, test } from "vitest";
import { ispOf, shortName } from "./isp";

test("a provider's name loses its legal form", () => {
  expect(shortName("Example Fibre Private Limited")).toBe("Example Fibre");
  expect(shortName("Example Net Pvt. Ltd.")).toBe("Example Net");
  expect(shortName("Example Fibre Ltd.,12, Example Road, Example Town")).toBe("Example Fibre");
  expect(shortName("Limited")).toBe("Limited");
});

test("an answer without a provider gives none", () => {
  expect(ispOf({ asn: 64500, asOrganization: "Example Inc" })).toEqual({
    asn: 64500,
    name: "Example",
  });
  expect(ispOf({ asn: 0, asOrganization: "x" })).toBeNull();
  expect(ispOf(null)).toBeNull();
});
