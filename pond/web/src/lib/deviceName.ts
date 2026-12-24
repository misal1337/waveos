// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* Words of a device's name that are written in capitals. */
const CAPITALS = /^(onu|ont|gpon|xgs|pon|sfp|lan|wan|isp|tv)$/;

/** A host name as a person writes it: "wave-fiber-onu" is "Wave Fiber ONU". */
export function deviceName(host: string): string {
  return host
    .split(/[-_\s]+/)
    .filter(Boolean)
    .map((w) => (CAPITALS.test(w) ? w.toUpperCase() : w.charAt(0).toUpperCase() + w.slice(1)))
    .join(" ");
}
