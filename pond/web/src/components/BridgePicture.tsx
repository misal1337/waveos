// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * Bridge mode as a picture: the operator, a bridge, the router. Drawn in
 * vectors, so it is sharp at every size and scaling.
 */

import { Globe, Router } from "lucide-react";
import type { ReactNode } from "react";
import { useI18n } from "../i18n";

/* The colours of a real one: orange-red steel, a grey deck, concrete piers. */
const STEEL = "#e0533a";
const HANGER = "#b8442f";
const DECK = "#8c99aa";
const EDGE = "#6b7789";
const CONCRETE = "#b9c0ca";

/* The towers' middles, and the deck's upper edge. */
const TOWERS = [66, 174];
const DECK_Y = 66;

/* The main cable's height at @x: a parabola between the towers, half of one to each bank. */
function cable(x: number): number {
  const [a, b] = TOWERS as [number, number];
  if (x >= a && x <= b) return 12 + 43 * (1 - ((x - 120) / 54) ** 2);
  const off = x < a ? x / a : (240 - x) / (240 - b);
  return 12 + 46 * (1 - off ** 2);
}

const HANGERS = Array.from({ length: 21 }, (_, i) => 12 + i * 10.8).filter((x) =>
  TOWERS.every((t) => Math.abs(x - t) > 6),
);
const CABLE = Array.from({ length: 81 }, (_, i) => `${i * 3},${cable(i * 3).toFixed(1)}`).join(" ");

function Suspension() {
  return (
    <svg viewBox="0 0 240 100" className="h-auto w-full max-w-60" aria-hidden="true">
      {HANGERS.map((x) => (
        <line key={x} x1={x} x2={x} y1={cable(x)} y2={DECK_Y} stroke={HANGER} strokeWidth={1.8} />
      ))}
      <polyline
        points={CABLE}
        fill="none"
        stroke={STEEL}
        strokeWidth={3.6}
        strokeLinecap="round"
        strokeLinejoin="round"
      />
      {TOWERS.map((x) => (
        <g key={x}>
          <path d={`M${x - 11} 97l3-18h16l3 18z`} fill={CONCRETE} />
          {/* Two legs, joined by three beams. */}
          <path
            d={`M${x - 6} 80V7M${x + 6} 80V7`}
            stroke={STEEL}
            strokeWidth={4}
            strokeLinecap="round"
          />
          <path
            d={`M${x - 6} 12h12M${x - 6} 29h12M${x - 6} 47h12`}
            stroke={STEEL}
            strokeWidth={4}
          />
        </g>
      ))}
      <rect x={0} y={DECK_Y} width={240} height={5} rx={1} fill={DECK} />
      <rect x={0} y={DECK_Y + 5} width={240} height={3} rx={1} fill={EDGE} />
    </svg>
  );
}

function End({ icon, label }: { icon: ReactNode; label: string }) {
  return (
    <span className="grid shrink-0 justify-items-center gap-1 text-sm font-semibold">
      {icon}
      {label}
    </span>
  );
}

export function BridgePicture() {
  const { t } = useI18n();
  return (
    <div className="flex items-center justify-between gap-3 py-1">
      <End
        icon={<Globe className="size-9 text-info" strokeWidth={1.5} />}
        label={t("overview.isp")}
      />
      <span className="flex min-w-0 flex-1 justify-center">
        <Suspension />
      </span>
      <End
        icon={<Router className="size-9 text-info" strokeWidth={1.5} />}
        label={t("overview.router")}
      />
    </div>
  );
}
