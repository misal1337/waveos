// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/** The versions the kernel's own line names: Linux, and the Buildroot that made it. */
export function madeOf(line: string | undefined): {
  linux: string | null;
  buildroot: string | null;
} {
  return {
    linux: /Linux version (\S+)/.exec(line ?? "")?.[1] ?? null,
    buildroot: /Buildroot ([\w.-]+)/.exec(line ?? "")?.[1] ?? null,
  };
}
