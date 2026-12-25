// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { useId } from "react";

/* The mark of WaveOS, three waves, blue for the most part and turquoise at their end. */
export function WaveLogo({ className = "size-6" }: { className?: string }) {
  const id = useId();
  return (
    <svg
      viewBox="0 0 24 24"
      fill="none"
      stroke={`url(#${id})`}
      strokeWidth="2.4"
      strokeLinecap="round"
      aria-hidden="true"
      className={className}
    >
      <linearGradient id={id} gradientUnits="userSpaceOnUse" x1="2" y1="5" x2="22" y2="19">
        <stop offset="0" stopColor="#1f6feb" />
        <stop offset="0.55" stopColor="#1c86e8" />
        <stop offset="1" stopColor="#17b8d0" />
      </linearGradient>
      <path d="M2.5 7c3.2-3.2 6.3-3.2 9.5 0s6.3 3.2 9.5 0" />
      <path d="M2.5 12.5c3.2-3.2 6.3-3.2 9.5 0s6.3 3.2 9.5 0" />
      <path d="M2.5 18c3.2-3.2 6.3-3.2 9.5 0s6.3 3.2 9.5 0" />
    </svg>
  );
}
