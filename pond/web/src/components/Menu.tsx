// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * A button of the header and the menu under it. It keeps by itself whether it
 * is open: daisyUI's dropdown opens as its button takes the focus, and Safari,
 * on an iPhone as on a Mac, gives a button that is tapped or clicked none.
 * A choice, a tap elsewhere, Escape or the focus moving on shuts it.
 */

import { type ReactNode, useEffect, useRef, useState } from "react";

export function Menu({
  label,
  title,
  face,
  square = false,
  width,
  children,
}: {
  label: string;
  title?: string;
  /** What the button shows. */
  face: ReactNode;
  square?: boolean;
  /** The menu's width, a class. */
  width: string;
  /** The entries, each a li. */
  children: ReactNode;
}) {
  const [open, setOpen] = useState(false);
  const box = useRef<HTMLDivElement>(null);
  const button = useRef<HTMLButtonElement>(null);

  useEffect(() => {
    if (!open) return;
    const outside = (e: Event) => {
      if (!box.current?.contains(e.target as Node)) setOpen(false);
    };
    const key = (e: KeyboardEvent) => {
      if (e.key !== "Escape") return;
      setOpen(false);
      button.current?.focus();
    };
    document.addEventListener("pointerdown", outside);
    document.addEventListener("focusin", outside);
    document.addEventListener("keydown", key);
    return () => {
      document.removeEventListener("pointerdown", outside);
      document.removeEventListener("focusin", outside);
      document.removeEventListener("keydown", key);
    };
  }, [open]);

  return (
    <div ref={box} className={`dropdown dropdown-end ${open ? "dropdown-open" : "dropdown-close"}`}>
      <button
        ref={button}
        type="button"
        className={`btn btn-ghost btn-sm touch-manipulation ${square ? "btn-square" : "gap-1"}`}
        aria-label={label}
        aria-expanded={open}
        title={title}
        onClick={() => setOpen((x) => !x)}
      >
        {face}
      </button>
      {/* biome-ignore lint/a11y/useKeyWithClickEvents: a key on an entry is a click of it */}
      <ul
        className={`menu dropdown-content z-30 mt-2 rounded-box border border-base-300 bg-base-100 p-1 ${width}`}
        onClick={(e) => {
          if ((e.target as Element).closest("button, a")) setOpen(false);
        }}
      >
        {children}
      </ul>
    </div>
  );
}
