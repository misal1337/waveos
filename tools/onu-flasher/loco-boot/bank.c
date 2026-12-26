// SPDX-License-Identifier: GPL-2.0-only
/*
 * Write a whole firmware image to the bank the Loco is not running from.
 *
 *   loco-boot check LENGTH CRC <image    look at it, and at the banks; writes nothing
 *   loco-boot write LENGTH CRC <image    write it, to be started once
 *
 * Ubiquiti's updater writes the boot loader on every update, and a power cut in
 * that moment is the end of the ONU. Here the boot loader is never opened. Only
 * the partition "image_update" is, which is always the bank that is not running.
 *
 * The boot loader takes a bank for one when its start file is there, and with
 * one bank left it starts that, whatever else is set. So the other bank's start
 * file goes first, everything else is written and read back, the choice is set to
 * "the new one once", and the new start file comes last. Whenever the power goes,
 * the bank that runs now is there and is started, now or at the restart after.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "bank.h"

#define PEB 0x20000
#define HEAD 0x40		/* Ubiquiti's header */
#define TAIL 20
#define LOADER 8		/* blocks of the image that are the boot loader's */
#define KEEP 8			/* the first blocks of a bank: the start file, and spare */
#define MAX_IMAGE (32 << 20)

#ifdef SIM
#include "../tests/bank-sim.h"
#else
#include <dirent.h>
#include <mtd/mtd-user.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>

struct dev { int fd, blocks, node; unsigned size; };

static int running_number(void);
static int number(struct dev *d, uint8_t *buf);

/* The partition NAME, as /proc/mtd has it, and only at the size it must have. */
static int dev_open(struct dev *d, const char *name, int rw)
{
	char line[128], want[40], path[24];
	struct mtd_info_user in;
	FILE *f = fopen("/proc/mtd", "r");

	d->fd = d->node = -1;
	d->blocks = 0;
	snprintf(want, sizeof(want), "\"%s\"\n", name);
	while (f && fgets(line, sizeof(line), f)) {
		char *q = strchr(line, '"');
		if (q && !strcmp(q, want))
			sscanf(line, "mtd%d:", &d->node);
	}
	if (f)
		fclose(f);
	if (d->node < 0)
		return -1;
	snprintf(path, sizeof(path), "/dev/mtd%d", d->node);
	d->fd = open(path, rw ? O_RDWR | O_SYNC : O_RDONLY);
	if (d->fd < 0 || ioctl(d->fd, MEMGETINFO, &in))
		return -1;
	d->size = in.size;
	d->blocks = (in.size + PEB - 1) / PEB;
	return in.erasesize == PEB && in.writesize == 2048 && in.size % PEB == 0 ? 0 : -1;
}

static int dev_bad(struct dev *d, int b)
{
	loff_t at = (loff_t)b * PEB;

	return ioctl(d->fd, MEMGETBADBLOCK, &at) != 0;
}

static int dev_erase(struct dev *d, int b)
{
	struct erase_info_user e = { .start = b * PEB, .length = PEB };

	return ioctl(d->fd, MEMERASE, &e);
}

static int dev_rw(struct dev *d, int b, void *buf, int wr)
{
	if (lseek(d->fd, (off_t)b * PEB, SEEK_SET) < 0)
		return -1;
	for (int o = 0; o < PEB; o += 2048) {
		char *p = (char *)buf + o;
		int i = 0;

		/* A partition may end inside a block. */
		if (!wr && (unsigned)b * PEB + o >= d->size) {
			memset(p, 0xff, 2048);
			continue;
		}

		/* An empty page stays erased, for UBI and for the file system. */
		while (wr && i < 2048 && (uint8_t)p[i] == 0xff)
			i++;
		if (wr && i == 2048) {
			if (lseek(d->fd, 2048, SEEK_CUR) < 0)
				return -1;
			continue;
		}
		if ((wr ? write(d->fd, p, 2048) : read(d->fd, p, 2048)) != 2048)
			return -1;
	}
	return 0;
}

/* Memory for the image and some to spare, the page cache counted as free. */
static int room_for(uint32_t len)
{
	char line[128];
	unsigned long kb = 0, v;
	FILE *f = fopen("/proc/meminfo", "r");

	while (f && fgets(line, sizeof(line), f))
		if (sscanf(line, "MemFree: %lu", &v) == 1 || sscanf(line, "Cached: %lu", &v) == 1)
			kb += v;
	if (f)
		fclose(f);
	return kb > len / 1024 + 8000;
}

/* Which start file numbers are LocoOS's, on the data partition both banks see. */
#define MARKS "/data/locoos/banks"

static int marked(int number, char *version, size_t size)
{
	char line[96], v[64];
	int n, found = 0;
	FILE *f = fopen(MARKS, "r");

	while (f && fgets(line, sizeof(line), f))
		if (sscanf(line, "%d %63s", &n, v) == 2 && n == number) {
			found = 1;
			if (version)
				snprintf(version, size, "%s", v);
		}
	if (f)
		fclose(f);
	return found;
}

/* NUMBER is LocoOS VERSION from now on, or with NULL nobody's. */
static void mark(int number, const char *version)
{
	char line[96], all[2048] = "";
	int n;
	FILE *f = fopen(MARKS, "r");

	while (f && fgets(line, sizeof(line), f))
		if (sscanf(line, "%d ", &n) == 1 && n != number && strlen(all) + sizeof(line) < sizeof(all))
			strcat(all, line);
	if (f)
		fclose(f);
	else if (!version)
		return;
	mkdir("/data/locoos", 0755);
	f = fopen(MARKS ".new", "w");
	if (!f)
		return;
	fputs(all, f);
	if (version)
		fprintf(f, "%d %s\n", number, version);
	if (fflush(f) || fsync(fileno(f))) {
		fclose(f);
		unlink(MARKS ".new");
		return;
	}
	fclose(f);
	rename(MARKS ".new", MARKS);
}

static void line_of(const char *path, char *out, size_t size)
{
	FILE *f = fopen(path, "r");

	out[0] = 0;
	if (f && fgets(out, size, f))
		out[strcspn(out, "\r\n")] = 0;
	if (f)
		fclose(f);
}

/* What the flasher shows: KEY value, a line each, and DONE. */
static int part_there(const char *name)
{
	struct dev d;

	dev_open(&d, name, 0);
	if (d.fd >= 0)
		close(d.fd);
	return d.node >= 0;
}

/* The kernel tells the bank of the next start; which one runs follows. */
static int running_bank(int mine, int theirs)
{
	int next = boot_next();

	if (next >= 0 && theirs >= 0 && (boot_state() == '1') != (mine < theirs))
		next = 1 - next;
	return next;
}

int bank_info(void)
{
	static uint8_t buf[PEB];
	char v[64] = "", loco[64] = "";
	struct dev other;
	int mine = running_number(), theirs = -2, trial;

	if (access("/etc/UBNTUF_LOCO", F_OK)) {
		puts("DEVICE other\nDONE");
		return 0;
	}
	puts("DEVICE loco");
	if (!dev_open(&other, "image_update", 0))
		theirs = number(&other, buf);
	trial = boot_state();
	printf("BANK %d\n", running_bank(mine, theirs));
	/* 4.x splits the small SPI chip in "sec" and others; 3.x has it in one piece. */
	printf("SPI %s\n", part_there("sec") ? "sec" : part_there("spi_flash") ? "spi_flash" : "none");
	printf("RUNNING %d\nOTHER %d\nSTATE %c\n", mine, theirs, trial ? trial : '?');
	line_of("/bootfs/etc/image_version", v, sizeof(v));
	line_of("/opt/locoos/version", loco, sizeof(loco));
	printf("RUNNING_BASE %s\nRUNNING_LOCOOS %s\n", v, loco);
	v[0] = loco[0] = 0;
	if (theirs >= 0) {
		mkdir("/var/lfl-other", 0755);
		if (!mount("mtd:bootfs_update", "/var/lfl-other", "jffs2", MS_RDONLY, NULL)) {
			line_of("/var/lfl-other/etc/image_version", v, sizeof(v));
			umount("/var/lfl-other");
		}
		rmdir("/var/lfl-other");
		marked(theirs, loco, sizeof(loco));
	}
	printf("OTHER_BASE %s\nOTHER_LOCOOS %s\nDONE\n", v, loco);
	return 0;
}

/* The number of the start file in the file system the running kernel came from. */
static int running_number(void)
{
	DIR *d = opendir("/bootfs");
	struct dirent *e;
	int n = -1;

	while (d && (e = readdir(d)))
		if (!strncmp(e->d_name, "cferam.", 7))
			n = n < 0 ? atoi(e->d_name + 7) : -2;
	if (d)
		closedir(d);
	return n;
}
#endif

static int settle(void);
static uint32_t crc_table[256];

static uint32_t crc(uint32_t c, const uint8_t *p, size_t n)
{
	if (!crc_table[1])
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t v = i;
			for (int k = 0; k < 8; k++)
				v = v & 1 ? v >> 1 ^ 0xedb88320 : v >> 1;
			crc_table[i] = v;
		}
	while (n--)
		c = c >> 8 ^ crc_table[(c ^ *p++) & 255];
	return c;
}

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static int no(const char *why)
{
	printf("no: %s\n", why);
	fflush(stdout);
	return 1;
}

/* LocoOS signs its images at the very end of the file system's last block, where
 * Ubiquiti's have nothing: "LocoOS", its version. NULL for any other image. */
static const char *locoos_version(const uint8_t *im, uint32_t len)
{
	const char *m = (const char *)im + len - TAIL - 64;

	if (memcmp(m, "LocoOS", 7) || m[63] || !m[7])
		return NULL;
	for (const char *c = m + 7; *c; c++)
		if (!strchr("0123456789abcdefghijklmnopqrstuvwxyz.-", *c))
			return NULL;
	return m + 7;
}

/*
 * The name of the start file in a block: "cferam.NNN" in the directory entry of
 * the highest version. NULL when the block has none.
 */
static uint8_t *start_name(uint8_t *b)
{
	uint8_t *found = NULL;
	uint32_t best = 0;

	for (uint32_t o = 0; o + 12 <= PEB;) {
		uint8_t *n = b + o;
		uint32_t len = be32(n + 4);

		if (n[0] != 0x19 || n[1] != 0x85 || len < 12 || len > PEB - o)
			break;
		if (n[2] == 0xe0 && n[3] == 1 && len >= 0x28 + 10 && n[0x1c] == 10 &&
		    !memcmp(n + 0x28, "cferam.", 7) && be32(n + 0x14) && be32(n + 0x10) > best) {
			best = be32(n + 0x10);
			found = n;
		}
		o += (len + 3) & ~3u;
	}
	return found;
}

/* The number of a bank's start file, -1 when it has none, -2 when it cannot be read. */
static int number(struct dev *d, uint8_t *buf)
{
	for (int b = 0; b < KEEP; b++) {
		uint8_t *n;

		if (dev_bad(d, b))
			continue;
		if (dev_rw(d, b, buf, 0))
			return -2;
		n = start_name(buf);
		if (n) {
			for (int i = 0; i < 3; i++)
				if (n[0x2f + i] < '0' || n[0x2f + i] > '9')
					return -2;
			return (n[0x2f] - '0') * 100 + (n[0x30] - '0') * 10 + n[0x31] - '0';
		}
	}
	return -1;
}

/* Why the image cannot be written, or NULL; its blocks after the boot loader's. */
static const char *look(uint8_t *im, uint32_t len, uint8_t **blocks, int *count)
{
	static const uint8_t trailer[16] = { 0, 0, 0x57, 0x32, 0, 0, 0x68, 0x48,
					     0, 0, 0, 3, 0, 0, 0x80, 2 };
	uint32_t body, ubi = 0, n;

	if (len < HEAD + (LOADER + 4) * PEB + TAIL || memcmp(im, "UBNT", 4) ||
	    memcmp(im + 7, "UF_LOCO.bcm96848.v", 18) && memcmp(im + 8, "UF_LOCO.bcm96848.v", 18))
		return "this is not a UFiber Loco image";
	if (crc(~0u, im, len - TAIL) != be32(im + len - TAIL))
		return "the image is damaged";
	if (memcmp(im + len - 16, trailer, 16))
		return "the image is for another kind of flash";
	body = len - HEAD - TAIL;
	if (body % PEB)
		return "the image does not end at a block";
	n = body / PEB;
	for (uint32_t i = 0; i < n; i++) {
		uint8_t *b = im + HEAD + i * PEB;
		int is_fs = b[0] == 0x19 && b[1] == 0x85;

		if (i < LOADER ? is_fs : i == LOADER && !start_name(b))
			return "the image has another layout";
		if (i > LOADER && start_name(b))
			return "the image has two start files";
		if (!memcmp(b, "UBI#", 4)) {
			if (!ubi)
				ubi = i;
			if (crc(~0u, b, 60) != be32(b + 60) || memcmp(b + 2048, "UBI!", 4) ||
			    crc(~0u, b + 2048, 60) != be32(b + 2048 + 60))
				return "a block of the file system is damaged";
		} else if (ubi) {
			return "the image has another layout";
		}
	}
	if (ubi < LOADER + 2 || memcmp(im + HEAD + ubi * PEB - 0x100, "BcmFs-ubifs", 11))
		return "the image has another layout";
	*blocks = im + HEAD + LOADER * PEB;
	*count = n - LOADER;
	return NULL;
}

static int put(struct dev *d, int at, uint8_t *data, uint8_t *back)
{
	if (dev_rw(d, at, data, 1) || dev_rw(d, at, back, 0))
		return -1;
	return memcmp(data, back, PEB) ? -1 : 0;
}

/* A partition to the standard output, without its empty pages: for each block 'B'
 * or, for a bad one, 'X'; 8 bytes that tell which of its 64 pages follow; those.
 * Then 'E' and the CRC32 of the whole partition, empty pages and bad blocks 0xff. */
static int out(const void *p, size_t n)
{
	return fwrite(p, 1, n, stdout) == n ? 0 : -1;
}

int bank_dump(const char *name)
{
	static uint8_t buf[PEB];
	uint32_t c = ~0u;
	uint8_t end[5];
	struct dev d;

	if (dev_open(&d, name, 0) && !d.blocks)
		return 1;
	for (int b = 0; b < d.blocks; b++) {
		uint8_t map[9] = { 'B' };

		if (dev_bad(&d, b)) {
			map[0] = 'X';
			memset(buf, 0xff, PEB);
		} else if (dev_rw(&d, b, buf, 0)) {
			return 1;
		}
		c = crc(c, buf, PEB);
		for (int p = 0; p < 64; p++)
			for (int i = 0; i < 2048; i++)
				if (buf[p * 2048 + i] != 0xff) {
					map[1 + p / 8] |= 0x80 >> p % 8;
					break;
				}
		if (out(map, 9))
			return 1;
		for (int p = 0; p < 64; p++)
			if (map[1 + p / 8] & 0x80 >> p % 8 && out(buf + p * 2048, 2048))
				return 1;
	}
	c = ~c;
	end[0] = 'E', end[1] = c >> 24, end[2] = c >> 16, end[3] = c >> 8, end[4] = c;
	return out(end, 5) || fflush(stdout) ? 1 : 0;
}

/* Which of the two the running bank is, by the numbers of the start files. */
const char *bank_which(void)
{
	static uint8_t buf[PEB];
	struct dev other;
	int mine = running_number(), theirs;

	if (mine < 0 || dev_open(&other, "image_update", 0))
		return NULL;
	theirs = number(&other, buf);
	return theirs == -2 ? NULL : theirs == -1 ? "only" : mine > theirs ? "newest" : "older";
}

int bank_write(int argc, char **argv)
{
	int really = !strcmp(argv[1], "write");
	uint32_t len, got = 0;
	uint8_t *im, *back, *data, *n;
	struct dev run, other;
	int count, mine, theirs, next, start = -1, at, room = 0, state;
	const char *why, *locoos;

	if (argc != 4)
		return 2;
	len = strtoul(argv[2], NULL, 10);
	if (len < 1 << 20 || len > MAX_IMAGE)
		return no("the length cannot be right");
	if (!room_for(len))
		return no("too little free memory; restart the ONU and try again");
	im = malloc(len + 1);
	back = malloc(PEB);
	if (!im || !back)
		return no("not enough memory");
	while (got <= len) {
		ssize_t r = read(0, im + got, len + 1 - got);

		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			break;
		got += r;
	}
	if (got != len || ~crc(~0u, im, len) != strtoul(argv[3], NULL, 16))
		return no("the image did not arrive whole");
	why = look(im, len, &data, &count);
	if (why)
		return no(why);
	locoos = locoos_version(im, len);

	if (dev_open(&run, "image", 0) || dev_open(&other, "image_update", really))
		return no("the banks are not as expected");
	if (run.node == other.node || run.blocks != other.blocks || other.blocks < 400)
		return no("the banks are not as expected");
	if (really && settle())
		return 1;
	mine = number(&run, back);
	theirs = number(&other, back);
	if (!really && theirs == 999 && mine > 0 && mine < 999)
		theirs = mine - 1;		/* as settle() leaves it */
	if (mine < 0 || theirs == -2 || mine == theirs)
		return no("the running bank's number cannot be read");
	if (running_number() != mine)
		return no("the running bank is not the one it should be");
	/* On trial the other bank is the way back: it is not to be written over. */
	state = boot_state();
	if (theirs >= 0 && !(state == '0' && mine > theirs) && !(state == '1' && mine < theirs))
		return no("the running firmware is on trial; keep it or go back first");
	next = (mine > theirs ? mine : theirs) + 1;
	if (next > 998)
		return no("the banks' order must be put right first: start the other bank, then this one again, and flash then");
	for (int b = 0; b < other.blocks; b++) {
		if (dev_bad(&other, b))
			continue;
		if (b < KEEP && start < 0)
			start = b;
		if (b >= KEEP)
			room++;
	}
	if (start < 0 || room < count + 41)
		return no("the other bank has too many bad blocks");
	printf("banks: running %d, other %d, new %d\n", mine, theirs, next);
	if (!really) {
		puts("ok");
		return 0;
	}

	mark(next, NULL);
	n = start_name(data);
	n[0x2f] = '0' + next / 100;
	n[0x30] = '0' + next / 10 % 10;
	n[0x31] = '0' + next % 10;
	{
		uint32_t c = crc(0, n + 0x28, 10);
		n[0x24] = c >> 24, n[0x25] = c >> 16, n[0x26] = c >> 8, n[0x27] = c;
	}

	puts("erasing");
	fflush(stdout);
	for (int b = 0; b < other.blocks; b++)
		if (!dev_bad(&other, b) && dev_erase(&other, b))
			return no("a block cannot be erased; the running firmware is untouched");
	/* The start file's place in the row stays empty, as Ubiquiti's updater leaves it. */
	for (at = KEEP; dev_bad(&other, at); at++)
		;
	at++;
	for (int i = 1; i < count; i++, at++) {
		while (at < other.blocks && dev_bad(&other, at))
			at++;
		if (at >= other.blocks || put(&other, at, data + i * PEB, back))
			return no("a block was not written right; the running firmware is untouched");
		printf("writing %d %d\n", i, count);
		fflush(stdout);
	}
	if (number(&other, back) != -1)
		return no("the other bank is not empty; the running firmware is untouched");
	if (boot_set('2') || boot_state() != '2')
		return no("the start choice was refused; the running firmware is untouched");
	if (put(&other, start, data, back) || number(&other, back) != next) {
		dev_erase(&other, start);
		boot_set('0');
		return no("the start file was not written right; the running firmware is untouched");
	}
	mark(next, locoos);
	printf("ok %d\n", next);
	return 0;
}

/*
 * '0' starts the newest bank, '1' the older one, '2' the newest once. Told '0'
 * while it is '1', Ubiquiti's kernel turns the order of the banks round as well
 * (kerSysSetBootImageState): it gives the other bank the number 999, and the
 * bank that was to stay is the older one then. By way of '2' it does not.
 */
int boot_set(int want)
{
	if (want == '0' && boot_state() == '1' && kernel_set('2'))
		return -1;
	return kernel_set(want);
}

/*
 * LocoOS 0.1 kept itself that way: the other bank has the number 999 since. The
 * kernel, told that the running bank is the one to start ('5' the first, '6'
 * the second), gives the other one the number below it.
 */
static int settle(void)
{
	static uint8_t buf[PEB];
	struct dev other;
	int mine = running_number(), bank;

	if (mine < 1 || mine >= 999 || dev_open(&other, "image_update", 0) || number(&other, buf) != 999)
		return 0;
	bank = running_bank(mine, 999);
	if ((bank != 0 && bank != 1) || kernel_set('5' + bank) || dev_open(&other, "image_update", 0) ||
	    number(&other, buf) != mine - 1 || boot_state() != '0')
		return no("the order of the banks could not be put right");
	return 0;
}

/* Start the other bank from the next start on: a LocoOS in the newest one once,
 * on trial, as only that has somebody to say it stays; anything else for good. */
int bank_switch(void)
{
	static uint8_t buf[PEB];
	struct dev other;
	int mine, theirs, want;

	if (settle())
		return 1;
	mine = running_number();
	if (mine < 0 || dev_open(&other, "image_update", 0) || (theirs = number(&other, buf)) < 0)
		return no("the other bank holds no firmware");
	want = theirs < mine ? '1' : marked(theirs, NULL, 0) ? '2' : '0';
	if (boot_set(want) || boot_state() != want)
		return no("the start choice was refused");
	puts(want == '2' ? "ok once" : "ok");
	return 0;
}
