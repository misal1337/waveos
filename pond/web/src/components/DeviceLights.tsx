// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The ONU's picture with its lights as they are now: the host's link at the
 * top, the received light in three bars, and the power. The picture has all
 * of them lit, so each is covered in the colour of the case and drawn anew.
 */

import { useEffect, useState } from "react";
import { useLive, useTraffic } from "../api/live";
import picture from "../assets/wave-fiber.webp";
import { dbm } from "../lib/format";
import { type Lamp, ponLights } from "../lib/lights";
import { fibre, hostLink } from "../lib/state";

const COLOUR: Record<Lamp, string> = { off: "#2b2b2c", white: "#ffffff", red: "#ff3b30" };
/* The lowest bar first, in the picture's 360 by 360. */
const BAR_Y = [233, 219.6, 206.2] as const;

const glow = (lamp: Lamp) =>
  lamp === "off" ? undefined : { filter: `drop-shadow(0 0 2px ${COLOUR[lamp]})` };

/* The light dims for a moment, at random, 6 to 20 seconds apart. */
const BLINK_MS = 180;
const nextBlink = () => 6000 + Math.random() * 14000;

/** Whether the light is dimmed now; never while @busy is false. */
function useBlink(busy: boolean): boolean {
  const [dim, setDim] = useState(false);
  useEffect(() => {
    if (!busy) return;
    let id: ReturnType<typeof setTimeout>;
    const lit = () => {
      setDim(false);
      id = setTimeout(dimmed, nextBlink());
    };
    const dimmed = () => {
      setDim(true);
      id = setTimeout(lit, BLINK_MS);
    };
    id = setTimeout(dimmed, nextBlink());
    return () => {
      clearTimeout(id);
      setDim(false);
    };
  }, [busy]);
  return dim;
}

export function DeviceLights({ className }: { className: string }) {
  const { data: live, isError } = useLive();
  const now = useTraffic().at(-1);
  /* An ONU that does not answer shows nothing. */
  const on = !!live && !isError;
  /* The light itself, as the ONU's own lights go by it, alarm or not. */
  const phases = ponLights(on ? { ...fibre(live), rxDbm: dbm(live.optics?.rx_power_uw) } : null);
  const link = on && hostLink(live).up;
  const busy = link && !!now && now.lanUp + now.lanDown > 0;
  const dim = useBlink(busy);
  const eth = COLOUR[link ? "white" : "off"];
  const power: Lamp = on ? "white" : "off";

  return (
    <span className={`relative block ${className}`}>
      <img src={picture} alt="Wave Fiber" className="size-full" />
      <svg viewBox="0 0 360 360" className="absolute inset-0 size-full" aria-hidden="true">
        <g fill="#1f1f1f">
          <rect x="165" y="160" width="30" height="22" />
          <rect x="165" y="200" width="30" height="43" />
          <rect x="165" y="260" width="30" height="31" fill="#212121" />
        </g>
        <g
          opacity={dim ? 0.35 : undefined}
          style={glow(link ? "white" : "off")}
          fill="none"
          stroke={eth}
          strokeWidth="2"
          strokeLinecap="round"
          strokeLinejoin="round"
        >
          <path d="m176 166.8-4 4.2 4 4.2M183 166.8l4 4.2-4 4.2" />
          <path d="M176.4 171h.01M179.5 171h.01M182.6 171h.01" />
        </g>
        {phases.map((bars, i) => (
          <g
            // biome-ignore lint/suspicious/noArrayIndexKey: the two pictures have no other name
            key={i}
            className={phases.length > 1 ? `lamp-turn-${i}` : undefined}
          >
            {bars.map((lamp, n) => (
              <rect
                key={BAR_Y[n]}
                x="171.6"
                y={BAR_Y[n]}
                width="16"
                height="3.6"
                rx="1.8"
                fill={COLOUR[lamp]}
                style={glow(lamp)}
              />
            ))}
          </g>
        ))}
        <g
          fill="none"
          stroke={COLOUR[power]}
          strokeWidth="2.4"
          strokeLinecap="round"
          style={glow(power)}
        >
          <path d="M179.6 266.4v8.4M174.4 271.2a7.6 7.6 0 1 0 10.4 0" />
        </g>
      </svg>
    </span>
  );
}
