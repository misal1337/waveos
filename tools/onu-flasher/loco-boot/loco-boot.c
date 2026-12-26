// SPDX-License-Identifier: GPL-2.0-only
/*
 * loco-boot: which firmware bank the Loco starts next.
 *
 *   loco-boot state   say it: new, old or once
 *   loco-boot which   the running bank is the newest, the older, or the only one
 *   loco-boot switch  start the other bank from the next start on
 *   loco-boot info    what there is, for the flasher; dump NAME: a partition
 *   loco-boot next    the bank the next start takes, 0 or 1, and "once"
 *   loco-boot once    start the newest bank once, then the other one again
 *   loco-boot keep    start the newest bank from now on
 *   loco-boot back    start the other bank from now on
 *   loco-boot restart restart the ONU, also when its programs hang on the way
 *
 *   loco-boot check|write LENGTH CRC <image   see bank.c
 *
 * The boot loader keeps one digit in the name of a file on the data partition
 * (/data/boot_state_N). On 2 it starts the newest bank and writes 1 before it
 * does, so that any later restart, also a power cut, starts the other bank.
 */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/reboot.h>
#include <unistd.h>
#include "bank.h"

struct board_parms {		/* 32-bit, as the kernel's board driver takes it */
	char *string;
	char *buf;
	int strlen;
	int offset;
	int action;
	int result;
};

#define BOARD_IMAGE_OP _IOWR('B', 32, struct board_parms)
#define GET_STATE '9'

static int image_op(int what)
{
	static char none[] = "";
	struct board_parms p = { .buf = none, .offset = what, .result = -1 };
	int fd = open("/dev/brcmboard", O_RDWR), rc;

	if (fd < 0) {
		perror("/dev/brcmboard");
		return -1;
	}
	rc = ioctl(fd, BOARD_IMAGE_OP, &p);
	if (rc < 0)
		perror("ioctl");
	close(fd);
	return rc < 0 ? -1 : p.result;
}

/* The digit in the name of /data/boot_state_N, as the kernel finds it: the first there is. */
int boot_state(void)
{
	char path[] = "/data/boot_state_0";

	for (char c = '0'; c <= '2'; c++) {
		path[sizeof(path) - 2] = c;
		if (!access(path, F_OK))
			return c;
	}
	return 0;
}

int boot_next(void)
{
	int now = image_op(GET_STATE);

	/* 5 and 6 are the first and the second bank, 7 and 8 the same, once. */
	return now < '5' || now > '8' ? -1 : (now - '5') & 1;
}

int kernel_set(int what)
{
	return image_op(what);
}

/*
 * Ubiquiti's own restart runs scripts, and one that hangs leaves the ONU off
 * the network until its power is pulled. It gets 25 s; then the kernel restarts.
 */
static int restart(void)
{
	pid_t p = fork();

	if (p < 0)
		reboot(RB_AUTOBOOT);
	if (p)
		return p < 0;
	setsid();
	signal(SIGTERM, SIG_IGN);
	signal(SIGHUP, SIG_IGN);
	sync();
	if (!fork()) {
		signal(SIGTERM, SIG_DFL);
		execl("/sbin/reboot", "reboot", (char *)NULL);
		_exit(127);
	}
	sleep(25);
	sync();
	reboot(RB_AUTOBOOT);
	return 1;
}

int main(int argc, char **argv)
{
	const char *c = argc == 2 ? argv[1] : "";
	int want = !strcmp(c, "once") ? '2' : !strcmp(c, "keep") ? '0' :
		   !strcmp(c, "back") ? '1' : 0;
	int now;

	_Static_assert(BOARD_IMAGE_OP == 0xc0184220, "the board driver's number");
	if (argc == 4 && (!strcmp(argv[1], "check") || !strcmp(argv[1], "write")))
		return bank_write(argc, argv);
	if (argc == 3 && !strcmp(argv[1], "dump"))
		return bank_dump(argv[2]);
	if (!strcmp(c, "info"))
		return bank_info();
	if (!strcmp(c, "switch"))
		return bank_switch();
	if (!strcmp(c, "which")) {
		const char *w = bank_which();

		puts(w ? w : "unknown");
		return !w;
	}
	if (!strcmp(c, "restart"))
		return restart();
	if (!strcmp(c, "next")) {
		/* 5 and 6 are the first and the second bank, 7 and 8 the same, once. */
		now = image_op(GET_STATE);
		if (now < '5' || now > '8') {
			fprintf(stderr, "loco-boot: the kernel says %d\n", now);
			return 1;
		}
		printf("%d%s\n", (now - '5') & 1, now >= '7' ? " once" : "");
		return 0;
	}
	if (!want && strcmp(c, "state")) {
		fprintf(stderr, "usage: loco-boot state|which|next|once|keep|back|restart|switch|info|dump|check|write\n");
		return 2;
	}
	if (want && boot_set(want) != 0) {
		fprintf(stderr, "loco-boot: the kernel refused %c\n", want);
		return 1;
	}
	now = boot_state();
	if (!now) {
		fprintf(stderr, "loco-boot: no /data/boot_state_N\n");
		return 1;
	}
	puts(now == '0' ? "new" : now == '1' ? "old" : "once");
	return want && now != want;
}
