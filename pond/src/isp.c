// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * isp: whose line the ONU's own connection is. The ONU asks itself, over that
 * line: the browser's way to the internet may be another provider's. The names
 * are the ones UniFi gateways show, which ask the same service. A bridge has no
 * connection of its own and asks nothing. The answer's address and place are
 * not kept.
 */

#include "isp.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define ISP_HOST "geo.svc.ui.com"
#define ISP_URL "https://" ISP_HOST "/geo"
/* The name servers of the connection in force: there while it is up. */
#ifndef ISP_UP
#define ISP_UP "/run/onu-wan-up"
#endif
#define ASK_MS 10000
#define AGAIN_MS 30000
/* A clock before this, 2026-01-01, was never set. */
#ifndef CLOCK_SET
#define CLOCK_SET 1767225600
#endif
#define FRESH_MS (6 * 3600 * 1000UL)

static struct {
	struct mg_connection *c;
	uint64_t due, deadline;
	time_t since;	/* of the connection that was asked about */
	long asn;
	char name[96];
} g;

static void isp_fn(struct mg_connection *c, int ev, void *data)
{
	if (ev == MG_EV_CONNECT) {
		/*
		 * There is no store of authorities here to check against.
		 * Nothing secret is sent, and what comes back is only a name
		 * to show.
		 */
		struct mg_tls_opts opts = { .name = mg_str(ISP_HOST), .skip_verification = true };

		mg_tls_init(c, &opts);
		mg_printf(c, "GET /geo HTTP/1.1\r\nHost: " ISP_HOST
			  "\r\nUser-Agent: pond/1.0\r\nAccept: application/json\r\nConnection: close\r\n\r\n");
	} else if (ev == MG_EV_HTTP_MSG) {
		struct mg_http_message *hm = data;
		char *name = mg_json_get_str(hm->body, "$.isp");
		double asn = 0;
		bool num = mg_json_get_num(hm->body, "$.asn", &asn);

		if (!num) {
			char *text = mg_json_get_str(hm->body, "$.asn");

			if (text)
				asn = atof(text);
			mg_free(text);
		}
		if (mg_http_status(hm) == 200 && name && *name && c == g.c) {
			snprintf(g.name, sizeof(g.name), "%s", name);
			g.asn = asn > 0 && asn < 4294967296.0 ? (long)asn : 0;
			g.due = mg_millis() + FRESH_MS;
		}
		mg_free(name);
		c->is_draining = 1;
	} else if (ev == MG_EV_CLOSE && c == g.c) {
		g.c = NULL;
	}
}

/* The certificate's dates need the time of day: the system's, or a time server's. */
static bool clock_there(struct mg_mgr *mgr)
{
	time_t t = time(NULL);

	if (mg_boot_timestamp_ms)
		return true;
	if (t < CLOCK_SET) {
		mg_sntp_connect(mgr, NULL, NULL, NULL);
		return false;
	}
	mg_boot_timestamp_ms = (uint64_t)t * 1000 - mg_millis();
	return true;
}

void isp_poll(struct mg_mgr *mgr)
{
	uint64_t now = mg_millis();
	struct stat st;

	if (g.c && now > g.deadline)
		g.c->is_closing = 1;
	if (stat(ISP_UP, &st)) {
		g.since = 0;
		g.name[0] = '\0';
		return;
	}
	if (st.st_mtime != g.since) {
		/* Another connection, or the same one anew. */
		g.since = st.st_mtime;
		g.name[0] = '\0';
		g.due = now + 2000;
	}
	if (g.c || now < g.due)
		return;
	if (!clock_there(mgr)) {
		g.due = now + 3000;
		return;
	}
	g.due = now + AGAIN_MS;
	g.deadline = now + ASK_MS;
	g.c = mg_http_connect(mgr, ISP_URL, isp_fn, NULL);
}

void isp_reply(struct mg_connection *c)
{
	static const char *const h = "Content-Type: application/json\r\nCache-Control: no-store\r\n";

	if (*g.name)
		mg_http_reply(c, 200, h, "{%m:%ld,%m:%m}", MG_ESC("asn"), g.asn, MG_ESC("name"),
			      MG_ESC(g.name));
	else
		mg_http_reply(c, 200, h, "{}");
}
