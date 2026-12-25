/* SPDX-License-Identifier: GPL-2.0-only */
/* SPDX-FileCopyrightText: 2026 misal1337 */

/*
 * dslite.c: IPv4 over a line that carries IPv6 alone, DS-Lite (RFC 6333).
 * The operator's gateway, the AFTR, has the public IPv4 addresses and does
 * the NAT; the stick, the B4, sends it the IPv4 packets in IPv6 ones. dslite
 * holds the stick's end, an address of the delegated prefix on "lo", finds
 * the AFTR's address by the operator's name servers, and makes the tunnel's
 * interface, "dslite", with an IPv4 default route through it.
 */

#ifndef DHCP6D_DSLITE_H
#define DHCP6D_DSLITE_H

#include "dhcp6d.h"

#define DSLITE_TABLES 2

struct dslite {
	/* what was asked for: "auto", a name or an address; NULL for no DS-Lite */
	const char *want;
	/* the tables that get the default route */
	uint32_t table[DSLITE_TABLES];
	unsigned int ntables;
	const char *wan;
	/* the stick's end, an address of the prefix, while there is one */
	bool have_local;
	uint8_t local[16];
	/* the name being asked for, and its address once known */
	char name[AFTR_NAME_MAX + 1];
	bool known;
	uint8_t remote[16];
	/* the tunnel as it stands */
	bool up;
	uint8_t up_local[16], up_remote[16];
	/* the question out */
	int sock;
	uint8_t query[512];
	size_t qlen;
	uint8_t servers[DHCP6_DNS_MAX][16];
	unsigned int nservers, tries;
	int64_t next;
	bool warned;
};

void dslite_init(struct dslite *d);
/* The prefix, the name servers and option 64 as the client @c holds them now. */
void dslite_follow(struct dslite *d, const struct client *c, int64_t now);
/* What is due at @now, and an answer that came. */
void dslite_step(struct dslite *d, int64_t now);
/* When it next wants to run. */
int64_t dslite_deadline(const struct dslite *d);
/* The tunnel, its routes and the stick's end away. */
void dslite_down(struct dslite *d);
/* The same, of one that was killed, whose prefix was @p. */
void dslite_clear(const struct dslite *d, const struct prefix *p);

/* main.c: a request to the kernel's rtnetlink; its answer, 0 or -errno. */
int nl_request(const void *req, size_t len);

#endif
