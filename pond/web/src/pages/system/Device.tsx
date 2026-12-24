// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>

/*
 * System, Device: the stick itself, its model, since when it runs and what
 * became of its settings, its name and the name the panel shows for the
 * system; its clock, the time it reads and where that comes from; its last
 * restart, and why when the kernel met an error; and its maintenance, a
 * report of every figure and a restart. The software it runs is under
 * Software, and every way into it under Access.
 */

import { zodResolver } from "@hookform/resolvers/zod";
import { useQueryClient } from "@tanstack/react-query";
import {
  Check,
  Clock as ClockIcon,
  Download,
  FileText,
  Pause,
  Play,
  RotateCcw,
  RotateCw,
  Trash2,
  Upload,
} from "lucide-react";
import { useEffect, useRef, useState } from "react";
import { useForm } from "react-hook-form";
import { request } from "../../api/client";
import {
  downloadConfig,
  restoreConfig,
  useClock,
  useCrash,
  useCrashClear,
  useHostnameChange,
  useLogs,
  useProductChange,
  useRestart,
  useFactoryReset,
} from "../../api/config";
import { schema } from "../../api/gen/pond";
import { useLive } from "../../api/live";
import { useConfirm } from "../../components/Confirm";
import { Field, SaveState, useChangeState } from "../../components/Field";
import { Page } from "../../components/Page";
import { QueryNote } from "../../components/Read";
import { Badge, Card, Facts } from "../../components/ui";
import { type Key, useI18n } from "../../i18n";
import { clockState, offsetText, ppmText, sourceKey, spanText, stale } from "../../lib/clock";
import {
  consoleRecord,
  crashLine,
  crashText,
  crashWhen,
  kernelRecord,
  lastLines,
} from "../../lib/crash";
import { hasWebCrypto, isEncryptedBackup } from "../../lib/backupCrypto";
import { duration, localDateTime, utcTooltip } from "../../lib/format";
import { DEFAULT_PRODUCT, PRODUCT_MAX, productField, productSlug } from "../../lib/product";
import { reason } from "../../lib/read";
import { z } from "../../lib/schemas";
import type { Tone } from "../../lib/state";
import { Columns, Hint, Pair, Stack } from "./shared";

const STORE: Record<string, [Key, Tone]> = {
  loaded: ["system.stored", "good"],
  saved: ["system.stored", "good"],
  defaults: ["system.defaults", "warn"],
  failed: ["system.storeFailed", "bad"],
  none: ["system.storeFailed", "bad"],
};

function HostnameForm({ name }: { name: string }) {
  const { t } = useI18n();
  const change = useHostnameChange();
  const state = useChangeState(change);
  const schema = z.object({
    name: z
      .string()
      .check(
        z.trim(),
        z.regex(/^(?=.{1,63}$)[a-zA-Z0-9]([a-zA-Z0-9-]*[a-zA-Z0-9])?$/, t("system.hostnameRule")),
      ),
  });
  type Values = z.infer<typeof schema>;
  const form = useForm<Values>({ resolver: zodResolver(schema), defaultValues: { name } });
  const { errors, isDirty } = form.formState;
  useEffect(() => {
    if (!form.formState.isDirty) form.reset({ name });
  }, [name, form]);
  return (
    <form
      onSubmit={form.handleSubmit((v) =>
        change.mutate({ HOSTNAME: v.name }, { onSuccess: () => form.reset(v) }),
      )}
      noValidate
      className="grid gap-3"
    >
      <Field
        label={t("system.hostname")}
        hint={t("system.hostnameHint")}
        error={errors.name?.message}
        {...form.register("name")}
      />
      <div className="flex flex-wrap items-center gap-3">
        <button
          type="submit"
          className="btn btn-primary btn-sm"
          disabled={!isDirty || change.isPending}
        >
          {t("internet.save")}
        </button>
        <SaveState {...state} />
      </div>
    </form>
  );
}

/*
 * The name the panel shows for the system, a setting of the stick's: empty
 * brings back BuchOS. The hint shows how the files the stick hands out are
 * named with what is typed. The field is "product", as the hostname's
 * beside it is "name": a field's name is its input's id.
 */
function ProductForm({ name }: { name: string }) {
  const { t } = useI18n();
  const change = useProductChange();
  const state = useChangeState(change);
  const schema = z.object({
    product: productField(t("system.productRule", { max: PRODUCT_MAX })),
  });
  type Values = z.infer<typeof schema>;
  const form = useForm<Values>({
    resolver: zodResolver(schema),
    defaultValues: { product: name },
  });
  const { errors, isDirty } = form.formState;
  const typed = (form.watch("product") ?? "").trim();
  useEffect(() => {
    if (!form.formState.isDirty) form.reset({ product: name });
  }, [name, form]);
  return (
    <form
      onSubmit={form.handleSubmit((v) =>
        change.mutate(
          { PRODUCT_NAME: v.product },
          { onSuccess: () => form.reset({ product: v.product || DEFAULT_PRODUCT }) },
        ),
      )}
      noValidate
      className="grid gap-3"
    >
      <Field
        label={t("system.product")}
        hint={t("system.productHint", { slug: productSlug(typed || DEFAULT_PRODUCT) })}
        error={errors.product?.message}
        {...form.register("product")}
      />
      <div className="flex flex-wrap items-center gap-3">
        <button
          type="submit"
          className="btn btn-primary btn-sm"
          disabled={!isDirty || change.isPending}
        >
          {t("internet.save")}
        </button>
        <SaveState {...state} />
      </div>
    </form>
  );
}

/* The stick: its model, since when it runs, its settings, its names. */
function DeviceCard() {
  const { t, lang } = useI18n();
  const { data: live } = useLive();
  const store = live?.settings.store ? STORE[live.settings.store] : undefined;
  const up = live?.uptime.up_s;
  /* Since when, by this browser's clock, which is set where the stick's may not be. */
  const since =
    up != null
      ? new Intl.DateTimeFormat(lang, { dateStyle: "medium", timeStyle: "short" }).format(
          Date.now() - up * 1000,
        )
      : null;
  return (
    <Card title={t("system.device")}>
      <Facts
        rows={[
          [t("system.model"), live?.model ?? "–"],
          [
            t("system.uptime"),
            since ? (
              <span key="up" className="grid">
                <span>{since}</span>
                <span className="text-xs font-normal text-base-content/70">
                  {t("system.upFor", { span: duration(up, lang) })}
                </span>
              </span>
            ) : (
              "–"
            ),
          ],
          [
            t("system.settingsStore"),
            store ? (
              <Badge key="store" tone={store[1]}>
                {t(store[0])}
              </Badge>
            ) : (
              t("system.unknown")
            ),
          ],
        ]}
      />
      {live?.hostname != null ? (
        <HostnameForm name={live.hostname} />
      ) : (
        <Hint>{t("system.hostnameUnavailable")}</Hint>
      )}
      {live?.product != null ? (
        <ProductForm name={live.product} />
      ) : (
        <Hint>{t("system.productUnavailable")}</Hint>
      )}
    </Card>
  );
}

/*
 * The stick's clock: the time it reads, the source that sets it and how near
 * it is, and what each source the daemon asks last gave.
 */
function ClockCard() {
  const { t, lang } = useI18n();
  const clock = useClock();
  const queryClient = useQueryClient();
  const [syncing, setSyncing] = useState(false);
  const [synced, setSynced] = useState(false);
  const c = clock.data;
  const when = (s: number) =>
    new Intl.DateTimeFormat(lang, { dateStyle: "medium", timeStyle: "short" }).format(s * 1000);
  if (!c)
    return (
      <Card title={t("system.clock")}>
        <QueryNote reads={clock} />
      </Card>
    );
  const [state, tone] = clockState(c);
  const inUse = c.source != null && c.source !== "none" && !stale(c);
  return (
    <Card title={t("system.clock")}>
      <QueryNote reads={clock} />
      <Facts
        rows={[
          [
            t("system.clockTime"),
            <span key="time" className="flex items-center gap-3">
              <span>{when(c.now_s)}</span>
              <button
                type="button"
                className={`btn btn-xs ${synced ? "btn-success" : "btn-outline"} gap-1`}
                disabled={syncing}
                title={t("system.clockSyncBrowser")}
                onClick={async () => {
                  setSyncing(true);
                  try {
                    await request("/api/system/time", {
                      time: Math.floor(Date.now() / 1000),
                    });
                    setSynced(true);
                    setTimeout(() => setSynced(false), 2500);
                    await queryClient.refetchQueries({ queryKey: ["clock"] });
                  } catch (e) {
                    console.error("Clock sync error:", e);
                  } finally {
                    setSyncing(false);
                  }
                }}
              >
                {synced ? <Check className="size-3 text-success-content" /> : <ClockIcon className="size-3" />}
                {synced ? t("system.clockSynced") : t("system.clockSyncBrowser")}
              </button>
            </span>,
          ],
          [
            t("system.clockState"),
            <Badge key="state" tone={tone}>
              {t(state)}
            </Badge>,
          ],
          [t("system.clockSource"), t(sourceKey(c))],
          inUse && [t("system.clockOffset"), offsetText(c.offset_ns, lang)],
          c.freq_ppb != null && [t("system.clockFreq"), ppmText(c.freq_ppb, lang)],
          c.ptp && [
            t("system.clockPtp"),
            c.ptp.master
              ? t("system.clockPtpMaster", {
                  master: c.ptp.master,
                  via: c.ptp.via === "udp" ? "UDP" : "L2",
                  delay: spanText(c.ptp.delay_ns, lang),
                })
              : t("system.clockPtpNone", { iface: c.ptp.interface ?? "–" }),
          ],
          c.ptp?.stamps && [
            t("system.clockStamps"),
            c.ptp.stamps === "hardware"
              ? t("system.clockStampsHw", {
                  freq: ppmText(c.ptp.phc_freq_ppb, lang),
                  offset: offsetText(c.ptp.sys_phc_offset_ns, lang),
                })
              : t("system.clockStampsSw"),
          ],
          c.ntp && [
            t("system.clockNtp"),
            c.ntp.good
              ? t("system.clockNtpAnswers", {
                  server: c.ntp.server ?? "–",
                  stratum: c.ntp.stratum ?? "–",
                  delay: spanText(c.ntp.delay_ns, lang),
                })
              : t("system.clockNtpSilent", { server: c.ntp.server ?? "–" }),
          ],
          c.olt && [
            t("system.clockOlt"),
            c.olt.utc_s != null
              ? t("system.clockOltGave", { date: when(c.olt.utc_s) })
              : t("system.clockOltNone"),
          ],
        ]}
      />
      <NtpServerForm current={c.ntp_server_configured ?? c.ntp?.server ?? ""} />
      <Hint>{t("system.clockHint")}</Hint>
    </Card>
  );
}

function NtpServerForm({ current }: { current: string }) {
  const { t } = useI18n();
  const queryClient = useQueryClient();
  const [value, setValue] = useState(current);
  const [saving, setSaving] = useState(false);
  const [saved, setSaved] = useState(false);
  const [err, setErr] = useState<string | null>(null);
  const [dirty, setDirty] = useState(false);
  useEffect(() => {
    if (!dirty) setValue(current);
  }, [current, dirty]);

  const submit = async (e: React.FormEvent) => {
    e.preventDefault();
    const v = value.trim();
    if (v && !/^[A-Za-z0-9][A-Za-z0-9.:-]{0,127}$/.test(v)) {
      setErr(t("system.clockNtpServerRule"));
      return;
    }
    setErr(null);
    setSaving(true);
    try {
      await request("/api/set/clock", `NTP_SERVER=${v}\n`);
      setDirty(false);
      setSaved(true);
      setTimeout(() => setSaved(false), 2500);
      await queryClient.refetchQueries({ queryKey: ["clock"] });
    } catch (ex) {
      setErr(reason(t, ex));
    } finally {
      setSaving(false);
    }
  };

  return (
    <form onSubmit={submit} noValidate className="grid gap-2 border-t border-base-300 pt-3">
      <Field
        label={t("system.clockNtpServer")}
        hint={t("system.clockNtpServerHint")}
        error={err ?? undefined}
        placeholder="192.168.1.1"
        value={value}
        onChange={(e) => {
          setValue((e.currentTarget as HTMLInputElement).value);
          setDirty(true);
          setErr(null);
        }}
      />
      <div className="flex flex-wrap items-center gap-3">
        <button type="submit" className="btn btn-primary btn-sm" disabled={!dirty || saving}>
          {t("internet.save")}
        </button>
        {saved && (
          <span className="inline-flex items-center gap-1 text-xs text-success">
            <Check className="size-3.5" />
            {t("system.clockSynced")}
          </span>
        )}
      </div>
    </form>
  );
}

function serialToHex(s: string): string | null {
  /* Standard 12-char GPON serial: 4 ASCII vendor chars + 8 hex digits -> 16 lowercase hex chars. */
  const m = /^([A-Za-z0-9]{4})([0-9a-fA-F]{8})$/.exec(s.trim());
  const vendor = m?.[1];
  const tail = m?.[2];
  if (!vendor || !tail) return null;
  let hex = "";
  for (let i = 0; i < 4; i++) hex += vendor.charCodeAt(i).toString(16).padStart(2, "0");
  return (hex + tail).toLowerCase();
}

function redactReport(values: Record<string, unknown>): Record<string, unknown> {
  const out = structuredClone(values);
  const secrets: string[] = [];
  const hexSecrets: string[] = [];
  const collect = (v: unknown) => {
    if (typeof v === "string" && v.length >= 6) {
      secrets.push(v);
      const h = serialToHex(v);
      if (h) hexSecrets.push(h);
      if (/^[0-9a-fA-F]{16}$/.test(v.trim())) hexSecrets.push(v.trim().toLowerCase());
    }
  };

  /* Omit keys that carry host/user secrets, certificates, or LAN client lists. */
  for (const k of ["ssh", "tls", "phone", "leases", "fixed"]) {
    if (k in out) out[k] = "[REDACTED]";
  }

  /* Redact GPON identity & PLOAM/LOID credentials (and remember serial for log/OMCI scrubbing). */
  const id = out.identity as Record<string, unknown> | undefined;
  if (id && typeof id === "object") {
    for (const k of ["serial", "ploam_password", "loid", "loid_password", "mac", "equipment_id"]) {
      if (k in id && id[k]) {
        collect(id[k]);
        id[k] = "[REDACTED]";
      }
    }
  }
  const onu = out.onu as Record<string, unknown> | undefined;
  if (onu && typeof onu === "object" && "serial" in onu && onu.serial) {
    collect(onu.serial);
    onu.serial = "[REDACTED]";
  }

  /* Mask ME 256 (ONU-G) serial number (attr 3) & LOID/password (attrs 10, 11), plus ME 6 (Circuit pack) serial (attr 3). */
  const omci = out.omci as { mes?: Array<{ class?: number; attrs?: Record<string, unknown> }> } | undefined;
  if (omci?.mes && Array.isArray(omci.mes)) {
    for (const me of omci.mes) {
      if (me.class === 256 && me.attrs) {
        if (me.attrs["3"]) collect(me.attrs["3"]);
        for (const a of ["3", "10", "11"]) {
          if (a in me.attrs) me.attrs[a] = "[REDACTED]";
        }
      } else if (me.class === 6 && me.attrs && "3" in me.attrs) {
        collect(me.attrs["3"]);
        me.attrs["3"] = "[REDACTED]";
      }
    }
  }

  /* Scrub 16-hex GPON serial occurrences inside raw OMCI frame dumps (frames + boot_frames). */
  const scrubFrames = (list: unknown) => {
    if (!Array.isArray(list) || hexSecrets.length === 0) return;
    for (const f of list as Array<{ frame?: string }>) {
      if (f && typeof f.frame === "string") {
        let h = f.frame.toLowerCase();
        for (const hs of hexSecrets) h = h.split(hs).join("0000000000000000");
        f.frame = h;
      }
    }
  };
  const of = out.omci_frames as { frames?: unknown; boot_frames?: unknown } | undefined;
  if (of && typeof of === "object") {
    scrubFrames(of.frames);
    scrubFrames(of.boot_frames);
  }

  /* Mask PPPoE session usernames/secrets if present. */
  const settings = out.settings as Record<string, unknown> | undefined;
  if (settings && typeof settings === "object" && Array.isArray(settings.sessions)) {
    for (const s of settings.sessions as Array<Record<string, unknown>>) {
      if (s && typeof s === "object") {
        if ("user" in s && s.user) s.user = "[REDACTED]";
        if ("password" in s && s.password) s.password = "[REDACTED]";
      }
    }
  }

  /* Scrub collected serial/MAC strings from kernel logs. */
  if (secrets.length > 0 && Array.isArray(out.log)) {
    for (const entry of out.log as Array<{ text?: string }>) {
      if (entry && typeof entry.text === "string") {
        let txt = entry.text;
        for (const s of secrets) txt = txt.split(s).join("[REDACTED]");
        entry.text = txt;
      }
    }
  }

  return out;
}

async function report(redacted = false) {
  const ids = (await schema()).items.map((i) => i.id);
  const values: Record<string, unknown> = {};
  for (const id of ids) {
    if (redacted && ["ssh", "tls", "phone", "leases", "fixed"].includes(id)) {
      values[id] = "[REDACTED]";
      continue;
    }
    try {
      values[id] = (await request<{ value: unknown }>(`/api/get/${id}`)).value;
    } catch (e) {
      values[id] = { error: String(e) };
    }
  }
  const payload = redacted ? redactReport(values) : values;
  const blob = new Blob(
    [JSON.stringify({ taken: new Date().toISOString(), redacted, values: payload }, null, 2)],
    { type: "application/json" },
  );
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  const stamp = new Date().toISOString().slice(0, 19).replace(/[:T]/g, "-");
  a.download = redacted ? `waveos-report-redacted-${stamp}.json` : `waveos-report-${stamp}.json`;
  a.click();
  URL.revokeObjectURL(a.href);
}

/* Every record of the kernel's last words in a text file, named for the moment it is taken. */
function download(text: string) {
  const a = document.createElement("a");
  a.href = URL.createObjectURL(new Blob([text], { type: "text/plain" }));
  a.download = `stick-crash-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, "-")}.txt`;
  a.click();
  URL.revokeObjectURL(a.href);
}

/*
 * The last restart: after a kernel error, when and why, with the last lines
 * the kernel wrote; otherwise that there was none. The records, the
 * console's of the start before among them, to download and to delete.
 */
function CrashCard() {
  const { t, lang } = useI18n();
  const crash = useCrash();
  const clear = useCrashClear();
  const confirm = useConfirm();
  const c = crash.data;
  const record = kernelRecord(c);
  /* The bar over every page leads here, #crash, past the cards above on a phone. */
  return (
    <div id="crash" className="scroll-mt-20">
      <Card
        title={t("system.crash")}
        action={
          c && (
            <Badge tone={record ? "bad" : "good"}>
              {t(record ? "system.crashKernel" : "system.crashClean")}
            </Badge>
          )
        }
      >
        <QueryNote reads={crash} />
        {c && !record && (
          <p className="text-sm">
            {t(consoleRecord(c) ? "system.crashConsoleOnly" : "system.crashNone")}
          </p>
        )}
        {record && (
          <>
            <Facts
              rows={[
                [
                  t("system.crashWhen"),
                  record.time_s && record.time_s > 1_000_000_000 ? (
                    <time
                      key="crash-when"
                      dateTime={new Date(record.time_s * 1000).toISOString()}
                      title={utcTooltip(record.time_s)}
                      className="cursor-help underline decoration-dotted underline-offset-2"
                    >
                      {localDateTime(record.time_s, lang)}
                    </time>
                  ) : (
                    (crashWhen(record.time_s, lang) ?? t("system.crashNoClock"))
                  ),
                ],
                [
                  t("system.crashCause"),
                  <span key="cause" className="break-words font-mono text-xs">
                    {crashLine(record.text)}
                  </span>,
                ],
              ]}
            />
            <Pair label={t("system.crashLines")}>
              <pre className="max-h-64 overflow-auto whitespace-pre-wrap break-words rounded-box bg-base-200 p-3 font-mono text-xs">
                {lastLines(record.text, 12)}
              </pre>
            </Pair>
          </>
        )}
        {c && c.records.length > 0 && (
          <div className="flex flex-wrap gap-2">
            <button
              type="button"
              className="btn btn-sm w-fit"
              onClick={() => download(crashText(c))}
            >
              <Download className="size-4" />
              {t("system.crashDownload")}
            </button>
            <button
              type="button"
              className="btn btn-sm btn-error btn-outline w-fit"
              disabled={clear.isPending}
              onClick={() =>
                confirm.open({
                  title: t("system.crashClear"),
                  body: t("system.crashClearConfirm"),
                  action: t("system.crashClearAction"),
                  danger: true,
                  rootPassword: false,
                  run: () => clear.mutateAsync({ CLEAR: "1" }),
                })
              }
            >
              <Trash2 className="size-4" />
              {t("system.crashClear")}
            </button>
          </div>
        )}
        <Hint>{t("system.crashHint")}</Hint>
        {confirm.dialog}
      </Card>
    </div>
  );
}

/* A report of every figure, for support, and a restart, which asks first. */
function Maintenance() {
  const { t } = useI18n();
  const restart = useRestart();
  const factoryReset = useFactoryReset();
  const confirm = useConfirm();
  const [busy, setBusy] = useState(false);
  const [includeSensitive, setIncludeSensitive] = useState(false);
  /* Why the last report could not be made, or null. */
  const [failed, setFailed] = useState<unknown>(null);
  const [cfgState, setCfgState] = useState<"idle" | "ok" | "err">("idle");
  const [cfgMsg, setCfgMsg] = useState("");
  const [cfgPass, setCfgPass] = useState("");
  const fileRef = useRef<HTMLInputElement>(null);
  const cryptoOk = hasWebCrypto();
  return (
    <Card title={t("system.maintenance")}>
      <div className="grid gap-2">
        <div className="flex flex-wrap gap-2">
          <a className="btn btn-sm btn-primary w-fit" href="/api/system/diagnostics" download>
            <FileText className="size-4" />
            {t("system.diagQuick")}
          </a>
          <button
            type="button"
            className="btn btn-sm w-fit"
            disabled={busy}
            onClick={async () => {
              setBusy(true);
              setFailed(null);
              try {
                await report(!includeSensitive);
              } catch (e) {
                setFailed(e);
              } finally {
                setBusy(false);
              }
            }}
          >
            {busy ? (
              <span className="loading loading-spinner loading-xs" />
            ) : (
              <Download className="size-4" />
            )}
            {t("system.diagFull")}
          </button>
        </div>
        <label className="label w-fit cursor-pointer gap-2 py-0">
          <input
            type="checkbox"
            className="checkbox checkbox-xs"
            checked={includeSensitive}
            onChange={(e) => setIncludeSensitive(e.currentTarget.checked)}
          />
          <span className={`text-xs ${includeSensitive ? "text-warning" : "text-base-content/70"}`}>
            {t("system.diagIncludeSensitive")}
          </span>
        </label>
        <Hint>{t("system.diagHint")}</Hint>
        {failed != null && (
          <p role="alert" className="text-sm text-error">
            {t("system.notReported", { reason: reason(t, failed) })}
          </p>
        )}
      </div>
      <div className="grid gap-1.5">
        <div className="flex flex-wrap gap-2">
          <button
            type="button"
            className="btn btn-sm btn-outline w-fit"
            onClick={() =>
              confirm.open({
                title: "Backup configuration",
                body: cfgPass
                  ? "Download an AES-256-GCM encrypted .waveos backup using your passphrase. Decrypt in this panel or offline with tools/decrypt-backup.py."
                  : "Download an unencrypted .tar.gz backup (all stored settings and hardware options). Enter a passphrase below to encrypt it, or keep this file private.",
                action: cfgPass ? "Download .waveos" : "Download .tar.gz",
                danger: false,
                rootPassword: true,
                run: async (secret) => {
                  setCfgState("idle");
                  try {
                    const enc = await downloadConfig(secret, cfgPass || undefined);
                    setCfgState("ok");
                    setCfgMsg(
                      enc
                        ? "Encrypted .waveos backup downloaded."
                        : "Unencrypted .tar.gz backup downloaded.",
                    );
                  } catch (err) {
                    setCfgState("err");
                    setCfgMsg(err instanceof Error ? err.message : reason(t, err));
                    throw err;
                  }
                },
              })
            }
          >
            <Download className="size-4" />
            Backup config
          </button>
          <button
            type="button"
            className="btn btn-sm btn-outline w-fit"
            onClick={() => fileRef.current?.click()}
          >
            <Upload className="size-4" />
            Restore config
          </button>
          <input
            ref={fileRef}
            type="file"
            accept=".waveos,.reefos,.tar.gz,.tgz,.txt,application/gzip,text/plain"
            className="hidden"
            onChange={async (e) => {
              const file = e.currentTarget.files?.[0];
              e.currentTarget.value = "";
              if (!file) return;
              const head = await file.slice(0, 64).arrayBuffer();
              const needsPass = isEncryptedBackup(head);
              if (needsPass && !cfgPass) {
                setCfgState("err");
                setCfgMsg("Enter the backup passphrase first, then select the .waveos file again.");
                return;
              }
              setCfgState("idle");
              confirm.open({
                title: "Restore configuration",
                body: needsPass
                  ? `Decrypt and import "${file.name}" using your passphrase? All lines are validated before writing. Restart the ONU after restoring.`
                  : `Import settings from "${file.name}"? All lines are validated before writing. Restart the ONU after restoring.`,
                action: "Restore",
                danger: true,
                rootPassword: true,
                run: async (secret) => {
                  setCfgState("idle");
                  try {
                    await restoreConfig(file, secret, cfgPass || undefined);
                    setCfgState("ok");
                    setCfgMsg("Configuration restored. Restart the ONU to apply.");
                  } catch (err) {
                    setCfgState("err");
                    setCfgMsg(err instanceof Error ? err.message : reason(t, err));
                    throw err;
                  }
                },
              });
            }}
          />
        </div>
        {cryptoOk && (
          <input
            type="password"
            value={cfgPass}
            onInput={(e) => setCfgPass(e.currentTarget.value)}
            placeholder="Optional backup passphrase (AES-256-GCM .waveos)"
            autoComplete="new-password"
            className="input input-xs input-bordered w-full max-w-xs"
          />
        )}
        <Hint>
          {cryptoOk
            ? "Leave passphrase blank for plain .tar.gz, or set one to encrypt as .waveos (PBKDF2-SHA256 + AES-256-GCM; decryptable offline via tools/decrypt-backup.py). Also restores .tar.gz and legacy .txt."
            : "Exports or restores a .tar.gz bundle (also accepts legacy .txt). Open over HTTPS to enable AES-256-GCM .waveos encryption."}
        </Hint>
        {cfgState === "ok" && <SaveState state="ok" message={cfgMsg} />}
        {cfgState === "err" && (
          <p role="alert" className="text-sm text-error">
            {cfgMsg}
          </p>
        )}
      </div>
      <div className="grid gap-1">
        <button
          type="button"
          className="btn btn-sm btn-error btn-outline w-fit"
          disabled={restart.isPending || restart.isSuccess || factoryReset.isPending || factoryReset.isSuccess}
          onClick={() =>
            confirm.open({
              title: t("system.restart"),
              body: t("system.restartConfirm"),
              action: t("system.restartAction"),
              danger: true,
              rootPassword: false,
              run: () => restart.mutateAsync(),
            })
          }
        >
          <RotateCw className="size-4" />
          {t("system.restart")}
        </button>
        {restart.isSuccess && <SaveState state="ok" message={t("system.restarting")} />}
      </div>
      <div className="grid gap-1">
        <button
          type="button"
          className="btn btn-sm btn-error w-fit"
          disabled={restart.isPending || restart.isSuccess || factoryReset.isPending || factoryReset.isSuccess}
          onClick={() =>
            confirm.open({
              title: t("system.factoryReset"),
              body: t("system.factoryResetConfirm"),
              action: t("system.factoryResetAction"),
              danger: true,
              rootPassword: true,
              run: (secret) => factoryReset.mutateAsync({ secret }),
            })
          }
        >
          <RotateCcw className="size-4" />
          {t("system.factoryReset")}
        </button>
        <Hint>{t("system.factoryResetHint")}</Hint>
        {factoryReset.isSuccess && <SaveState state="ok" message={t("system.factoryResetting")} />}
      </div>
      {confirm.dialog}
    </Card>
  );
}

function LiveLogsCard() {
  const [live, setLive] = useState(true);
  const [channel, setChannel] = useState<"all" | "gpon" | "network" | "service" | "omci" | "system">("all");
  const [query, setQuery] = useState("");
  const logs = useLogs(live);
  const all = logs.data?.entries ?? [];
  const q = query.trim().toLowerCase();
  const filtered = all.filter(
    (e) => (channel === "all" || e.channel === channel) && (!q || e.text.toLowerCase().includes(q)),
  );

  const downloadLog = () => {
    const body = filtered.map((e) => `[${e.channel.toUpperCase()}] ${e.text}`).join("\n");
    const url = URL.createObjectURL(new Blob([body], { type: "text/plain" }));
    const a = document.createElement("a");
    a.href = url;
    a.download = `waveos-log-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, "-")}.log`;
    a.click();
    URL.revokeObjectURL(url);
  };

  const levelClass = (lvl: number) =>
    lvl <= 3 ? "text-error" : lvl === 4 ? "text-warning" : "text-base-content/90";

  const channelClass = (ch: string) =>
    ch === "gpon"
      ? "bg-info/15 text-info"
      : ch === "network"
        ? "bg-success/15 text-success"
        : ch === "service"
          ? "bg-secondary/15 text-secondary"
          : ch === "omci"
            ? "bg-warning/15 text-warning"
            : "bg-base-300 text-base-content/75";

  return (
    <Card
      title="Live PON & System Logs"
      action={
        <div className="flex items-center gap-2">
          <Badge tone={live ? "good" : "neutral"}>{live ? "Live (3s)" : "Paused"}</Badge>
          <button
            type="button"
            className="btn btn-xs btn-outline"
            onClick={() => setLive((v) => !v)}
          >
            {live ? <Pause className="size-3.5" /> : <Play className="size-3.5" />}
            {live ? "Pause" : "Resume"}
          </button>
          <button
            type="button"
            className="btn btn-xs btn-outline"
            disabled={filtered.length === 0}
            onClick={downloadLog}
          >
            <Download className="size-3.5" />
            .log
          </button>
        </div>
      }
    >
      <div className="flex flex-wrap items-center justify-between gap-2">
        <div className="flex flex-wrap gap-1.5">
          {(
            [
              ["all", "All"],
              ["gpon", "GPON / Optics"],
              ["network", "Network / LAN"],
              ["service", "Services"],
              ["omci", "OMCI"],
              ["system", "System"],
            ] as const
          ).map(([id, label]) => (
            <button
              key={id}
              type="button"
              onClick={() => setChannel(id)}
              className={`btn btn-xs ${channel === id ? "btn-primary" : "btn-ghost"}`}
            >
              {label}
            </button>
          ))}
        </div>
        <input
          type="search"
          value={query}
          onInput={(e) => setQuery(e.currentTarget.value)}
          placeholder="Filter logs…"
          className="input input-xs input-bordered w-48"
        />
      </div>
      <div className="mt-2 max-h-72 overflow-auto rounded-box bg-base-200/70 p-2.5 font-mono text-[0.8214rem] leading-relaxed">
        {filtered.length === 0 ? (
          <span className="text-base-content/60">No matching log entries.</span>
        ) : (
          filtered.map((e, idx) => (
            <div key={`${idx}-${e.text.slice(0, 24)}`} className="flex items-start gap-2 py-0.5">
              <span
                className={`mt-0.5 shrink-0 rounded px-1 text-[0.7143rem] font-semibold uppercase ${channelClass(e.channel)}`}
              >
                {e.channel}
              </span>
              <span className={`break-all ${levelClass(e.level)}`}>{e.text}</span>
            </div>
          ))
        )}
      </div>
    </Card>
  );
}

export function DevicePage() {
  const { t } = useI18n();
  return (
    <Page title={t("nav.device")} hint={t("system.deviceHint")}>
      <div className="grid gap-4">
        <Columns>
          <Stack>
            <DeviceCard />
            <CrashCard />
          </Stack>
          <Stack>
            <ClockCard />
            <Maintenance />
          </Stack>
        </Columns>
        <LiveLogsCard />
      </div>
    </Page>
  );
}
