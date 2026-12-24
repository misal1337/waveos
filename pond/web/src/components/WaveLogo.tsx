// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* The mark of WaveOS, three waves, in the colour of the text around it. */
export function WaveLogo({ className = "size-6" }: { className?: string }) {
  return (
    <svg
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeWidth="2.4"
      strokeLinecap="round"
      aria-hidden="true"
      className={className}
    >
      <path d="M2.5 7c3.2-3.2 6.3-3.2 9.5 0s6.3 3.2 9.5 0" />
      <path d="M2.5 12.5c3.2-3.2 6.3-3.2 9.5 0s6.3 3.2 9.5 0" />
      <path d="M2.5 18c3.2-3.2 6.3-3.2 9.5 0s6.3 3.2 9.5 0" />
    </svg>
  );
}
