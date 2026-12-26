// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* The unit's data in the flash of a VSOL V2802RH; see osk.h. */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "osk.h"

#define MAGIC "-OSK1FS-"
#define SECTOR 4096u
#define HEAD 16u	/* of a container: magic, length, checksum */
#define NAME 28u	/* of a file: its name, then its size */
#define ENTRY (NAME + 4u)
#define WINDOW 4096u

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
	       (uint32_t)p[2] << 8 | p[3];
}

/* The sum of the 16-bit words, the last one filled up with a zero. */
static uint32_t sum16(const uint8_t *p, size_t len)
{
	uint32_t sum = 0;

	for (size_t i = 0; i < len; i++)
		sum += i & 1 ? p[i] : (uint32_t)p[i] << 8;
	return sum;
}

/*
 * LZSS with a window of 4 KiB that begins as blanks: a byte of flags, the
 * lowest first, for eight items, each a byte as it is, or 12 bits of a place
 * in the window and 4 of a length, 3 to 18. The window is written from its
 * 18th last byte on.
 */
static int unpack(const uint8_t *in, size_t len, char *out, size_t cap)
{
	uint8_t win[WINDOW];
	size_t at = WINDOW - 18, n = 0, i = 0;

	memset(win, ' ', sizeof(win));
	while (i < len) {
		const uint8_t flags = in[i++];

		for (unsigned int bit = 0; bit < 8 && i < len; bit++) {
			size_t from, count;

			if (flags & 1u << bit) {
				if (n + 1 >= cap)
					return -EFBIG;
				win[at] = in[i++];
				out[n++] = (char)win[at];
				at = (at + 1) % WINDOW;
				continue;
			}
			if (i + 2 > len)
				return -ENOENT;
			from = in[i] | (size_t)(in[i + 1] & 0xf0) << 4;
			count = (in[i + 1] & 0x0fu) + 3u;
			i += 2;
			if (n + count >= cap)
				return -EFBIG;
			for (size_t k = 0; k < count; k++) {
				win[at] = win[(from + k) % WINDOW];
				out[n++] = (char)win[at];
				at = (at + 1) % WINDOW;
			}
		}
	}
	out[n] = '\0';
	return 0;
}

int osk_settings(const uint8_t *in, size_t len, char *out, size_t cap)
{
	uint32_t size;
	int err;

	if (len < 8 || cap == 0)
		return -ENOENT;
	size = be32(in);
	if (size == 0 || size > len - 8 || sum16(in + 8, size) != be32(in + 4))
		return -ENOENT;
	err = unpack(in + 8, size, out, cap);
	if (err)
		return err;
	return strstr(out, "<Config_Information_File") ? 0 : -ENOENT;
}

int osk_value(const char *text, const char *name, char *out, size_t cap)
{
	char want[80];
	const char *p, *end;
	const int n = snprintf(want, sizeof(want), "<V N=\"%s\" V=\"", name);

	if (n < 0 || (size_t)n >= sizeof(want))
		return -ENOENT;
	p = strstr(text, want);
	if (p == NULL)
		return -ENOENT;
	p += n;
	end = strchr(p, '"');
	if (end == NULL)
		return -ENOENT;
	if ((size_t)(end - p) >= cap)
		return -EFBIG;
	memcpy(out, p, (size_t)(end - p));
	out[end - p] = '\0';
	return 0;
}

int osk_file(const uint8_t *img, size_t len, const char *name,
	     const uint8_t **out, size_t *size)
{
	const size_t nlen = strlen(name);
	int ret = -ENOENT;

	if (nlen >= NAME)
		return -ENOENT;
	for (size_t at = 0; at + HEAD <= len; at += SECTOR) {
		const uint8_t *body = img + at + HEAD;
		uint32_t blen, sum;
		size_t p = 0;

		if (memcmp(img + at, MAGIC, 8) != 0)
			continue;
		blen = be32(img + at + 8);
		if (blen > len - at - HEAD) {
			ret = -EBADMSG;
			continue;
		}
		sum = sum16(body, blen);
		while (sum >> 16)
			sum = (sum & 0xffff) + (sum >> 16);
		if (sum != be32(img + at + 12)) {
			ret = -EBADMSG;
			continue;
		}
		while (blen >= ENTRY && p <= blen - ENTRY) {
			const uint32_t flen = be32(body + p + NAME);

			if (flen > blen - p - ENTRY)
				break;
			if (memcmp(body + p, name, nlen + 1) == 0) {
				*out = body + p + ENTRY;
				*size = flen;
				return 0;
			}
			p = (p + ENTRY + flen + 15u) & ~(size_t)15u;
		}
	}
	return ret;
}
