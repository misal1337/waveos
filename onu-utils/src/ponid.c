// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>

/*
 * ponid: print the identity of the unit from its factory configuration, as
 * "key=value" lines, or the value of one key. The boot script writes the
 * lines to /run/onu-identity, which omcid reads, and hands the serial
 * number to the PON driver. The output holds the PLOAM password, so it
 * must be kept private.
 *
 * On a Ubiquiti Wave Fiber ONU the serial number of the configuration may be
 * the shipped firmware's default, the same on every unit; the unit's own, and
 * the MAC address of its host link, are then those of the board's data in the
 * partition "sec" (factory_board()). With -b, after a factory reset
 * (onu-config load), the whole identity is the one a new unit has: what the
 * configuration was given, such as another unit's, is passed over.
 *
 * Three more keys are printed only when they are named, so that they stay
 * out of the lines omcid reads: the password of the shipped firmware's
 * administrator, which the first start takes for root's (onu-config load),
 * and the address and the MAC address the shipped firmware gave the host
 * link, which the boot script gives it too.
 */

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "factory.h"
#include "osk.h"

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/* The two files of the factory configuration that carry the identity. */
#define FILE_UNIT "lastgood_hs.xml"
#define FILE_PON "lastgood.xml"

/* How a value is printed: as the file has it, or checked, in a usual form. */
enum shape {
	AS_IS,
	TEXT,	/* the escapes of XML undone */
	MAC,	/* six pairs of lowercase digits apart by colons */
	PREFIX, /* address/length, with the netmask of the name @mask */
};

/*
 * Each key ponid prints, and where the factory configuration holds it; one
 * that is @asked is printed only when it is named.
 */
struct field {
	const char *key;
	const char *file;
	const char *name;
	const char *mask;
	enum shape shape;
	bool asked;
	const char *fresh; /* the value of a new Wave Fiber ONU */
};

static const struct field FIELDS[] = {
	{ .key = "serial", .file = FILE_UNIT, .name = "GPON_SN" },
	{ .key = "vendor_id", .file = FILE_UNIT, .name = "PON_VENDOR_ID",
	  .fresh = "UBNT" },
	{ .key = "equipment_serial", .file = FILE_UNIT, .name = "HW_SERIAL_NO",
	  .fresh = "000000000002" },
	{ .key = "version", .file = FILE_UNIT, .name = "HW_HWVER",
	  .fresh = "RTL960x" },
	{ .key = "equipment_id", .file = FILE_UNIT, .name = "HW_CWMP_PRODUCTCLASS",
	  .fresh = "UBNT" },
	{ .key = "model", .file = FILE_UNIT, .name = "GPON_ONU_MODEL",
	  .fresh = "Wave-Fiber-ONU" },
	{ .key = "ploam_format", .file = FILE_PON, .name = "GPON_PLOAM_FORMAT" },
	{ .key = "ploam_password", .file = FILE_PON, .name = "GPON_PLOAM_PASSWD",
	  .fresh = "1234567890" },
	{ .key = "tm_option", .file = FILE_PON, .name = "OMCI_TM_OPT",
	  .fresh = "2" },
	{ .key = "omcc_version", .file = FILE_PON, .name = "OMCC_VER",
	  .fresh = "128" },
	{ .key = "vendor_product_code", .file = FILE_PON, .name = "OMCI_VENDOR_PRODUCT_CODE",
	  .fresh = "0" },
	{ .key = "admin_password", .file = FILE_PON, .name = "SUSER_PASSWORD",
	  .shape = TEXT, .asked = true },
	{ .key = "lan_address", .file = FILE_PON, .name = "LAN_IP_ADDR",
	  .mask = "LAN_SUBNET", .shape = PREFIX, .asked = true },
	{ .key = "mac", .file = FILE_UNIT, .name = "ELAN_MAC_ADDR",
	  .shape = MAC, .asked = true },
};

#define IMAGE_MAX (1024u * 1024u)
#define FILE_MAX (256u * 1024u)

/* The read-only device of the partition @label, from /proc/mtd. */
static bool partition(const char *label, char *out, size_t cap)
{
	char line[256];
	FILE *f = fopen("/proc/mtd", "re");
	bool found = false;

	if (f == NULL)
		return false;
	while (!found && fgets(line, sizeof(line), f) != NULL) {
		unsigned int idx;
		char name[64];

		if (sscanf(line, "mtd%u: %*x %*x \"%63[^\"]\"", &idx, name) ==
			    2 &&
		    strcmp(name, label) == 0) {
			snprintf(out, cap, "/dev/mtd%uro", idx);
			found = true;
		}
	}
	fclose(f);
	return found;
}

/* Read up to @cap bytes of @path. Return: the size, or -1 with errno set. */
static long read_image(const char *path, uint8_t *out, size_t cap)
{
	size_t len = 0;
	const int fd = open(path, O_RDONLY | O_CLOEXEC);

	if (fd < 0)
		return -1;
	while (len < cap) {
		const ssize_t n = read(fd, out + len, cap - len);

		if (n < 0) {
			const int saved = errno;

			close(fd);
			errno = saved;
			return -1;
		}
		if (n == 0)
			break;
		len += (size_t)n;
	}
	close(fd);
	return (long)len;
}

/* @value of @f in its form, with a second name of @doc for a prefix. */
static int shape(const struct field *f, const char *doc, char *value,
		 size_t cap)
{
	char mask[32];
	char raw[128];

	switch (f->shape) {
	case AS_IS:
		return 0;
	case TEXT:
		return factory_text(value);
	case MAC:
		snprintf(raw, sizeof(raw), "%s", value);
		return factory_mac(raw, value, cap);
	case PREFIX:
		if (factory_value(doc, f->mask, mask, sizeof(mask)) != 0)
			return -ENOENT;
		snprintf(raw, sizeof(raw), "%s", value);
		return factory_prefix(raw, mask, value, cap);
	}
	return -EINVAL;
}

/* The identity of the board, empty where it has none. */
static char g_board_serial[FACTORY_SERIAL];
static char g_board_mac[18];
static bool g_fresh;

static void read_board(const char *src)
{
	uint8_t sec[12];
	const long n = read_image(src, sec, sizeof(sec));

	if (n < 0 || factory_board(sec, (size_t)n, g_board_serial, g_board_mac)) {
		fprintf(stderr, "ponid: %s: no identity of the board\n", src);
		g_board_serial[0] = '\0';
		g_board_mac[0] = '\0';
	}
}

/*
 * What goes before @value of the configuration, NULL for none there, for @f:
 * the board's data, and with -b what a new unit has; NULL where that is
 * nothing. A unit whose board has no identity keeps its configuration's.
 */
static const char *of_board(const struct field *f, const char *value)
{
	if (g_board_serial[0] == '\0')
		return NULL;
	if (strcmp(f->key, "mac") == 0)
		return g_board_mac;
	if (strcmp(f->key, "serial") == 0)
		return g_fresh || factory_serial_unset(value) ? g_board_serial :
								NULL;
	return g_fresh ? f->fresh : NULL;
}

/*
 * The settings of a VSOL V2802RH, where the image @src or the partition "mib"
 * has them: one text with every name.
 */
static bool read_mib(const char *src, char *text, size_t cap)
{
	static uint8_t raw[8192];
	char path[64];
	long n;

	if (src == NULL) {
		if (!partition("mib", path, sizeof(path)))
			return false;
		src = path;
	}
	n = read_image(src, raw, sizeof(raw));
	if (n < 0 || osk_settings(raw, (size_t)n, text, cap)) {
		fprintf(stderr, "ponid: %s: no settings of this unit\n", src);
		text[0] = '\0';
	}
	return true;
}

/* The unit's calibration of a VSOL V2802RH's laser driver, to stdout. */
static int put_calibration(const char *src, uint8_t *img, size_t cap)
{
	const uint8_t *cal;
	char path[64];
	size_t size;
	long n;
	int err;

	if (src == NULL) {
		if (!partition("osk", path, sizeof(path))) {
			fprintf(stderr, "ponid: no partition \"osk\"\n");
			return 1;
		}
		src = path;
	}
	n = read_image(src, img, cap);
	if (n < 0) {
		fprintf(stderr, "ponid: %s: %s\n", src, strerror(errno));
		return 1;
	}
	err = osk_file(img, (size_t)n, OSK_LASER, &cal, &size);
	if (!err && size != OSK_LASER_SIZE)
		err = -EINVAL;
	if (err) {
		fprintf(stderr, "ponid: %s: %s: %s\n", src, OSK_LASER, strerror(-err));
		return 1;
	}
	return fwrite(cal, 1, size, stdout) == size && fflush(stdout) == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
	static uint8_t img[IMAGE_MAX];
	static uint8_t file[FILE_MAX];
	char path[64];
	const char *src = NULL;
	const char *sec = NULL;
	const char *mib = NULL;
	bool cal = false;
	bool vsol;
	const char *want = NULL;
	bool printed = false;
	int opt;

	while ((opt = getopt(argc, argv, "bcf:m:s:h")) != -1) {
		switch (opt) {
		case 'b':
			g_fresh = true;
			break;
		case 'c':
			cal = true;
			break;
		case 'm':
			mib = optarg;
			break;
		case 'f':
			src = optarg;
			break;
		case 's':
			sec = optarg;
			break;
		default:
			fprintf(stderr, "usage: %s [-b] [-f IMAGE [-s BOARD] | -m IMAGE] [KEY]\n"
				"       %s -c [-f IMAGE]\n",
				argv[0], argv[0]);
			return opt == 'h' ? 0 : 2;
		}
	}
	if (optind < argc)
		want = argv[optind];

	if (cal)
		return put_calibration(src, img, sizeof(img));
	vsol = (src == NULL || mib != NULL) && read_mib(mib, (char *)file, sizeof(file));

	if (src == NULL && partition("sec", path, sizeof(path)))
		read_board(path);
	else if (sec != NULL)
		read_board(sec);
	if (src == NULL && !vsol && partition("config", path, sizeof(path)))
		src = path;
	if (src == NULL && !vsol) {
		fprintf(stderr,
			"ponid: no partition \"config\" in /proc/mtd\n");
		return 1;
	}

	const long imglen = vsol ? 0 : read_image(src, img, sizeof(img));

	if (imglen < 0) {
		fprintf(stderr, "ponid: %s: %s\n", src, strerror(errno));
		return 1;
	}

	for (size_t i = 0; i < ARRAY_SIZE(FIELDS); i++) {
		const char *board;
		char value[128];
		size_t filelen = 0;
		bool have;
		int err;

		if (want != NULL ? strcmp(want, FIELDS[i].key) != 0 :
				   FIELDS[i].asked)
			continue;

		if (vsol) {
			/* A new password and address, not the shipped firmware's. */
			if (FIELDS[i].asked && FIELDS[i].shape != MAC)
				continue;
			have = osk_value((const char *)file, FIELDS[i].name,
					 value, sizeof(value)) == 0;
		} else {
			err = factory_file(img, (size_t)imglen, FIELDS[i].file,
					   file, sizeof(file) - 1, &filelen);
			if (err) {
				fprintf(stderr, "ponid: %s: %s\n",
					FIELDS[i].file, strerror(-err));
				filelen = 0;
			}
			file[filelen] = '\0';
			have = factory_value((const char *)file, FIELDS[i].name,
					     value, sizeof(value)) == 0;
		}
		board = of_board(&FIELDS[i], have ? value : NULL);
		if (board != NULL)
			snprintf(value, sizeof(value), "%s", board);
		else if (!have)
			continue;
		if (FIELDS[i].asked && value[0] == '\0')
			continue;
		if (shape(&FIELDS[i], (const char *)file, value,
			  sizeof(value)) != 0) {
			/* Never the value: it may be a password. */
			fprintf(stderr, "ponid: %s: not of its form\n",
				FIELDS[i].key);
			continue;
		}

		if (want != NULL)
			printf("%s\n", value);
		else
			printf("%s=%s\n", FIELDS[i].key, value);
		printed = true;
	}

	if (!printed) {
		fprintf(stderr, "ponid: nothing found%s%s\n",
			want != NULL ? " for " : "", want != NULL ? want : "");
		return 1;
	}
	return 0;
}
