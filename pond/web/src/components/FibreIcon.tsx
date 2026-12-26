// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* An optical cable: its strands fanned out, with the light at their ends. */
export function FibreIcon({
  className = "size-4",
  strokeWidth = 2,
}: {
  className?: string;
  strokeWidth?: number;
}) {
  return (
    <svg
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeWidth={strokeWidth}
      strokeLinecap="round"
      strokeLinejoin="round"
      aria-hidden="true"
      className={className}
    >
      <path d="M8.5 22v-6h7v6" />
      <path d="M12 16V6.5" />
      <path d="M9.5 16c0-5-5.5-3.5-5.5-8" />
      <path d="M14.5 16c0-5 5.5-3.5 5.5-8" />
      <circle cx="12" cy="4" r="1.5" fill="currentColor" />
      <circle cx="4" cy="5.5" r="1.5" fill="currentColor" />
      <circle cx="20" cy="5.5" r="1.5" fill="currentColor" />
    </svg>
  );
}
