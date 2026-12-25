/* SPDX-License-Identifier: GPL-2.0-only */
/* SPDX-FileCopyrightText: 2026 misal1337 */
#ifndef POND_ISP_H
#define POND_ISP_H
#include "mongoose.h"

/* Ask, once the ONU's own connection is up, whose it is; called often. */
void isp_poll(struct mg_mgr *mgr);
/* {"asn":N,"name":"..."}, or {} while it is not known or the ONU is a bridge. */
void isp_reply(struct mg_connection *c);
#endif
