// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The update of a board that holds one system, the VSOL V2802RH: 4 MiB of
 * flash have no room for a second one, so the new system goes over the
 * running one.
 *
 * The file is the one the maker's own update page takes, so that one file
 * does for both, and the maker's firmware can go back through ours. It is a
 * header of 64 bytes and a payload. Ours holds the kernel at 0, the root
 * filesystem at SINGLE_ROOTFS and, behind it, a trailer: "WaveOSv1", the
 * version in 32 bytes and the SHA-256 of all of the payload before that sum.
 *
 * The whole file is held in memory and checked before anything is written.
 * The caller then gets its answer, and a child goes on: it locks itself into
 * memory, stops init and every other process, since a page of theirs read
 * from a half-written flash would end them, and init with them the kernel;
 * feeds the watchdog in init's place; writes the blocks that differ, reading
 * each back; and restarts the board. The settings have a partition of their
 * own, which is not touched.
 */

#define _GNU_SOURCE

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/reboot.h>
#include <sys/syscall.h>
#include <sys/wait.h>

#include <linux/watchdog.h>
#include <mtd/mtd-user.h>
#include <zlib.h>

#include "sha256.h"
#include "single.h"

#define HEAD 64u
#define TRAILER (8u + 32u + SHA256_LEN)
#define MAX_FILE SINGLE_MAX_FILE
#define PASSES 5

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* The Internet checksum's sum of @len bytes. */
static uint32_t sum16(const uint8_t *p, size_t len)
{
	uint32_t s = 0;
	size_t i;

	for (i = 0; i < len; i++) {
		s += i & 1 ? p[i] : (uint32_t)p[i] << 8;
		s = (s & 0xffff) + (s >> 16);
	}
	return s;
}

/* A version's text of at most @len bytes, printable ones only. */
static bool take_version(char out[33], const uint8_t *p, size_t len)
{
	size_t i;

	for (i = 0; i < len && p[i]; i++) {
		if (p[i] <= 0x20 || p[i] > 0x7e)
			return false;
		out[i] = (char)p[i];
	}
	out[i] = '\0';
	return i > 0;
}

/* Our payload: kernel, root filesystem and trailer, each whole. */
static const char *parse_ours(const uint8_t *p, uint32_t len, struct single_file *f)
{
	const uint8_t *fs = p + SINGLE_ROOTFS, *t;
	uint8_t head[64], sum[SHA256_LEN];
	struct sha256 s;
	uint32_t size, used;

	if (len < SINGLE_ROOTFS + 96 + TRAILER)
		return "the file is cut short";
	memcpy(head, p, sizeof(head));
	memset(head + 4, 0, 4);
	size = be32(p + 12);
	if (be32(p) != 0x27051956 || crc32(0, head, sizeof(head)) != be32(p + 4) ||
	    size > SINGLE_ROOTFS - 64 || crc32(0, p + 64, size) != be32(p + 24))
		return "the kernel in the file is damaged";
	if (memcmp(fs, "hsqs", 4) || fs[44] || fs[45] || fs[46] || fs[47])
		return "the file holds no root filesystem";
	used = (uint32_t)fs[43] << 24 | (uint32_t)fs[42] << 16 | (uint32_t)fs[41] << 8 | fs[40];
	if (used > len - SINGLE_ROOTFS - TRAILER)
		return "the root filesystem in the file is cut short";
	t = p + len - TRAILER;
	if (memcmp(t, "WaveOSv1", 8) || !take_version(f->version, t + 8, 32))
		return "the file is not WaveOS for this board";
	sha256_init(&s);
	sha256_update(&s, p, len - SHA256_LEN);
	sha256_final(&s, sum);
	if (memcmp(sum, t + 40, SHA256_LEN))
		return "the file is damaged";
	f->shipped = false;
	f->image = p;
	f->len = len;
	return NULL;
}

const char *single_parse(const uint8_t *buf, size_t len, struct single_file *f)
{
	static const uint8_t mark[4] = { 0x4a, 0x5b, 0x2c, 0x6d };

	memset(f, 0, sizeof(*f));
	if (len < 0x90c4 || be32(buf) != 0xa0000003)
		return "this is not a firmware file for this board";
	if (be32(buf + 8) != len - HEAD)
		return "the file is cut short";
	if (be32(buf + 4) != 0x80000000 || be32(buf + 0x34) != 0x10 ||
	    be32(buf + 0x3c) != 0xbfc00000 + SINGLE_FLASH ||
	    memcmp(buf + 0x80, mark, 4) || memcmp(buf + 0x84, "weblogounknow", 14))
		return "the file is for another board";
	if (sum16(buf + HEAD, len - HEAD) + ((uint32_t)buf[0x10] << 8 | buf[0x11]) != 0xffff)
		return "the file is damaged";
	if (!(buf[0x12] & 1)) {
		if (len > MAX_FILE)
			return "the file is too large";
		return parse_ours(buf + HEAD, (uint32_t)(len - HEAD), f);
	}
	/* The maker's: its header goes to the flash as well. */
	if (len > SINGLE_ROOM)
		return "the file is too large";
	if (memcmp(buf + 0x40, mark, 4) || !take_version(f->version, buf + 0x44, 32))
		return "the file names no version";
	f->shipped = true;
	f->image = buf;
	f->len = (uint32_t)len;
	return NULL;
}

static int mtd_number(const char *root, const char *name)
{
	char path[512], line[256], want[40];
	int num = -1;
	FILE *f;

	snprintf(path, sizeof(path), "%s/proc/mtd", root);
	snprintf(want, sizeof(want), "\"%s\"", name);
	f = fopen(path, "re");
	if (!f)
		return -1;
	while (num < 0 && fgets(line, sizeof(line), f))
		if (strstr(line, want) && sscanf(line, "mtd%d:", &num) != 1)
			num = -1;
	fclose(f);
	return num;
}

bool single_board(const char *root)
{
	return mtd_number(root, "osk") >= 0 && mtd_number(root, "k0") >= 0 &&
	       mtd_number(root, "r0") >= 0 && mtd_number(root, "k1") < 0;
}

/* The two partitions a file covers, in the order they lie in the flash. */
struct area {
	int fd;
	bool mtd;
	uint32_t from, size, erase;
};

static int area_open(const char *root, const char *name, uint32_t from, uint32_t size,
		     struct area *a)
{
	struct mtd_info_user mi;
	char path[512];

	snprintf(path, sizeof(path), "%s/dev/mtd%d", root, mtd_number(root, name));
	a->fd = open(path, O_RDWR | O_CLOEXEC);
	if (a->fd < 0)
		return -1;
	a->from = from;
	a->size = size;
	a->erase = 0x1000;
	a->mtd = !ioctl(a->fd, MEMGETINFO, &mi);
	if (a->mtd) {
		a->erase = mi.erasesize;
		if (mi.size != size)
			return -1;
	}
	return size % a->erase || a->erase > 0x10000 ? -1 : 0;
}

int single_clear(const char *root)
{
	static uint8_t block[0x10000];
	bool strange = false;
	struct area a;
	uint32_t off, i;

	if (area_open(root, "config", 0, 0x20000, &a))
		return 1;
	for (off = 0; off < a.size; off += a.erase) {
		if (pread(a.fd, block, a.erase, off) != (ssize_t)a.erase) {
			close(a.fd);
			return 1;
		}
		/* A JFFS2 node starts a block that holds any. */
		if (block[0] == 0x19 && block[1] == 0x85) {
			close(a.fd);
			return 0;
		}
		for (i = 0; i < a.erase && !strange; i++)
			strange = block[i] != 0xff;
	}
	memset(block, 0xff, sizeof(block));
	for (off = 0; strange && off < a.size; off += a.erase) {
		struct erase_info_user e = { .start = off, .length = a.erase };

		if (a.mtd ? ioctl(a.fd, MEMERASE, &e) != 0 :
			    pwrite(a.fd, block, a.erase, off) != (ssize_t)a.erase) {
			close(a.fd);
			return 1;
		}
	}
	close(a.fd);
	return 0;
}

static int watchdog = -1;

static void feed(void)
{
	if (watchdog >= 0)
		ioctl(watchdog, WDIOC_KEEPALIVE, 0);
}

/* Write what differs of @f into @a. Return: how many blocks are still wrong. */
static unsigned int area_write(struct area *a, const struct single_file *f, uint8_t *block,
			       uint8_t *back)
{
	unsigned int wrong = 0;
	uint32_t off;

	for (off = 0; off < a->size && a->from + off < f->len; off += a->erase) {
		uint32_t n = f->len - a->from - off;
		struct erase_info_user e = { .start = off, .length = a->erase };

		feed();
		if (n > a->erase)
			n = a->erase;
		memset(block, 0xff, a->erase);
		memcpy(block, f->image + a->from + off, n);
		if (pread(a->fd, back, a->erase, off) == (ssize_t)a->erase &&
		    !memcmp(back, block, a->erase))
			continue;
		if (a->mtd)
			ioctl(a->fd, MEMERASE, &e);
		if (pwrite(a->fd, block, a->erase, off) != (ssize_t)a->erase ||
		    pread(a->fd, back, a->erase, off) != (ssize_t)a->erase ||
		    memcmp(back, block, a->erase))
			wrong++;
	}
	return wrong;
}

/* The watchdog that init holds open and feeds. */
static void take_watchdog(void)
{
	char path[300], to[64];
	struct dirent *d;
	int init;
	DIR *dir = opendir("/proc/1/fd");

	if (!dir)
		return;
	init = (int)syscall(SYS_pidfd_open, 1, 0);
	while (init >= 0 && watchdog < 0 && (d = readdir(dir))) {
		ssize_t n;

		snprintf(path, sizeof(path), "/proc/1/fd/%s", d->d_name);
		n = readlink(path, to, sizeof(to) - 1);
		if (n <= 0)
			continue;
		to[n] = '\0';
		if (!strncmp(to, "/dev/watchdog", 13))
			watchdog = (int)syscall(SYS_pidfd_getfd, init, atoi(d->d_name), 0);
	}
	closedir(dir);
	if (init >= 0)
		close(init);
}

/* Whether init feeds a watchdog that this program could not take over. */
static bool stop_all(void)
{
	int status;

	take_watchdog();
	if (watchdog < 0 && !access("/dev/watchdog", F_OK))
		return false;
	if (ptrace(PTRACE_SEIZE, 1, NULL, NULL) || ptrace(PTRACE_INTERRUPT, 1, NULL, NULL) ||
	    waitpid(1, &status, __WALL) != 1)
		return false;
	kill(-1, SIGSTOP);
	return true;
}

static void note(const char *text)
{
	int fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);

	if (fd < 0)
		return;
	dprintf(fd, "onu-update: %s\n", text);
	close(fd);
}

static int install(const char *root, const struct single_file *f, bool reset)
{
	const bool real = !*root;
	struct area a[2];
	uint8_t *block = malloc(0x10000), *back = malloc(0x10000);
	unsigned int wrong = 1;
	int pass;

	if (!block || !back || area_open(root, "k0", 0, SINGLE_ROOTFS, &a[0]) ||
	    area_open(root, "r0", SINGLE_ROOTFS, SINGLE_ROOM - SINGLE_ROOTFS, &a[1])) {
		note("the flash cannot be opened: nothing was written");
		return 1;
	}
	if (real) {
		if (mlockall(MCL_CURRENT | MCL_FUTURE)) {
			note("not enough memory: nothing was written");
			return 1;
		}
		if (reset && system("/usr/sbin/onu-factory-reset keep-running"))
			note("the settings were not reset");
		sync();
		if (!stop_all()) {
			note("the system could not be stopped: nothing was written");
			return 1;
		}
	}
	for (pass = 0; pass < PASSES && wrong; pass++)
		wrong = area_write(&a[0], f, block, back) + area_write(&a[1], f, block, back);
	if (!real)
		return wrong ? 1 : 0;
	reboot(RB_AUTOBOOT);
	return 1;
}

unsigned int single_install_alone(const char *root, const struct single_file *f, int wd)
{
	uint8_t *block = malloc(0x10000), *back = malloc(0x10000);
	unsigned int wrong = UINT_MAX;
	struct area a[2] = { { .fd = -1 }, { .fd = -1 } };
	int pass;

	watchdog = wd;
	if (block && back && !area_open(root, "k0", 0, SINGLE_ROOTFS, &a[0]) &&
	    !area_open(root, "r0", SINGLE_ROOTFS, SINGLE_ROOM - SINGLE_ROOTFS, &a[1]) &&
	    (*root || !mlockall(MCL_CURRENT | MCL_FUTURE)))
		for (pass = 0; pass < PASSES && wrong; pass++)
			wrong = area_write(&a[0], f, block, back) +
				area_write(&a[1], f, block, back);
	if (a[0].fd >= 0)
		close(a[0].fd);
	if (a[1].fd >= 0)
		close(a[1].fd);
	free(block);
	free(back);
	return wrong;
}

static int refuse(const char *why)
{
	fprintf(stderr, "onu-update: %s\n", why);
	return 1;
}

int single_write(const char *root, int fd, bool reset, bool check_only)
{
	/* One byte more than the largest file tells a file that is too large. */
	uint8_t *buf = mmap(NULL, MAX_FILE + 1, PROT_READ | PROT_WRITE,
			    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	uint8_t sum[SHA256_LEN];
	struct single_file f;
	struct sha256 s;
	const char *why;
	size_t len = 0;
	unsigned int i;
	pid_t pid;

	if (buf == MAP_FAILED)
		return refuse("not enough memory for the file");
	while (len <= MAX_FILE) {
		ssize_t n = read(fd, buf + len, MAX_FILE + 1 - len);

		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0)
			return refuse("the file could not be read");
		if (!n)
			break;
		len += (size_t)n;
	}
	if (len > MAX_FILE)
		return refuse("the file is too large");
	why = single_parse(buf, len, &f);
	if (why)
		return refuse(why);
	sha256_init(&s);
	sha256_update(&s, buf, len);
	sha256_final(&s, sum);
	printf("BANK=0\nVERSION=%s\nSHIPPED=%d\nSIGNATURE=none\nSHA256=", f.version, f.shipped);
	for (i = 0; i < SHA256_LEN; i++)
		printf("%02x", sum[i]);
	putchar('\n');
	fflush(stdout);
	if (check_only)
		return 0;
	if (*root)
		return install(root, &f, reset);
	pid = fork();
	if (pid < 0)
		return refuse("the update could not start");
	if (pid)
		return 0;
	setsid();
	signal(SIGHUP, SIG_IGN);
	signal(SIGTERM, SIG_IGN);
	signal(SIGPIPE, SIG_IGN);
	for (i = 0; i < 3; i++)
		close((int)i);
	/* The descriptors 0 to 2 stay taken, so that no flash gets one. */
	if (open("/dev/null", O_RDWR) != 0 || dup(0) != 1 || dup(0) != 2)
		_exit(1);
	/* The page gets its answer first. */
	sleep(3);
	_exit(install(root, &f, reset));
}
