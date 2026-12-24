// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * Who puts the operator's VLAN on the router's traffic (ADR 0023): the stick,
 * with the VLAN it finds itself or one a person sets, or the router, while
 * the stick passes every tag through. The SFP port's PVID says it: a
 * service's VLAN, or the management VLAN's, as on a new stick. A change
 * holds at once: the panel answers untagged with each of the three.
 */

import { Search } from "lucide-react";
import { useState } from "react";
import { useMgmt, usePvidChange, useSfpPvid } from "../api/config";
import { useLive } from "../api/live";
import type { SfpPvid } from "../api/types";
import { Field, SaveState, useChangeState } from "../components/Field";
import { QueryState } from "../components/Read";
import { Card } from "../components/ui";
import { type Key, useI18n } from "../i18n";
import { lans } from "../lib/state";
import { routing, type TagMode, tagMode } from "../lib/vlans";

/** What the stick's own search for the operator's VLAN says. */
const AUTO_STATE = {
  wait: "vlan.autoWait",
  none: "vlan.autoNone",
  set: "vlan.autoSet",
  untagged: "vlan.autoUntagged",
  several: "vlan.autoSeveral",
  tagged: "vlan.autoTagged",
  paused: "vlan.autoPaused",
} as const satisfies Record<string, Key>;

const CHOICES = [
  { id: "auto", label: "vlan.auto", hint: "vlan.autoHint" },
  { id: "router", label: "vlan.router", hint: "vlan.routerHint" },
  { id: "own", label: "vlan.own", hint: "vlan.ownHint" },
] as const satisfies { id: TagMode; label: Key; hint: Key }[];

/** A VLAN of the operator's, and what it is for. */
const KIND = {
  internet: "vlan.foundInternet",
  voice: "vlan.foundVoice",
  tv: "vlan.foundTv",
} as const satisfies Record<string, Key>;

/** What is in force, in a sentence. */
function useNow() {
  const { t } = useI18n();
  return (p: SfpPvid, mode: TagMode) => {
    const found = p.found
      .filter((f) => f.kind === "internet" && f.vlan !== 1)
      .map((f) => f.vlan)
      .join(", ");
    if (mode === "auto")
      return t(AUTO_STATE[p.auto?.state ?? "wait"], {
        vlan: p.pvid,
        vlans: p.auto?.vlans.join(", ") ?? "",
      });
    if (mode === "own")
      return p.pvid === 1 ? t("vlan.noneNow") : t("vlan.ownNow", { vlan: p.pvid });
    return found ? t("vlan.routerNowFound", { vlans: found }) : t("vlan.routerNow");
  };
}

export function VlanCard() {
  const { t } = useI18n();
  const mgmt = useMgmt();
  const pvid = useSfpPvid();
  const change = usePvidChange();
  const state = useChangeState(change);
  const now = useNow();
  const router = routing(lans(useLive().data));
  const p = pvid.data;
  const own = mgmt.data?.vlan;
  const [pick, setPick] = useState<TagMode | null>(null);
  const [typed, setTyped] = useState<string | null>(null);
  const [detect, setDetect] = useState<"no" | "busy" | "done" | "failed">("no");

  const mode = p && own != null ? tagMode(p, own) : null;
  const chosen = pick ?? mode;
  const found = (p?.found ?? []).filter((f) => f.vlan !== 1);
  const services = found.filter((f) => f.kind === "internet").length;
  const value = (typed ?? (p && p.pvid !== own && p.pvid !== 1 ? String(p.pvid) : "")).trim();
  const valid =
    /^\d{1,4}$/.test(value) &&
    ((+value >= 2 && +value <= 4094 && +value !== own) || (mode === "own" && +value === p?.pvid));
  const changed = chosen !== mode || (chosen === "own" && +value !== p?.pvid);

  const runDetect = async () => {
    setDetect("busy");
    setDetect((await pvid.refetch()).isError ? "failed" : "done");
  };

  const save = () => {
    const done = {
      onSuccess: () => {
        setPick(null);
        setTyped(null);
      },
    };
    const to = chosen === "own" ? +value : own;
    if (chosen === "auto") change.mutate({ AUTO: "on" }, done);
    else change.mutate({ SET: String(to) }, done);
  };

  return (
    <Card title={t("vlan.title")}>
      <QueryState reads={[pvid, mgmt]}>
        {() =>
          p &&
          mode && (
            <div className="grid gap-4">
              <p role="status" className="text-base font-medium">
                {router ? t("vlan.routing") : now(p, mode)}
              </p>
              <div className="flex flex-wrap items-center gap-2">
                <button
                  type="button"
                  className="btn btn-sm"
                  disabled={detect === "busy"}
                  onClick={runDetect}
                >
                  <Search className="size-4" />
                  {t(detect === "busy" ? "vlan.detecting" : "vlan.detect")}
                </button>
                {detect === "done" &&
                  found.map((f) =>
                    f.vlan === p.pvid || f.kind === "voice" ? (
                      /* Nothing to choose: a label, not a button that is off. */
                      <span
                        key={f.vlan}
                        className={`badge h-8 text-sm ${f.vlan === p.pvid ? "badge-soft badge-success" : "badge-ghost"}`}
                      >
                        {t(f.vlan === p.pvid ? "vlan.foundInUse" : KIND[f.kind], { vlan: f.vlan })}
                      </span>
                    ) : (
                      <button
                        key={f.vlan}
                        type="button"
                        className="btn btn-sm"
                        onClick={() => {
                          setPick("own");
                          setTyped(String(f.vlan));
                        }}
                      >
                        {/* Of several, which one is the internet's is not known. */}
                        {f.kind === "internet" && services > 1
                          ? `VLAN ${f.vlan}`
                          : t(KIND[f.kind], { vlan: f.vlan })}
                      </button>
                    ),
                  )}
                <span
                  role="status"
                  className="min-w-0 flex-1 basis-64 text-xs text-base-content/70"
                >
                  {detect === "failed"
                    ? t("vlan.detectFailed")
                    : detect === "done"
                      ? t(found.length ? "vlan.detectFound" : "vlan.detectNone")
                      : t("vlan.detectHint")}
                </span>
              </div>
              <div role="radiogroup" aria-label={t("vlan.title")} className="grid gap-2">
                {CHOICES.map((c) => (
                  <div
                    key={c.id}
                    className={`grid gap-3 rounded-box border px-3 py-2.5 ${chosen === c.id ? "border-primary bg-primary/5" : "border-base-300"}`}
                  >
                    <label className="flex cursor-pointer items-start gap-3">
                      <input
                        type="radio"
                        name="tagging"
                        className="radio radio-sm radio-primary mt-0.5"
                        checked={chosen === c.id}
                        onChange={() => setPick(c.id)}
                      />
                      <span className="grid gap-0.5">
                        <span className="text-sm font-medium">{t(c.label)}</span>
                        <span className="text-xs text-base-content/70">{t(c.hint)}</span>
                      </span>
                    </label>
                    {c.id === "own" && chosen === "own" && (
                      <div className="pl-8">
                        <div className="w-40">
                          <Field
                            label="VLAN"
                            hint=""
                            inputMode="numeric"
                            value={value}
                            onInput={(e) => setTyped(e.currentTarget.value)}
                            error={
                              value !== "" && !valid
                                ? t("vlan.rule", { own: own ?? "" })
                                : undefined
                            }
                          />
                        </div>
                      </div>
                    )}
                  </div>
                ))}
              </div>
              <div className="flex flex-wrap items-center gap-3">
                <button
                  type="button"
                  className="btn btn-primary btn-sm"
                  disabled={!changed || (chosen === "own" && !valid) || change.isPending}
                  onClick={save}
                >
                  {t("vlan.save")}
                </button>
                <SaveState {...state} />
              </div>
              <p className="text-xs text-base-content/70">{t("vlan.voice")}</p>
            </div>
          )
        }
      </QueryState>
    </Card>
  );
}
