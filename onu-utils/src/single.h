/* SPDX-License-Identifier: GPL-2.0-only */
/* SPDX-FileCopyrightText: 2026 misal1337 */

/* The update of a board that holds one system: single.c. */

#ifndef ONU_SINGLE_H
#define ONU_SINGLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The flash a file may cover: from the kernel to the settings. */
#define SINGLE_FLASH 0x27000u
#define SINGLE_ROOM 0x399000u
#define SINGLE_ROOTFS 0x1b0000u
/* The largest file: a header of 64 bytes that is not written, and the room. */
#define SINGLE_MAX_FILE (64u + SINGLE_ROOM)

struct single_file {
	bool shipped;		/* the maker's own firmware */
	const uint8_t *image;	/* what goes to SINGLE_FLASH */
	uint32_t len;
	char version[33];
};

/* Check the whole file @buf. Return: NULL, or what is wrong with it. */
const char *single_parse(const uint8_t *buf, size_t len, struct single_file *f);

/* The board, under @root, holds one system in the maker's layout. */
bool single_board(const char *root);

/* Take a file from @fd, check it, and install it after an answer, with @reset. */
int single_write(const char *root, int fd, bool reset, bool check_only);

/*
 * Write @f, which single_parse() took, from a program that is the only one of
 * its system and feeds the watchdog @wd (-1: none). Return: 0, or how many
 * blocks are wrong or, when nothing was written, UINT_MAX.
 */
unsigned int single_install_alone(const char *root, const struct single_file *f, int wd);

/*
 * Erase the partition "config" of such a board when it holds something that
 * is no JFFS2, which would not mount. Return: 0, or 1 when that failed.
 */
int single_clear(const char *root);

#endif
