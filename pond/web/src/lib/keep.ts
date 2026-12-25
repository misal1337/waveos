// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * A change kept, whoever confirms it. Every page confirms what is on trial as
 * soon as it sees it (AppShell's TrialBar), so the form that made the change
 * may find nothing left to confirm: that is no failure as long as the change is
 * there and nothing waits. Only then may the ONU restart.
 */

import { ApiError } from "../api/client";
import type { Settings } from "../api/types";

type Read = Pick<Settings, "trials" | "applying" | "ipoe" | "sessions" | "lans">;

/** Whether the network 1 and its connection @conn ("pppoe:1", "ipoe:1") are set. */
export function routerSet(s: Read, conn: string): boolean {
  const [kind, id] = conn.split(":");
  const there = kind === "pppoe" ? s.sessions : (s.ipoe ?? []);
  return there.some((x) => x.id === Number(id)) && (s.lans ?? []).some((x) => x.conn === conn);
}

const waits = (s: Read) => s.applying || (s.trials ?? []).some((x) => x.name === "settings");

export async function kept(
  confirm: () => Promise<unknown>,
  read: () => Promise<Read>,
  conn: string,
  pause: () => Promise<unknown> = () => new Promise((r) => setTimeout(r, 1000)),
  tries = 20,
): Promise<void> {
  let last: unknown = new Error("not kept");
  for (let i = 0; i < tries; i++) {
    if (i) await pause();
    try {
      const s = await read();
      if (!waits(s)) {
        if (routerSet(s, conn)) return;
        throw new ApiError(409, "changes", "the settings were taken back: nothing was changed");
      }
      if (!s.applying) await confirm();
    } catch (e) {
      last = e;
    }
  }
  throw last;
}
