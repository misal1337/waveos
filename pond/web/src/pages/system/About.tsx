// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>

/*
 * System, About: project background, what this firmware accomplishes,
 * upstream attributions, source code repository links, and risk disclaimers.
 */

import { Cpu, ExternalLink, GitBranch, Heart, Info, ShieldAlert } from "lucide-react";
import { useLive } from "../../api/live";
import { Page } from "../../components/Page";
import { Badge, Card, Facts } from "../../components/ui";
import { useI18n } from "../../i18n";
import { madeOf } from "../../lib/kernel";
import { Columns, Stack } from "./shared";

export function AboutPage() {
  const { t } = useI18n();
  const { data: live } = useLive();

  return (
    <Page title={t("nav.about")} hint={t("system.aboutHint")}>
      <Columns wide="left">
        <Stack>
          <Card
            title={
              <div className="flex items-center gap-2">
                <Info className="size-4 text-primary" />
                <span>WaveOS</span>
              </div>
            }
            action={<Badge tone="good">{t("about.community")}</Badge>}
          >
            <div className="grid gap-3 text-sm">
              <p className="leading-relaxed">{t("about.intro1")}</p>
              <p className="leading-relaxed text-base-content/80">{t("about.intro2")}</p>
              <p className="leading-relaxed text-base-content/80">
                <strong>{t("about.whyTitle")}</strong> {t("about.whyBody")}
              </p>
            </div>
            <div className="mt-2 border-t border-base-300 pt-3">
              <Facts
                rows={[
                  [t("about.firmware"), live?.image?.name ?? "WaveOS"],
                  [t("about.platform"), live?.model ?? "RTL9601D GPON ONU"],
                  [t("about.processor"), "Realtek RTL9601D (Lexra LX5281 MIPS32)"],
                  [t("about.kernel"), `Linux ${madeOf(live?.kernel).linux ?? "6.18"}`],
                  [t("about.baseSystem"), "ReefOS, on Paweł Phan's BuchOS (open-dfp-34x-2c)"],
                  [t("about.license"), "GNU General Public License v2 (GPL-2.0)"],
                ]}
              />
            </div>
          </Card>

          <Card
            title={
              <div className="flex items-center gap-2">
                <Heart className="size-4 text-error" />
                <span>{t("about.creditsTitle")}</span>
              </div>
            }
          >
            <div className="grid gap-3 text-sm text-base-content/80 leading-relaxed">
              <p>{t("about.creditsIntro")}</p>
              <ul className="list-disc pl-5 space-y-1.5">
                <li>
                  <strong>ReefOS (micallan17 / open-wave-fiber-onu-fw)</strong>: The port of BuchOS to
                  the Ubiquiti Wave Fiber ONU, with its optical driver, that this firmware is built on.
                </li>
                <li>
                  <strong>Paweł Phan (BuchOS / open-dfp-34x-2c)</strong>: Original author of the
                  open-source BuchOS firmware architecture, RTL9602C switch DSA driver, PON stack,
                  OMCI daemon, and this modern web interface.
                </li>
                <li>
                  <strong>Peter-Pon (metal-stress)</strong>: Inspiration for the interactive hardware
                  cutaway and Under-the-Hood overview visualizations, standby-bank safe installer
                  workflow, animated traffic flow, and PON diagnostic logging concepts.
                </li>
                <li>
                  <strong>Anime4000/RTL960x &amp; the 8311 Community (pon.wiki)</strong>: Pioneering
                  public Realtek RTL960x hardware documentation, OMCI/VLAN research, and OLT
                  interoperability knowledge.
                </li>
                <li>
                  <strong>The Linux Kernel Team, Buildroot &amp; Open-Source Foundations</strong>: Linux
                  6.18 LTS, Buildroot, uClibc-ng, BusyBox, Dropbear, Mongoose, Monocypher, and Preact.
                </li>
              </ul>
            </div>
          </Card>
        </Stack>

        <Stack>
          <Card
            title={
              <div className="flex items-center gap-2">
                <GitBranch className="size-4 text-secondary" />
                <span>{t("about.sourceTitle")}</span>
              </div>
            }
          >
            <div className="grid gap-3 text-sm">
              <p className="text-base-content/80">{t("about.sourceIntro")}</p>
              <div className="flex flex-col gap-2 pt-1">
                <a
                  href="https://github.com/misal1337/waveos"
                  target="_blank"
                  rel="noreferrer"
                  className="btn btn-outline btn-sm justify-between font-medium"
                >
                  <span className="flex items-center gap-2">
                    <GitBranch className="size-4" />
                    {t("about.githubRepo")}
                  </span>
                  <ExternalLink className="size-3.5 opacity-60" />
                </a>
                <a
                  href="https://github.com/misal1337/waveos/releases"
                  target="_blank"
                  rel="noreferrer"
                  className="btn btn-primary btn-sm justify-between font-medium"
                >
                  <span className="flex items-center gap-2">
                    <Cpu className="size-4" />
                    {t("about.latestReleases")}
                  </span>
                  <ExternalLink className="size-3.5 opacity-60" />
                </a>
              </div>
            </div>
          </Card>

          <Card
            title={
              <div className="flex items-center gap-2">
                <ShieldAlert className="size-4 text-warning" />
                <span>{t("about.disclaimersTitle")}</span>
              </div>
            }
            className="border-warning/30 bg-warning/5"
          >
            <div className="grid gap-3 text-xs leading-relaxed text-base-content/80">
              <p>
                <strong>Trademark Notice:</strong> <em>Ubiquiti</em>, <em>UFiber</em>, and <em>Wave</em> are
                registered trademarks of Ubiquiti Inc. This community project is independent and is not
                affiliated with, sponsored by, or endorsed by Ubiquiti Inc.
              </p>
              <p>
                <strong>No Warranty:</strong> This software is provided under the terms of the GNU General
                Public License v2 &ldquo;AS IS&rdquo;, WITHOUT WARRANTY OF ANY KIND, either express or
                implied, including but not limited to the implied warranties of MERCHANTABILITY or FITNESS FOR
                A PARTICULAR PURPOSE.
              </p>
              <p>
                <strong>Flashing Risk:</strong> Operating third-party firmware carries inherent risks, including
                potential service disruption or warranty voidance. While WaveOS is built with A/B dual-bank
                protection to safeguard the factory bootloader and EEPROM calibration partitions, users assume
                full responsibility for installing and using this software.
              </p>
            </div>
          </Card>
        </Stack>
      </Columns>
    </Page>
  );
}
