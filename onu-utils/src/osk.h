/* SPDX-License-Identifier: GPL-2.0-only */
/* SPDX-FileCopyrightText: 2026 misal1337 */

/*
 * What the shipped firmware of the VSOL V2802RH, a Realtek RTOS, keeps of the
 * unit in its flash, which is only read: the settings, a compressed text of
 * <V N="KEY" V="value"/>, and a container of files, "-OSK1FS-", with the
 * calibration of the laser among them. The layout of both is as
 * rtk_factory.c of AliLostInTheDark/openwrt-rtkpon describes it.
 */

#ifndef ONU_OSK_H
#define ONU_OSK_H

#include <stddef.h>
#include <stdint.h>

/* The calibration of the laser driver, a file of the container. */
#define OSK_LASER "rtl-25l95-backup.bin"
#define OSK_LASER_SIZE 1024u

/**
 * osk_settings() - Unpack a text of settings.
 * @in: the flash from the start of the text's header on
 * @len: how much of it there is
 * @out: the text, a C string
 * @cap: room in @out
 *
 * Return: 0; -ENOENT when no whole text is there, by its length and checksum;
 * -EFBIG when it does not fit @out.
 */
int osk_settings(const uint8_t *in, size_t len, char *out, size_t cap);

/**
 * osk_value() - Find the value of a name in a text of settings.
 * Return: 0, -ENOENT without the name, or -EFBIG when it does not fit @out.
 */
int osk_value(const char *text, const char *name, char *out, size_t cap);

/**
 * osk_file() - Find a file in the containers of an image.
 * @img: the image; each container begins on a 4 KiB boundary
 * @len: its size
 * @name: the name of the file
 * @out: where the file is in @img
 * @size: its size
 *
 * Return: 0; -EBADMSG when it is not found and a container fails its
 * checksum, whose files are not looked at; else -ENOENT.
 */
int osk_file(const uint8_t *img, size_t len, const char *name,
	     const uint8_t **out, size_t *size);

#endif
