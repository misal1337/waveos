// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>

/*
 * The address the stick is reached on. New settings are added beside the old
 * ones and replace them only when confirmed from a panel opened at the new
 * address, as they can cut the panel off. The VLAN that keeps management away
 * from the fibre is the stick's own affair: it goes back as it came.
 */

import { zodResolver } from "@hookform/resolvers/zod";
import { Check, ExternalLink, Info, Undo2 } from "lucide-react";
import { useForm } from "react-hook-form";
import { useMgmt, useMgmtChange } from "../../api/config";
import { Field, SaveState, useChangeState } from "../../components/Field";
import { QueryNote } from "../../components/Read";
import { Card, Facts } from "../../components/ui";
import { useI18n } from "../../i18n";
import { hostCidr, ip4, net4, withPrefix } from "../../lib/ipv4";
import { z } from "../../lib/schemas";

/*
 * Whether @gateway can be the gateway of @cidr: an address of its network,
 * not the stick's own, nor, on a network of more than two addresses, the
 * network's first or last, which no host holds.
 */
function gatewayFits(gateway: string, cidr: string) {
  const g = ip4(gateway);
  const n = net4(cidr);
  const own = ip4(cidr.split("/")[0] ?? "");
  if (g == null || n == null || own == null || g === own) return false;
  if (g < n.first || g > n.last) return false;
  return n.last - n.first < 2 || (g !== n.first && g !== n.last);
}

export function MgmtCard() {
  const { t } = useI18n();
  const mgmt = useMgmt();
  const change = useMgmtChange();
  const state = useChangeState(change);
  const m = mgmt.data;
  const schema = z
    .object({
      address: z.string().check(
        z.trim(),
        z.refine((v) => hostCidr(withPrefix(v)), t("sfp.mgmtAddressRule")),
      ),
      gateway: z.string().check(z.trim()),
    })
    .check(
      z.refine(
        (v) =>
          v.gateway === "" ||
          !hostCidr(withPrefix(v.address)) ||
          gatewayFits(v.gateway, withPrefix(v.address)),
        {
          message: t("sfp.mgmtGatewayRule"),
          path: ["gateway"],
        },
      ),
    );
  type Values = z.infer<typeof schema>;
  const form = useForm<Values>({
    resolver: zodResolver(schema),
    values: {
      address: m?.address ?? "",
      gateway: m?.gateway ?? "",
    },
  });
  const { errors, isDirty } = form.formState;
  const here = window.location.hostname;
  const pending = m?.pending;
  const onNew = pending && here === pending.address.split("/")[0];

  return (
    <Card title={t("sfp.mgmtTitle")}>
      <p className="text-sm text-base-content/70">{t("sfp.mgmtHint")}</p>
      <QueryNote reads={mgmt} missing={t("sfp.mgmtUnavailable")} />
      {m && (
        <Facts
          rows={[
            [
              t("sfp.mgmtAddress"),
              <span key="a" className="tabular">
                {m.address ?? "–"}
              </span>,
            ],
            [
              t("sfp.mgmtGatewayShown"),
              <span key="g" className="tabular">
                {m.gateway ?? t("sfp.mgmtNoGateway")}
              </span>,
            ],
            m.data_address ? [t("sfp.dataAddress"), m.data_address] : null,
            [
              t("sfp.mgmtHere"),
              <span key="h" className="tabular">
                {here}
              </span>,
            ],
          ]}
        />
      )}

      {pending ? (
        <div
          role="alert"
          className="alert alert-info alert-soft grid-flow-row grid-cols-1 gap-2 text-base-content sm:grid-cols-1"
        >
          <span className="flex items-start gap-2 text-sm">
            <Info className="mt-0.5 size-4 shrink-0 text-info" aria-hidden />
            {onNew
              ? t("sfp.mgmtConfirmHere")
              : t("sfp.mgmtPending", {
                  address: pending.address,
                  where: pending.gateway
                    ? t("sfp.mgmtPendingGateway", { gateway: pending.gateway })
                    : "",
                })}
          </span>
          <span className="flex flex-wrap gap-2">
            {onNew ? (
              <button
                type="button"
                className="btn btn-sm btn-primary"
                disabled={change.isPending}
                onClick={() => change.mutate({ COMMIT: "1" })}
              >
                <Check className="size-4" />
                {t("sfp.mgmtCommit")}
              </button>
            ) : (
              <a
                className="btn btn-sm btn-primary"
                href={`${window.location.protocol}//${pending.address.split("/")[0]}${window.location.port ? `:${window.location.port}` : ""}${window.location.pathname}`}
                target="_blank"
                rel="noreferrer"
              >
                <ExternalLink className="size-4" />
                {t("sfp.mgmtOpenNew")}
              </a>
            )}
            <button
              type="button"
              className="btn btn-sm"
              disabled={change.isPending}
              onClick={() => change.mutate({ CANCEL: "1" })}
            >
              <Undo2 className="size-4" />
              {t("sfp.mgmtCancel")}
            </button>
            <SaveState {...state} />
          </span>
        </div>
      ) : (
        <form
          onSubmit={form.handleSubmit((v) => {
            if (!window.confirm(t("sfp.mgmtConfirm"))) return;
            change.mutate({
              VLAN: String(m?.vlan ?? ""),
              ADDRESS: withPrefix(v.address),
              GATEWAY: v.gateway,
            });
          })}
          noValidate
          className="grid gap-3"
        >
          <div className="grid gap-3 sm:grid-cols-2">
            <Field
              label={t("sfp.mgmtAddress")}
              hint={t("sfp.mgmtAddressHint")}
              error={errors.address?.message}
              disabled={!m}
              {...form.register("address")}
            />
            <Field
              label={t("sfp.mgmtGateway")}
              hint={t("sfp.mgmtGatewayHint")}
              error={errors.gateway?.message}
              disabled={!m}
              {...form.register("gateway")}
            />
          </div>
          <div className="flex flex-wrap items-center gap-3">
            <button
              type="submit"
              className="btn btn-primary btn-sm"
              disabled={!m || !isDirty || change.isPending}
            >
              {t("sfp.mgmtAdd")}
            </button>
            <SaveState {...state} />
            <span className="min-w-0 flex-1 basis-64 text-xs text-base-content/70">
              {t("sfp.mgmtSafety")}
            </span>
          </div>
        </form>
      )}
    </Card>
  );
}
