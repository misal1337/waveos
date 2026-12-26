/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef BANK_H
#define BANK_H
int bank_write(int argc, char **argv);	/* check|write LENGTH CRC, the image on stdin */
int bank_switch(void);			/* the next start is the other bank's */
int bank_info(void);			/* what there is, for the flasher */
int bank_dump(const char *name);	/* a partition to the standard output */
const char *bank_which(void);		/* newest, older, only; NULL when it is not known */
int boot_state(void);			/* '0', '1' or '2'; 0 when it is not known */
int boot_next(void);			/* the bank of the next start, 0 or 1; -1 when it is not known */
int kernel_set(int what);		/* the board driver's own answer to it, 0 when done */
int boot_set(int state);		/* 0 when done */
#endif
