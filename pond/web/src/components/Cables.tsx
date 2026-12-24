// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The two cables of the ONU, under its picture: the fibre to the provider at
 * the left and the LAN to the router at the right. The traffic runs along
 * them as grains of light, down in green and up in blue, more and faster
 * with the rate; a cable without a link is a dashed line. The grains stand
 * still for a reader who asked for less motion, and stop in a hidden tab.
 */

import { useEffect, useRef } from "react";

const W = 280;
const H = 64;
const WIDTH = 9;
const MAX = 150;

type Point = [number, number];

/* From each end to the ONU: the provider's, then the router's. */
const FIBRE: Point[] = [
  [26, H],
  [26, 16],
  [122, 52],
  [122, 0],
];
const LAN: Point[] = [
  [158, 0],
  [158, 52],
  [254, 16],
  [254, H],
];

/** The place on a cable at @t, 0 to 1, @off pixels to its side. */
export function along(c: Point[], t: number, off: number): Point {
  const [a, b, d, e] = c as [Point, Point, Point, Point];
  const u = 1 - t;
  const at = (i: 0 | 1) =>
    u * u * u * a[i] + 3 * u * u * t * b[i] + 3 * u * t * t * d[i] + t * t * t * e[i];
  const slope = (i: 0 | 1) =>
    3 * u * u * (b[i] - a[i]) + 6 * u * t * (d[i] - b[i]) + 3 * t * t * (e[i] - d[i]);
  const dx = slope(0);
  const dy = slope(1);
  const n = Math.hypot(dx, dy) || 1;
  return [at(0) - (dy / n) * off, at(1) + (dx / n) * off];
}

/** How busy a rate looks, 0 to 1: a step for each tenfold from 10 kb/s to 1 Gb/s. */
export const busy = (bps: number) =>
  bps < 1e4 ? 0 : Math.min(1, 0.15 + (Math.log10(bps) - 4) * 0.17);

/* The grains, each with a place, a side and a pace of its own, for good. */
const GRAINS = Array.from({ length: MAX }, (_, i) => ({
  t: (i * 0.618) % 1,
  off: (((i * 0.382 * 7) % 1) - 0.5) * (WIDTH - 2),
  pace: 0.75 + ((i * 0.27) % 1) * 0.5,
}));

export function Cables({
  fibre,
  lan,
  up = 0,
  down = 0,
}: {
  fibre: boolean;
  lan: boolean;
  up?: number;
  down?: number;
}) {
  const canvas = useRef<HTMLCanvasElement>(null);
  const now = useRef({ fibre, lan, up, down });
  now.current = { fibre, lan, up, down };
  useEffect(() => {
    const c = canvas.current;
    const g = c?.getContext("2d");
    if (!c || !g) return;
    const still = matchMedia("(prefers-reduced-motion: reduce)");
    const clock = { up: 0, down: 0, last: performance.now() };
    let frame = 0;
    const draw = (time: number) => {
      frame = requestAnimationFrame(draw);
      const dt = Math.min(0.1, (time - clock.last) / 1000);
      clock.last = time;
      const s = now.current;
      const load = { up: busy(s.up), down: busy(s.down) };
      if (!still.matches) {
        clock.up += dt * (0.12 + load.up * 0.5);
        clock.down += dt * (0.12 + load.down * 0.5);
      }
      const scale = devicePixelRatio || 1;
      if (c.width !== Math.round(W * scale)) {
        c.width = Math.round(W * scale);
        c.height = Math.round(H * scale);
      }
      const css = getComputedStyle(c);
      const ink = {
        up: css.getPropertyValue("--color-up"),
        down: css.getPropertyValue("--color-down"),
      };
      g.setTransform(scale, 0, 0, scale, 0, 0);
      g.clearRect(0, 0, W, H);
      for (const [cable, on] of [
        [FIBRE, s.fibre],
        [LAN, s.lan],
      ] as const) {
        const [a, b, d, e] = cable as [Point, Point, Point, Point];
        g.beginPath();
        g.moveTo(...a);
        g.bezierCurveTo(...b, ...d, ...e);
        g.strokeStyle = on ? ink.up : css.color;
        g.globalAlpha = on ? 0.16 : 0.3;
        g.lineWidth = on ? WIDTH : 1.5;
        g.setLineDash(on ? [] : [4, 4]);
        g.stroke();
        if (!on) continue;
        for (const way of ["down", "up"] as const) {
          const n = Math.round(load[way] * MAX);
          g.fillStyle = ink[way];
          for (const p of GRAINS.slice(0, n)) {
            /* Both cables run from the provider to the router, as "down" does. */
            const t = (p.t + clock[way] * p.pace) % 1;
            const [x, y] = along(cable, way === "down" ? t : 1 - t, p.off);
            g.globalAlpha = 0.9 * Math.min(1, t * 8, (1 - t) * 8);
            g.fillRect(x - 0.7, y - 0.7, 1.4, 1.4);
          }
        }
      }
      g.globalAlpha = 1;
    };
    frame = requestAnimationFrame(draw);
    return () => cancelAnimationFrame(frame);
  }, []);
  return (
    <div aria-hidden="true">
      <canvas ref={canvas} className="block h-16 w-[280px] text-base-content" />
    </div>
  );
}
