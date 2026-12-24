// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The operator's OLT by name, from what it says of itself in OLT-G (ITU-T
 * G.988 clause 9.12.2): its maker's code of four letters, its equipment ID,
 * which makers fill with the model, and its version. Many OLTs leave them
 * blank, and then there is nothing to name it by.
 */

const MAKERS: Record<string, string> = {
  ADTN: "Adtran",
  ALCL: "Nokia",
  BDCM: "BDCOM",
  CDTC: "C-Data",
  CXNK: "Calix",
  DSNW: "DASAN",
  DZNP: "DASAN Zhone",
  ELTX: "Eltex",
  FHTT: "FiberHome",
  HWTC: "Huawei",
  ISKT: "Iskratel",
  TPLG: "TP-Link",
  UBNT: "Ubiquiti",
  VSOL: "V-SOL",
  ZNTS: "Zhone",
  ZTEG: "ZTE",
  ZYXE: "Zyxel",
};

export interface OltId {
  vendorId: string | null;
  equipment: string | null;
  version: string | null;
}

/** The maker's name, or its code when it is not a known one, and the model; null for an OLT that says neither. */
export function oltName(olt: OltId | null): string | null {
  const code = olt?.vendorId?.trim() ?? "";
  const maker = MAKERS[code.toUpperCase()] ?? code;
  const model = olt?.equipment?.trim() ?? "";
  /* A model that starts with its maker's name is not told twice. */
  const twice = maker !== "" && model.toLowerCase().startsWith(maker.toLowerCase());
  return [twice ? "" : maker, model].filter(Boolean).join(" ") || null;
}
