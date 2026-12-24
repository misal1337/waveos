// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>

/*
 * The frame around every page: a section's pages as tabs at the top, the
 * sections as icons at the left (at the bottom on a phone), whether the ONU
 * answers, and the panel's own settings, kept in the browser. When the ONU
 * stops answering, the pages keep the last figures and a bar says since when.
 * A change of the settings on trial is confirmed here, whatever the page
 * (ADR 0011), and a restart after a kernel error is told here.
 */

import { Link, Outlet, useNavigate, useRouterState } from "@tanstack/react-router";
import {
  CircleAlert,
  EthernetPort,
  FileWarning,
  Fingerprint,
  Globe,
  House,
  KeyRound,
  LogOut,
  Moon,
  RotateCw,
  Settings,
  ShieldCheck,
  Sun,
  SunMoon,
  Tags,
  WifiOff,
} from "lucide-react";
import { type ComponentType, type ReactNode, useEffect, useRef, useState } from "react";
import { useSignOut } from "../api/auth";
import { AuthError, OfflineError } from "../api/client";
import { useChanges, useCrash, useRestart } from "../api/config";
import { useLive } from "../api/live";
import { type Key, useI18n } from "../i18n";
import { useCountdown } from "../lib/countdown";
import { crashLine, crashWhen, kernelRecord } from "../lib/crash";
import { clock } from "../lib/format";
import { useProductName } from "../lib/product";
import { reason } from "../lib/read";
import { THEMES, type Theme, useTheme } from "../lib/theme";
import { confirmable, trialsToConfirm } from "../lib/trial";
import { INTERNET_PAGES, useInternetCounts } from "../pages/Internet";
import { conns } from "../pages/internet/conns";
import { type Ask, Confirm } from "./Confirm";
import { FibreIcon } from "./FibreIcon";
import { Busy, Reading, Retry, useKept } from "./Read";
import { WaveLogo } from "./WaveLogo";

/** A page of a section, a tab at the top. */
interface Entry {
  to: string;
  key: Key;
}

/** A section of the panel: an icon of the menu, and its pages. */
interface Section {
  key: Key;
  icon: ComponentType<{ className?: string }>;
  pages: Entry[];
  /** At the foot of the menu. */
  foot?: boolean;
}

/* The pages of a router, which a bridge has no use for. */
const ROUTER: Entry[] = INTERNET_PAGES.filter((p) => p !== "wan").map((p) => ({
  to: `/internet/${p}`,
  key: `nav.${p}`,
}));

const NAV: Section[] = [
  { key: "nav.overview", icon: House, pages: [{ to: "/", key: "nav.overview" }] },
  { key: "nav.internet", icon: Globe, pages: [{ to: "/internet/wan", key: "nav.wan" }, ...ROUTER] },
  {
    key: "nav.vlans",
    icon: Tags,
    pages: [
      { to: "/switch/vlans", key: "nav.vlans" },
      { to: "/switch/mac", key: "nav.mac" },
    ],
  },
  {
    key: "nav.identity",
    icon: Fingerprint,
    pages: [{ to: "/operator/identity", key: "nav.identity" }],
  },
  {
    key: "nav.sfp",
    icon: EthernetPort,
    pages: [
      { to: "/switch/sfp", key: "nav.sfp" },
      { to: "/switch/stats", key: "nav.stats" },
    ],
  },
  {
    key: "nav.fibre",
    icon: FibreIcon,
    pages: [
      { to: "/switch/fibre", key: "nav.fibre" },
      { to: "/operator/services", key: "nav.services" },
      { to: "/operator/channels", key: "nav.channels" },
      { to: "/operator/phone", key: "nav.phone" },
      { to: "/operator/tv", key: "nav.tv" },
      { to: "/operator/omci", key: "nav.omci" },
    ],
  },
  {
    key: "nav.system",
    icon: Settings,
    foot: true,
    pages: [
      { to: "/system/resources", key: "nav.resources" },
      { to: "/system/software", key: "nav.software" },
      { to: "/system/device", key: "nav.device" },
      { to: "/system/panel", key: "nav.panelAccess" },
      { to: "/system/ssh", key: "nav.ssh" },
      { to: "/system/https", key: "nav.https" },
      { to: "/system/about", key: "nav.about" },
    ],
  },
];

/** The time now, again every @ms milliseconds. */
export function useNow(ms = 1000): number {
  const [now, setNow] = useState(() => Date.now());
  useEffect(() => {
    const id = setInterval(() => setNow(Date.now()), ms);
    return () => clearInterval(id);
  }, [ms]);
  return now;
}

/*
 * How long ago the stick last answered: green while the answers come as
 * often as they are asked for, amber when one is late, red when the stick
 * does not answer, or answers without its state.
 */
function LastAnswer({ now }: { now: number }) {
  const { t, lang } = useI18n();
  const live = useLive();
  const error = useKept(live)[0]?.error;
  const offline = error instanceof OfflineError;
  const failed = error != null && !offline && !(error instanceof AuthError);
  const at = live.dataUpdatedAt;
  const age = at > 0 ? Math.max(0, Math.round((now - at) / 1000)) : null;
  const ago =
    age == null
      ? null
      : new Intl.RelativeTimeFormat(lang, { numeric: "always", style: "narrow" }).format(
          -age,
          "second",
        );
  const tone =
    offline || failed
      ? "bg-error"
      : age == null
        ? "bg-base-300"
        : age > 12
          ? "bg-warning"
          : "bg-success";
  const text = offline
    ? ago
      ? t("connection.silentSince", { ago })
      : t("connection.offline")
    : ago
      ? t("connection.answered", { ago })
      : failed
        ? t("connection.noState")
        : t("connection.connecting");
  return (
    <span
      className={`flex items-center gap-1.5 text-sm ${offline ? "text-error" : "text-base-content/70"}`}
      title={at > 0 ? clock(at, lang, true) : undefined}
    >
      {offline ? (
        <WifiOff className="size-4" />
      ) : (
        <span className={`size-2 rounded-full ${tone}`} />
      )}
      <span className="tabular hidden sm:inline">{text}</span>
    </span>
  );
}

function Clock({ now }: { now: number }) {
  const { lang } = useI18n();
  return (
    <time
      dateTime={new Date(now).toISOString()}
      title={new Intl.DateTimeFormat(lang, { dateStyle: "full" }).format(now)}
      className="tabular hidden text-sm font-medium md:inline"
    >
      {clock(now, lang, true)}
    </time>
  );
}

const THEME_ICON: Record<Theme, ReactNode> = {
  system: <SunMoon className="size-4" />,
  light: <Sun className="size-4" />,
  dark: <Moon className="size-4" />,
};

/*
 * The panel's theme: the system's, light or dark, in a menu beside the
 * language's, since both are settings of this browser and not of the stick.
 * The menu opens as its button takes the focus and shuts as a choice, or
 * Escape, takes it away.
 */
function ThemeMenu() {
  const { t } = useI18n();
  const [theme, setTheme] = useTheme();
  const label = t("theme.label", { name: t(`theme.${theme}`) });
  const shut = () => (document.activeElement as HTMLElement | null)?.blur();
  return (
    // biome-ignore lint/a11y/noStaticElementInteractions: Escape from within the menu's buttons
    <div
      className="dropdown dropdown-end"
      onKeyDown={(e) => {
        if (e.key === "Escape") shut();
      }}
    >
      <button
        type="button"
        className="btn btn-ghost btn-sm btn-square"
        aria-label={label}
        title={label}
      >
        {THEME_ICON[theme]}
      </button>
      <ul className="menu dropdown-content z-30 mt-2 w-44 rounded-box border border-base-300 bg-base-100 p-1">
        {THEMES.map((x) => (
          <li key={x}>
            <button
              type="button"
              aria-pressed={x === theme}
              className={x === theme ? "menu-active" : ""}
              onClick={() => {
                setTheme(x);
                shut();
              }}
            >
              {THEME_ICON[x]}
              {t(`theme.${x}`)}
            </button>
          </li>
        ))}
      </ul>
    </div>
  );
}

/* The menu: an icon for each section, its name beside it on hover or focus. */
function Rail({ here }: { here: Section | undefined }) {
  const { t } = useI18n();
  return (
    <nav className="z-30 flex shrink-0 gap-1 border-base-300 bg-base-100 p-2 max-md:fixed max-md:inset-x-0 max-md:bottom-0 max-md:justify-around max-md:border-t md:w-13 md:flex-col md:border-r">
      {NAV.map((x) => {
        const Icon = x.icon;
        const on = x === here;
        return (
          <Link
            key={x.key}
            to={x.pages[0]?.to ?? "/"}
            aria-label={t(x.key)}
            aria-current={on ? "page" : undefined}
            className={`rail-item group relative grid size-9 place-items-center rounded-lg transition-colors ${
              x.foot ? "md:mt-auto" : ""
            } ${on ? "bg-primary/20 text-primary" : "text-base-content/60 hover:bg-base-300 hover:text-base-content"}`}
          >
            <Icon className="size-[1.15rem] transition-transform duration-200 group-hover:scale-110" />
            <span className="rail-name">{t(x.key)}</span>
          </Link>
        );
      })}
    </nav>
  );
}

/*
 * The live figures' failure, over every page: the stick does not answer,
 * since when, or it answered without its state, and why. The pages keep the
 * last figures; the poll goes on, and the button reads at once. A session
 * that ended sends the reader to the sign-in instead (main.tsx).
 */
function LiveBar() {
  const { t, lang } = useI18n();
  const live = useLive();
  const e = useKept(live)[0]?.error;
  if (!e || e instanceof AuthError) return null;
  const since = live.dataUpdatedAt ? clock(live.dataUpdatedAt, lang, true) : null;
  const offline = e instanceof OfflineError;
  const text = offline
    ? since
      ? t("connection.offlineSince", { time: since })
      : t("connection.offline")
    : since
      ? t("connection.failedSince", { reason: reason(t, e), time: since })
      : t("connection.failed", { reason: reason(t, e) });
  return (
    <div role="alert" className="alert alert-error alert-soft mb-4">
      {offline ? <WifiOff className="size-5" /> : <CircleAlert className="size-5" />}
      <span>{text}</span>
      <Retry reads={live} />
    </div>
  );
}

/*
 * The changes on trial: confirmed as soon as a fresh reading shows them
 * applied, which the panel could only get by reaching the stick again; a new
 * management address only by a panel opened at it. While the stick does not
 * answer, or a new address waits for its own panel, the bar says when the
 * stick goes back.
 */
function TrialBar() {
  const { t } = useI18n();
  const live = useLive();
  const confirm = useChanges();
  const sent = useRef<string | null>(null);
  const settings = live.data?.settings;
  const here = window.location.hostname;
  const fresh = !live.error && !live.isFetching;
  const due = trialsToConfirm(settings, fresh, sent.current, here);
  useEffect(() => {
    if (due == null) return;
    sent.current = due;
    confirm.mutate(
      { CONFIRM: "1" },
      {
        onError: () => {
          sent.current = null;
        },
      },
    );
  }, [due, confirm.mutate]);
  const trials = settings?.trials ?? [];
  const first = trials.length ? Math.min(...trials.map((x) => x.until_s)) : null;
  const left = useCountdown(first, live.data?.uptime?.up_s, live.dataUpdatedAt);
  if (!trials.length) return null;
  const offline = live.error instanceof OfflineError;
  /* Only a new management address is left, which its own panel confirms. */
  const elsewhere = trials.some((x) => confirmable(x, here))
    ? undefined
    : trials.find((x) => x.address)?.address?.split("/")[0];
  const text = offline
    ? t("connection.trialWaiting", { left: left ?? "…" })
    : elsewhere
      ? t("connection.trialElsewhere", { address: elsewhere })
      : t("connection.trialConfirming");
  return (
    <div
      role="status"
      className={`alert alert-soft mb-4 text-base-content ${offline ? "alert-warning" : "alert-info"}`}
    >
      <ShieldCheck className={`size-5 ${offline ? "text-warning" : "text-info"}`} />
      <span className="grid gap-1">
        <span>{text}</span>
        {/* A confirmation refused: why; it is sent again at the next fresh reading. */}
        {confirm.isError && !offline && (
          <span className="text-error">
            {t("connection.trialFailed", { reason: reason(t, confirm.error) })}
          </span>
        )}
      </span>
    </div>
  );
}

/*
 * A restart after a kernel error, whatever the page, until its record is
 * deleted: when, the line that says why, and the way to the record.
 */
function CrashBar() {
  const { t, lang } = useI18n();
  const record = kernelRecord(useCrash().data);
  if (!record) return null;
  const when = crashWhen(record.time_s, lang);
  const cause = crashLine(record.text);
  return (
    <div role="status" className="alert alert-warning alert-soft mb-4 text-base-content">
      <FileWarning className="size-5 text-warning" />
      <span>
        {when
          ? t("connection.crashed", { when, cause })
          : t("connection.crashedNoClock", { cause })}
      </span>
      <Link to="/system/device" hash="crash" className="btn btn-sm">
        {t("connection.crashedSee")}
      </Link>
    </div>
  );
}

export function AppShell({ children }: { children?: ReactNode }) {
  const { t, lang, setLang } = useI18n();
  const signOut = useSignOut();
  const restart = useRestart();
  const [ask, setAsk] = useState<Ask | null>(null);
  const navigate = useNavigate();
  const path = useRouterState({ select: (s) => s.location.pathname });
  const live = useLive();
  const productName = useProductName(t, live.data?.product);
  const product = t("app.product", { name: productName });
  const now = useNow();

  /* The words of a restart go once it had its time. */
  const { isSuccess: restarts, reset } = restart;
  useEffect(() => {
    if (!restarts) return;
    const id = setTimeout(reset, 90_000);
    return () => clearTimeout(id);
  }, [restarts, reset]);

  /* The tab of the page in sight, where the tabs are wider than the window. */
  const tabBar = useRef<HTMLElement>(null);
  // biome-ignore lint/correctness/useExhaustiveDependencies: a new page has a new tab
  useEffect(() => {
    const bar = tabBar.current;
    const tab = bar?.querySelector<HTMLElement>("[aria-current=page]");
    if (bar && tab) bar.scrollLeft = tab.offsetLeft - (bar.clientWidth - tab.offsetWidth) / 2;
  }, [path]);

  const here = NAV.find((x) => x.pages.some((p) => p.to === path));
  const router = conns(live.data).length > 0;
  const counts = useInternetCounts();
  const tabs = (here?.pages ?? []).filter((p) => router || p.to === path || !ROUTER.includes(p));

  return (
    <div className="flex h-dvh flex-col">
      <header className="z-20 flex min-h-11 shrink-0 items-center gap-2 border-b border-base-300 bg-base-100 pr-3 max-md:flex-wrap max-md:gap-y-0">
        <Link to="/" className="grid w-13 shrink-0 place-items-center" title={product}>
          <WaveLogo className="size-6 text-primary" />
        </Link>
        <nav
          ref={tabBar}
          className="flex min-w-0 flex-1 gap-5 self-stretch overflow-x-auto [scrollbar-width:none] max-md:order-last max-md:h-10 max-md:basis-full max-md:border-t max-md:border-base-300 max-md:px-4"
        >
          {tabs.map((p) => {
            const n =
              router && ROUTER.includes(p)
                ? counts[INTERNET_PAGES.find((i) => p.to.endsWith(`/${i}`)) ?? "wan"]
                : null;
            return (
              <Link
                key={p.to}
                to={p.to}
                aria-current={p.to === path ? "page" : undefined}
                className={`flex h-full shrink-0 items-center gap-1.5 border-b-2 text-sm transition-colors ${
                  p.to === path
                    ? "border-primary text-primary"
                    : "border-transparent text-base-content/70 hover:text-base-content"
                }`}
              >
                {t(p.key)}
                {n != null && <span className="tabular text-xs opacity-70">{n}</span>}
              </Link>
            );
          })}
        </nav>
        <span className="ml-auto" />
        <Busy />
        <LastAnswer now={now} />
        <Clock now={now} />
        <ThemeMenu />
        <div className="dropdown dropdown-end">
          <button
            type="button"
            className="btn btn-ghost btn-sm gap-1"
            aria-label={t("nav.language")}
          >
            <Globe className="size-4" />
            <span className="uppercase">{lang}</span>
          </button>
          <ul className="menu dropdown-content z-30 mt-2 w-36 rounded-box border border-base-300 bg-base-100 p-1">
            <li>
              <button type="button" onClick={() => setLang("en")}>
                English
              </button>
            </li>
            <li>
              <button type="button" onClick={() => setLang("es")}>
                Español
              </button>
            </li>
            <li>
              <button type="button" onClick={() => setLang("pl")}>
                Polski
              </button>
            </li>
          </ul>
        </div>
        <div className="dropdown dropdown-end">
          <button type="button" className="btn btn-ghost btn-sm btn-square" aria-label="user">
            <KeyRound className="size-4" />
          </button>
          <ul className="menu dropdown-content z-30 mt-2 w-52 rounded-box border border-base-300 bg-base-100 p-1">
            <li>
              <button
                type="button"
                disabled={restart.isPending || restart.isSuccess}
                onClick={() => {
                  (document.activeElement as HTMLElement | null)?.blur();
                  setAsk({
                    title: t("nav.reboot"),
                    body: t("system.restartConfirm"),
                    action: t("nav.reboot"),
                    rootPassword: false,
                    run: () => restart.mutateAsync(),
                  });
                }}
              >
                <RotateCw className="size-4" />
                {t("nav.reboot")}
              </button>
            </li>
            <li>
              <Link to="/system/panel">
                <KeyRound className="size-4" />
                {t("nav.changePassword")}
              </Link>
            </li>
            <li>
              <button
                type="button"
                disabled={signOut.isPending}
                onClick={() =>
                  signOut.mutate(undefined, { onSettled: () => navigate({ to: "/login" }) })
                }
              >
                <LogOut className="size-4" />
                {t("nav.signOut")}
              </button>
            </li>
          </ul>
        </div>
      </header>
      <div className="flex min-h-0 flex-1">
        <Rail here={here} />
        <main className="min-w-0 flex-1 overflow-auto max-md:pb-14">
          <div
            key={path}
            className={`page-in mx-auto flex min-h-full flex-col ${path === "/" ? "" : "max-w-7xl p-4 sm:p-6"}`}
          >
            {restart.isSuccess && (
              <div role="status" className="alert alert-info mb-4">
                <span>{t("system.restarting")}</span>
              </div>
            )}
            <LiveBar />
            <TrialBar />
            <CrashBar />
            {/*
             * Every page shows the live figures: until their first answer, or
             * their first failure, which the bar above says, that they are read.
             */}
            {live.data === undefined && live.errorUpdatedAt === 0 ? (
              <Reading />
            ) : (
              (children ?? <Outlet />)
            )}
          </div>
        </main>
      </div>
      <Confirm ask={ask} onClose={() => setAsk(null)} />
    </div>
  );
}
