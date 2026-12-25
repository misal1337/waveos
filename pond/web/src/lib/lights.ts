// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The three signal lights at the ONU's front, by the levels the
 * owner chose: three from -25 dBm, two from -26, one from -28.
 * ubnt-ledmon lights the real ones by the same rules.
 */

import type { FibreView } from "./state";

export type Lamp = "off" | "white" | "red";
/** The first light first, which is the lowest. */
export type Bars = readonly [Lamp, Lamp, Lamp];

const RED: Bars = ["red", "red", "red"];
const GOOD: Bars = ["white", "white", "off"];

/** The lights of a received light of @dbm. */
export function signalBars(dbm: number): Bars {
  if (dbm >= -8) return ["red", "white", "white"];
  if (dbm >= -25) return ["white", "white", "white"];
  if (dbm >= -26) return GOOD;
  if (dbm >= -28) return ["white", "off", "off"];
  return ["red", "off", "off"];
}

/**
 * What the lights show: one picture, or two in turn while there is light and
 * the OLT has not let the ONU in. All are off while nothing is known.
 */
export function ponLights(
  f: Pick<FibreView, "present" | "connected" | "rxDbm"> | null,
): readonly Bars[] {
  if (!f?.present) return [["off", "off", "off"]];
  if (f.connected) return [f.rxDbm == null ? GOOD : signalBars(f.rxDbm)];
  if (f.rxDbm == null || f.rxDbm <= -30) return [RED];
  return [RED, signalBars(f.rxDbm)];
}
