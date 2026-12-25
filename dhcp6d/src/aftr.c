// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The names of DS-Lite (RFC 6333), over bytes alone: the AFTR's name as the
 * DHCPv6 option 64 carries it (RFC 6334), and the question for its IPv6
 * address and the answer to it (RFC 1035, RFC 3596).
 */

#include <ctype.h>
#include <string.h>

#include "dhcp6d.h"

#define DNS_HEAD 12
#define DNS_TYPE_AAAA 28
#define DNS_TYPE_CNAME 5
#define DNS_CLASS_IN 1

bool aftr_name(const uint8_t *in, size_t len, char *out, size_t cap)
{
	size_t at = 0, n = 0;

	while (at < len && in[at]) {
		size_t l = in[at++];

		if (l > 63 || at + l > len || n + l + 2 > cap)
			return false;
		if (n)
			out[n++] = '.';
		for (size_t i = 0; i < l; i++) {
			uint8_t c = in[at + i];

			/* It goes into a file and a log: a host's name and no more. */
			if (!isalnum(c) && c != '-' && c != '_')
				return false;
			out[n++] = (char)c;
		}
		at += l;
	}
	if (!n || at >= len)
		return false;
	out[n] = '\0';
	return true;
}

size_t aftr_query(const char *name, uint16_t id, uint8_t *out, size_t cap)
{
	size_t n = DNS_HEAD, len = strlen(name);

	if (!len || len > AFTR_NAME_MAX || DNS_HEAD + len + 2 + 4 > cap)
		return 0;
	memset(out, 0, DNS_HEAD);
	put16(out, id);
	out[2] = 1; /* recursion desired */
	put16(out + 4, 1);
	while (*name) {
		size_t l = strcspn(name, ".");

		if (!l || l > 63)
			return 0;
		out[n++] = (uint8_t)l;
		memcpy(out + n, name, l);
		n += l;
		name += l;
		if (*name)
			name++;
	}
	out[n++] = 0;
	put16(out + n, DNS_TYPE_AAAA);
	put16(out + n + 2, DNS_CLASS_IN);
	return n + 4;
}

/* The end of the name at @at of @m, or 0 for one that runs out of it. */
static size_t skip_name(const uint8_t *m, size_t len, size_t at)
{
	while (at < len) {
		if (!m[at])
			return at + 1;
		if ((m[at] & 0xc0) == 0xc0)
			return at + 2 <= len ? at + 2 : 0;
		if (m[at] & 0xc0)
			return 0;
		at += 1 + (size_t)m[at];
	}
	return 0;
}

bool aftr_answer(const uint8_t *in, size_t len, const uint8_t *query, size_t qlen,
		 uint8_t addr[16], uint32_t *ttl)
{
	unsigned int count;
	size_t at = qlen;

	/* The answer repeats the question asked, and the server found the name. */
	if (len < qlen || qlen < DNS_HEAD || memcmp(in, query, 2) || !(in[2] & 0x80) ||
	    (in[3] & 0x0f) || get16(in + 4) != 1)
		return false;
	for (size_t i = DNS_HEAD; i < qlen; i++)
		if (tolower(in[i]) != tolower(query[i]))
			return false;
	*ttl = UINT32_MAX;
	for (count = get16(in + 6); count; count--) {
		uint16_t type, l;
		uint32_t t;

		at = skip_name(in, len, at);
		if (!at || at + 10 > len)
			return false;
		type = get16(in + at);
		t = get32(in + at + 4);
		l = get16(in + at + 8);
		if (get16(in + at + 2) != DNS_CLASS_IN || at + 10 + l > len)
			return false;
		if ((type == DNS_TYPE_AAAA || type == DNS_TYPE_CNAME) && t < *ttl)
			*ttl = t;
		if (type == DNS_TYPE_AAAA && l == 16) {
			memcpy(addr, in + at + 10, 16);
			return true;
		}
		at += 10 + (size_t)l;
	}
	return false;
}
