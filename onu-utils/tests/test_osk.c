// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* Tests of the reader of a VSOL V2802RH's data, on images made here. */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "osk.h"

#define WINDOW_TEST 4096

static int failures, checks;

#define CHECK(cond)                                                      \
	do {                                                             \
		checks++;                                                \
		if (!(cond)) {                                           \
			failures++;                                      \
			printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, \
			       #cond);                                   \
		}                                                        \
	} while (0)

static uint8_t img[0x20000];

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static uint32_t sum(const uint8_t *p, size_t n, int fold)
{
	uint32_t s = 0;

	for (size_t i = 0; i < n; i++)
		s += i & 1 ? p[i] : (uint32_t)p[i] << 8;
	while (fold && s >> 16)
		s = (s & 0xffff) + (s >> 16);
	return s;
}

/* The common LZSS packer: the longest match in the 4 KiB before, else a byte. */
static size_t pack(const char *text, uint8_t *out)
{
	static char buf[WINDOW_TEST + 65536];
	const size_t n = strlen(text);
	size_t at = 0, o = 0;

	memset(buf, ' ', WINDOW_TEST);
	memcpy(buf + WINDOW_TEST, text, n);
	while (at < n) {
		const size_t flag = o++;

		out[flag] = 0;
		for (int bit = 0; bit < 8 && at < n; bit++) {
			size_t best = 0, where = 0;

			for (size_t back = 1; back <= WINDOW_TEST - 18; back++) {
				size_t l = 0;

				while (l < 18 && at + l < n &&
				       buf[WINDOW_TEST + at + l - back] == buf[WINDOW_TEST + at + l])
					l++;
				if (l > best) {
					best = l;
					where = back;
				}
			}
			if (best >= 3) {
				const size_t pos = (WINDOW_TEST - 18 + at + WINDOW_TEST - where) % WINDOW_TEST;

				out[o++] = (uint8_t)pos;
				out[o++] = (uint8_t)((pos >> 4 & 0xf0) | (best - 3));
				at += best;
			} else {
				out[flag] |= (uint8_t)(1 << bit);
				out[o++] = (uint8_t)text[at++];
			}
		}
	}
	return o;
}

static void settings(void)
{
	static char text[60000], out[65536];
	uint8_t *f = img;
	char v[32];
	size_t n;

	snprintf(text, sizeof(text), "%s", "<Config_Information_File_8671>\n<V N=\"GPON_SN\" V=\"the number\"/>\n");
	for (int i = 0; i < 300; i++)
		sprintf(text + strlen(text), "<V N=\"FILL_%d\" V=\"%d\"/>\n", i, i * 7919);
	strcat(text, "<V N=\"ELAN_MAC_ADDR\" V=\"00005e005301\"/>\n<V N=\"EMPTY\" V=\"\"/>\n</Config_Information_File_8671>\n");
	memset(img, 0xff, sizeof(img));
	n = pack(text, f + 8);
	put32(f, (uint32_t)n);
	put32(f + 4, sum(f + 8, n, 0));

	CHECK(osk_settings(f, sizeof(img), out, sizeof(out)) == 0);
	CHECK(strcmp(out, text) == 0);
	CHECK(osk_value(out, "GPON_SN", v, sizeof(v)) == 0 && !strcmp(v, "the number"));
	CHECK(osk_value(out, "ELAN_MAC_ADDR", v, sizeof(v)) == 0 && !strcmp(v, "00005e005301"));
	CHECK(osk_value(out, "EMPTY", v, sizeof(v)) == 0 && v[0] == '\0');
	CHECK(osk_value(out, "GPON", v, sizeof(v)) == -ENOENT);
	CHECK(osk_value(out, "GPON_SN", v, 10) == -EFBIG);
	CHECK(osk_settings(f, sizeof(img), out, strlen(text)) == -EFBIG);
	CHECK(osk_settings(f, sizeof(img), out, strlen(text) + 1) == 0);
	CHECK(osk_settings(f, n + 7, out, sizeof(out)) == -ENOENT);
	f[100] ^= 1;
	CHECK(osk_settings(f, sizeof(img), out, sizeof(out)) == -ENOENT);
	memset(img, 0xff, sizeof(img));
	CHECK(osk_settings(f, sizeof(img), out, sizeof(out)) == -ENOENT);
	memset(img, 0, sizeof(img));
	CHECK(osk_settings(f, sizeof(img), out, sizeof(out)) == -ENOENT);
}

static size_t entry(uint8_t *body, size_t at, const char *name, size_t size, int seed)
{
	memset(body + at, 0, 28);
	memcpy(body + at, name, strlen(name));
	put32(body + at + 28, (uint32_t)size);
	for (size_t i = 0; i < size; i++)
		body[at + 32 + i] = (uint8_t)(seed + i * 7);
	return (at + 32 + size + 15) & ~(size_t)15;
}

static void files(void)
{
	uint8_t *c = img + 0x3000, *body = c + 16;
	const uint8_t *p;
	size_t n, size;

	memset(img, 0xff, sizeof(img));
	CHECK(osk_file(img, sizeof(img), OSK_LASER, &p, &size) == -ENOENT);
	n = entry(body, 0, "omci.bin", 333, 3);
	n = entry(body, n, OSK_LASER ".old", 40, 4);
	n = entry(body, n, OSK_LASER, 1024, 5);
	n = entry(body, n, "last", 1, 6);
	memcpy(c, "-OSK1FS-", 8);
	put32(c + 8, (uint32_t)n);
	put32(c + 12, sum(body, n, 1));
	CHECK(osk_file(img, sizeof(img), OSK_LASER, &p, &size) == 0);
	CHECK(size == OSK_LASER_SIZE && p[0] == 5 && p[1] == 12 && p[1023] == (uint8_t)(5 + 1023 * 7));
	CHECK(osk_file(img, sizeof(img), "last", &p, &size) == 0 && size == 1);
	CHECK(osk_file(img, sizeof(img), "nothing", &p, &size) == -ENOENT);
	CHECK(osk_file(img, 0x3000 + 16 + n - 1, OSK_LASER, &p, &size) == -EBADMSG);
	body[500] ^= 0x10;
	CHECK(osk_file(img, sizeof(img), OSK_LASER, &p, &size) == -EBADMSG);
}

/* No image makes the reader leave its buffers (run under a sanitizer). */
static void noise(void)
{
	static char out[4096];
	const uint8_t *p;
	size_t size;

	srand(1);
	for (int r = 0; r < 3000; r++) {
		const size_t n = 16 + (size_t)(rand() % 600);
		uint8_t *d = malloc(n);

		if (d == NULL)
			return;
		for (size_t i = 0; i < n; i++)
			d[i] = (uint8_t)rand();
		put32(d, (uint32_t)(n - 8));
		put32(d + 4, sum(d + 8, n - 8, 0));
		(void)osk_settings(d, n, out, sizeof(out));
		memcpy(d, "-OSK1FS-", 8);
		put32(d + 8, (uint32_t)(n - 16));
		if (n >= 48)
			put32(d + 16 + 28, (uint32_t)(rand() % 700));
		put32(d + 12, sum(d + 16, n - 16, 1));
		(void)osk_file(d, n, OSK_LASER, &p, &size);
		free(d);
	}
	checks++;
}

int main(void)
{
	settings();
	files();
	noise();
	printf("test_osk: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
