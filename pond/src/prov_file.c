// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>

/*
 * The providers read from files: the system, the image, the log, the optics
 * and the temperatures.
 */

#define _GNU_SOURCE

#include "prov.h"
#include "providers.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <stdint.h>
#ifdef __linux__
#include <sys/klog.h>
#endif
#include <time.h>
#include <unistd.h>

int prov_uptime(struct prov_buf *out)
{
	char t[128];
	double up = 0, idle = 0;
	int err = prov_slurp("/proc/uptime", t, sizeof(t), NULL);

	if (err)
		return err;
	if (sscanf(t, "%lf %lf", &up, &idle) != 2)
		return -EPROTO;

	pv_open(out, '{');
	pv_key(out, "up_s");
	pv_fixed(out, (long long)(up * 100.0 + 0.5), 2);
	pv_comma(out);
	pv_key(out, "idle_s");
	pv_fixed(out, (long long)(idle * 100.0 + 0.5), 2);
	pv_close(out, '}');
	return 0;
}

int prov_memory(struct prov_buf *out)
{
	char t[4096];
	int err = prov_slurp("/proc/meminfo", t, sizeof(t), NULL);

	if (err)
		return err;

	pv_open(out, '{');
	pv_key(out, "total_kb");
	pv_num(out, prov_field(t, "MemTotal", -1));
	pv_comma(out);
	pv_key(out, "free_kb");
	pv_num(out, prov_field(t, "MemFree", -1));
	pv_comma(out);
	pv_key(out, "available_kb");
	pv_num(out, prov_field(t, "MemAvailable", -1));
	pv_comma(out);
	pv_key(out, "buffers_kb");
	pv_num(out, prov_field(t, "Buffers", -1));
	pv_comma(out);
	pv_key(out, "cached_kb");
	pv_num(out, prov_field(t, "Cached", -1));
	pv_close(out, '}');
	return 0;
}

/*
 * The first line of a file that may be longer than @cap, such as /proc/stat
 * with the interrupt counts of a large system.
 */
static int first_line(const char *path, char *out, size_t cap)
{
	char rooted[512];
	ssize_t n;
	int fd = open(prov_path(path, rooted, sizeof(rooted)), O_RDONLY | O_CLOEXEC);

	if (fd < 0)
		return -errno;
	do
		n = read(fd, out, cap - 1);
	while (n < 0 && errno == EINTR);
	close(fd);
	if (n < 0)
		return -errno;
	out[n] = '\0';
	out[strcspn(out, "\n")] = '\0';
	return 0;
}

/*
 * The processor: the clock ticks it spent in each state since the start, from
 * the first line of /proc/stat, which a reader turns into a share of busy
 * time over the interval between two reads; the load averages and the
 * runnable and existing threads of /proc/loadavg; and its model, from
 * /proc/cpuinfo.
 */
int prov_cpu(struct prov_buf *out)
{
	static const char *const names[] = { "user", "nice", "system", "idle",
					     "iowait", "irq", "softirq", "steal" };
	unsigned long long v[ARRAY_SIZE(names)] = { 0 };
	char t[4096], model[64] = "", *m;
	double load[3] = { 0 };
	unsigned int running = 0, threads = 0, i;
	int err = first_line("/proc/stat", t, sizeof(t));

	if (err)
		return err;
	if (sscanf(t, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1],
		   &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) < 4)
		return -EPROTO;
	err = prov_read_line("/proc/loadavg", t, sizeof(t));
	if (err)
		return err;
	if (sscanf(t, "%lf %lf %lf %u/%u", &load[0], &load[1], &load[2], &running,
		   &threads) != 5)
		return -EPROTO;
	if (!prov_slurp("/proc/cpuinfo", t, sizeof(t), NULL)) {
		m = strstr(t, "cpu model");
		if (m)
			m = strchr(m, ':');
		if (m) {
			m += 1 + strspn(m + 1, " \t");
			snprintf(model, sizeof(model), "%.*s", (int)strcspn(m, "\n"), m);
		}
	}

	pv_open(out, '{');
	pv_key(out, "ticks");
	pv_open(out, '{');
	for (i = 0; i < ARRAY_SIZE(names); i++) {
		if (i)
			pv_comma(out);
		pv_key(out, names[i]);
		pv_num(out, (long long)v[i]);
	}
	pv_close(out, '}');
	pv_comma(out);
	pv_key(out, "load");
	pv_open(out, '[');
	for (i = 0; i < 3; i++) {
		if (i)
			pv_comma(out);
		pv_fixed(out, (long long)(load[i] * 100.0 + 0.5), 2);
	}
	pv_close(out, ']');
	pv_comma(out);
	pv_key(out, "running");
	pv_num(out, running);
	pv_comma(out);
	pv_key(out, "threads");
	pv_num(out, threads);
	pv_comma(out);
	pv_key(out, "model");
	pv_str(out, model);
	pv_close(out, '}');
	return 0;
}

/* The name the stick goes by. */
int prov_hostname(struct prov_buf *out)
{
	char t[128];
	int err = prov_read_line("/proc/sys/kernel/hostname", t, sizeof(t));

	if (err)
		return err;
	pv_str(out, t);
	return 0;
}

int prov_kernel(struct prov_buf *out)
{
	char t[512];
	int err = prov_read_line("/proc/version", t, sizeof(t));

	if (err)
		return err;
	pv_str(out, t);
	return 0;
}

int prov_model(struct prov_buf *out)
{
	char t[128];
	int err = prov_slurp("/proc/device-tree/model", t, sizeof(t), NULL);

	if (err)
		return err;
	pv_str(out, t);
	return 0;
}

static void osrel_field(const char *text, const char *key, char *out,
			size_t cap)
{
	size_t klen = strlen(key);
	const char *p = text;

	out[0] = '\0';
	while (p && *p) {
		if (!strncmp(p, key, klen) && p[klen] == '=') {
			const char *v = p + klen + 1;
			size_t n = 0;
			bool quoted = (*v == '"');

			if (quoted)
				v++;
			while (v[n] && v[n] != '\n' &&
			       !(quoted && v[n] == '"') && n + 1 < cap)
				n++;
			memcpy(out, v, n);
			out[n] = '\0';
			return;
		}
		p = strchr(p, '\n');
		if (p)
			p++;
	}
}

int prov_image(struct prov_buf *out)
{
	char t[2048], v[256];
	int err = prov_slurp("/etc/os-release", t, sizeof(t), NULL);

	if (err)
		return err;

	pv_open(out, '{');
	osrel_field(t, "PRETTY_NAME", v, sizeof(v));
	pv_key(out, "name");
	pv_str(out, v);
	pv_comma(out);
	osrel_field(t, "VERSION", v, sizeof(v));
	pv_key(out, "version");
	pv_str(out, v);
	pv_comma(out);
	osrel_field(t, "BUILD_ID", v, sizeof(v));
	pv_key(out, "build");
	pv_str(out, v);
	pv_comma(out);
	osrel_field(t, "VARIANT", v, sizeof(v));
	pv_key(out, "variant");
	pv_str(out, v);
	pv_close(out, '}');
	return 0;
}

/* Keep enough kernel messages to cover full boot, BOSA calibration, and GPON/PLOAM bring-up. */
#define POND_LOG_LINES 1000

int prov_log(struct prov_buf *out)
{
	char rec[2048];
	unsigned int count = 0;
	int fd = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);

	if (fd < 0)
		return -errno;
	lseek(fd, 0, SEEK_DATA);

	pv_open(out, '[');
	for (;;) {
		ssize_t n = read(fd, rec, sizeof(rec) - 1);
		char *text;

		if (n < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (n == 0 || count >= POND_LOG_LINES)
			break;
		rec[n] = '\0';

		text = strchr(rec, ';');
		if (!text)
			continue;
		*text++ = '\0';

		if (count)
			pv_comma(out);
		pv_open(out, '{');
		pv_key(out, "prio");
		pv_num(out, strtoll(rec, NULL, 10));
		pv_comma(out);
		pv_key(out, "usec");
		{
			const char *f = rec;
			unsigned int i;

			for (i = 0; i < 2 && f; i++) {
				f = strchr(f, ',');
				if (f)
					f++;
			}
			pv_num(out, f ? strtoll(f, NULL, 10) : -1);
		}
		pv_comma(out);
		pv_key(out, "text");
		{
			char *nl = strchr(text, '\n');

			if (nl)
				*nl = '\0';
			pv_str(out, text);
		}
		pv_close(out, '}');
		count++;

		if (out->overflow)
			break;
	}
	pv_close(out, ']');
	close(fd);
	return 0;
}

#define CRASH_DIR "/sys/fs/pstore"
#define MTDOOPS_REC_SIZE 4096U
#define MTDOOPS_MAX_SLOTS 128U
#define MTDOOPS_MAGIC_V1 0x5d005d00U
#define MTDOOPS_MAGIC_V2 0x5d005e00U

struct mtdoops_hdr {
	uint32_t seq;
	uint32_t magic;
	int64_t timestamp;
};

_Static_assert(sizeof(struct mtdoops_hdr) == 16, "as on the flash");

struct mtdoops_slot {
	uint32_t seq;
	uint32_t off;
	int64_t time_s;
	bool has_time;
	size_t hdr_len;
};

static int mtdoops_cmp(const void *a, const void *b)
{
	const struct mtdoops_slot *sa = a, *sb = b;

	if (sa->seq < sb->seq)
		return -1;
	if (sa->seq > sb->seq)
		return 1;
	return 0;
}

static int find_oops_mtd(char *dev, size_t cap)
{
	char rooted[512], line[256];
	FILE *fp = fopen(prov_path("/proc/mtd", rooted, sizeof(rooted)), "r");
	int idx = -1;

	if (!fp)
		return -1;
	while (fgets(line, sizeof(line), fp)) {
		unsigned int n;

		if (strstr(line, "\"oops\"") && sscanf(line, "mtd%u:", &n) == 1) {
			snprintf(dev, cap, "/dev/mtd%uro", n);
			idx = (int)n;
			break;
		}
	}
	fclose(fp);
	return idx;
}

static void emit_mtdoops_records(struct prov_buf *out, unsigned int *shown)
{
	char dev[64], rooted[512];
	struct mtdoops_slot slots[MTDOOPS_MAX_SLOTS];
	unsigned int nslots = 0, start, i;
	uint8_t *buf;
	int fd;

	if (find_oops_mtd(dev, sizeof(dev)) < 0)
		return;
	fd = open(prov_path(dev, rooted, sizeof(rooted)), O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return;
	buf = malloc(MTDOOPS_REC_SIZE);
	if (!buf) {
		close(fd);
		return;
	}
	for (i = 0; i < MTDOOPS_MAX_SLOTS; i++) {
		struct mtdoops_hdr hdr;
		ssize_t n = pread(fd, &hdr, sizeof(hdr), (off_t)(i * MTDOOPS_REC_SIZE));

		if (n < (ssize_t)sizeof(hdr))
			break;
		if (hdr.seq == 0xffffffffU)
			continue;
		if (hdr.magic == MTDOOPS_MAGIC_V2) {
			slots[nslots].seq = hdr.seq;
			slots[nslots].off = i * MTDOOPS_REC_SIZE;
			slots[nslots].time_s = hdr.timestamp / 1000000000LL;
			slots[nslots].has_time = hdr.timestamp > 0;
			slots[nslots].hdr_len = sizeof(hdr);
			nslots++;
		} else if (hdr.magic == MTDOOPS_MAGIC_V1) {
			slots[nslots].seq = hdr.seq;
			slots[nslots].off = i * MTDOOPS_REC_SIZE;
			slots[nslots].time_s = 0;
			slots[nslots].has_time = false;
			slots[nslots].hdr_len = 8;
			nslots++;
		}
	}
	qsort(slots, nslots, sizeof(slots[0]), mtdoops_cmp);
	start = nslots > CRASH_RECORDS ? nslots - CRASH_RECORDS : 0;
	for (i = start; i < nslots; i++) {
		char name[32];
		ssize_t n = pread(fd, buf, MTDOOPS_REC_SIZE, (off_t)slots[i].off);
		size_t tlen, j;
		char *text;

		if (n <= (ssize_t)slots[i].hdr_len)
			continue;
		text = (char *)(buf + slots[i].hdr_len);
		tlen = (size_t)n - slots[i].hdr_len;
		while (tlen > 0 && ((unsigned char)text[tlen - 1] == 0xff ||
				    text[tlen - 1] == '\0'))
			tlen--;
		for (j = 0; j < tlen; j++)
			if (!text[j] || (unsigned char)text[j] == 0xff)
				text[j] = '?';
		snprintf(name, sizeof(name), "mtdoops-%u", slots[i].seq);
		if ((*shown)++)
			pv_comma(out);
		pv_open(out, '{');
		pv_key(out, "name");
		pv_str(out, name);
		pv_comma(out);
		pv_key(out, "kind");
		pv_str(out, "dmesg");
		pv_comma(out);
		pv_key(out, "reason");
		pv_str(out, "oops");
		pv_comma(out);
		pv_key(out, "time_s");
		if (slots[i].has_time)
			pv_num(out, (long long)slots[i].time_s);
		else
			pv_null(out);
		pv_comma(out);
		pv_key(out, "text");
		pv_strn(out, text, tlen);
		pv_close(out, '}');
	}
	free(buf);
	close(fd);
}

static int name_cmp(const void *a, const void *b)
{
	return strcmp((const char *)a, (const char *)b);
}

/*
 * The first @cap bytes of @path into @text, with a NUL byte, which a record
 * that the restart garbled may hold, made '?': the length read, or -1.
 */
static ssize_t crash_text(const char *path, char *text, size_t cap)
{
	char rooted[512];
	size_t got = 0;
	int fd = open(prov_path(path, rooted, sizeof(rooted)), O_RDONLY | O_CLOEXEC);

	if (fd < 0)
		return -1;
	while (got < cap) {
		ssize_t n = read(fd, text + got, cap - got);

		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			break;
		got += (size_t)n;
	}
	close(fd);
	for (size_t i = 0; i < got; i++)
		if (!text[i])
			text[i] = '?';
	return (ssize_t)got;
}

/*
 * The kernel's last words before the last restart, which ramoops kept in
 * DRAM and pstore shows as files (onu-crash of onu-utils/README.rst), by
 * name: each record's kind, the part of its name before the backend's
 * ("dmesg" for an oops or a panic, "console" for the console's last lines
 * of the start before); the reason of an oops or a panic, from the line
 * pstore begins its record with ("Panic#1 Part1"); the time it was made,
 * which the console's record has not; and its text. None when the kernel
 * has no pstore or nothing was kept.
 */
int prov_crash(struct prov_buf *out)
{
	char names[CRASH_RECORDS][NAME_MAX + 1];
	char rooted[512], path[sizeof(CRASH_DIR) + NAME_MAX + 2];
	unsigned int count = 0, shown = 0, i;
	struct dirent *d;
	char *text;
	DIR *dir;

	dir = opendir(prov_path(CRASH_DIR, rooted, sizeof(rooted)));
	if (dir) {
		while ((d = readdir(dir)) && count < CRASH_RECORDS) {
			size_t n = strnlen(d->d_name, sizeof(names[0]));

			if (d->d_name[0] == '.' || n >= sizeof(names[0]))
				continue;
			memcpy(names[count], d->d_name, n + 1);
			count++;
		}
		closedir(dir);
	}
	qsort(names, count, sizeof(names[0]), name_cmp);

	text = count ? malloc(CRASH_TEXT) : NULL;
	if (count && !text)
		return -ENOMEM;

	pv_open(out, '{');
	pv_key(out, "records");
	pv_open(out, '[');
	for (i = 0; i < count; i++) {
		const char *name = names[i];
		const char *dash = strchr(name, '-');
		struct stat st;
		ssize_t len;
		bool dmesg = !strncmp(name, "dmesg-", 6);

		snprintf(path, sizeof(path), CRASH_DIR "/%.*s", NAME_MAX, name);
		if (stat(prov_path(path, rooted, sizeof(rooted)), &st) ||
		    !S_ISREG(st.st_mode))
			continue;
		len = crash_text(path, text, CRASH_TEXT);
		if (len < 0)
			continue;
		if (shown++)
			pv_comma(out);
		pv_open(out, '{');
		pv_key(out, "name");
		pv_str(out, name);
		pv_comma(out);
		pv_key(out, "kind");
		pv_strn(out, name, dash ? (size_t)(dash - name) : strlen(name));
		pv_comma(out);
		pv_key(out, "reason");
		if (dmesg && memchr(text, '#', (size_t)len)) {
			char why[16];
			size_t n = 0;

			while (n < (size_t)len && n + 1 < sizeof(why) &&
			       text[n] != '#' && text[n] != '\n') {
				why[n] = (char)(text[n] >= 'A' && text[n] <= 'Z' ?
						text[n] - 'A' + 'a' : text[n]);
				n++;
			}
			why[n] = '\0';
			pv_str(out, why);
		} else {
			pv_null(out);
		}
		pv_comma(out);
		pv_key(out, "time_s");
		if (dmesg)
			pv_num(out, (long long)st.st_mtime);
		else
			pv_null(out);
		pv_comma(out);
		pv_key(out, "text");
		pv_strn(out, text, (size_t)len);
		pv_close(out, '}');
	}
	emit_mtdoops_records(out, &shown);
	pv_close(out, ']');
	pv_close(out, '}');
	free(text);
	return 0;
}

int prov_health(struct prov_buf *out)
{
	pv_raw(out, "{\"ok\":true}");
	return 0;
}

/* The directory of the hwmon device called @want. */
static int hwmon_dir(const char *want, char *out, size_t cap)
{
	static const char *const base = "/sys/class/hwmon";
	char rooted[512];
	struct dirent *de;
	DIR *d = opendir(prov_path(base, rooted, sizeof(rooted)));
	int err = -ENODEV;

	if (!d)
		return -errno;

	while ((de = readdir(d))) {
		char path[640], name[64];

		if (de->d_name[0] == '.')
			continue;
		snprintf(path, sizeof(path), "%s/%s/name", base, de->d_name);
		if (prov_read_line(path, name, sizeof(name)))
			continue;
		if (strcmp(name, want))
			continue;
		snprintf(out, cap, "%s/%s", base, de->d_name);
		err = 0;
		break;
	}

	closedir(d);
	return err;
}

static int hwmon_value(const char *dir, const char *file, long long *val)
{
	char path[640], t[64];
	int err;

	snprintf(path, sizeof(path), "%s/%s", dir, file);
	err = prov_read_line(path, t, sizeof(t));
	if (err)
		return err;
	*val = strtoll(t, NULL, 10);
	return 0;
}

int prov_optics(struct prov_buf *out)
{
	static const struct {
		const char *key;
		const char *file;
		unsigned int decimals;
	} fields[] = {

		{ "temperature_c", "temp1_input", 3 },
		{ "vcc_v", "in0_input", 3 },
		{ "bias_ma", "curr1_input", 0 },
		{ "tx_power_uw", "power1_input", 0 },
		{ "rx_power_uw", "power2_input", 0 },
	};
	char dir[512];
	unsigned int i;
	int err = hwmon_dir("rtl8290c", dir, sizeof(dir));

	if (err)
		err = hwmon_dir("gn25l95", dir, sizeof(dir));

	if (err)
		return err;

	pv_open(out, '{');
	for (i = 0; i < ARRAY_SIZE(fields); i++) {
		long long v = 0;

		if (i)
			pv_comma(out);
		pv_key(out, fields[i].key);

		if (hwmon_value(dir, fields[i].file, &v))
			pv_null(out);
		else if (fields[i].decimals)
			pv_fixed(out, v, fields[i].decimals);
		else
			pv_num(out, v);
	}
	pv_close(out, '}');
	return 0;
}

/*
 * The temperatures, in degrees: the die of the SoC, with the levels at which
 * the kernel warns and stops the stick when it says them, and the module's.
 * A sensor, or a level, that is not there reads null; with no sensor at all
 * the value is absent.
 */
int prov_thermal(struct prov_buf *out)
{
	static const struct {
		const char *key;
		const char *device;
		const char *file;
	} fields[] = {
		{ "die_c", "rtl9602c", "temp1_input" },
		{ "die_warn_c", "rtl9602c", "temp1_max" },
		{ "die_crit_c", "rtl9602c", "temp1_crit" },
		{ "module_c", "gn25l95", "temp1_input" },
	};
	unsigned int i, found = 0;
	long long v[ARRAY_SIZE(fields)];
	bool have[ARRAY_SIZE(fields)];

	for (i = 0; i < ARRAY_SIZE(fields); i++) {
		char dir[512];

		have[i] = !hwmon_dir(fields[i].device, dir, sizeof(dir)) &&
			  !hwmon_value(dir, fields[i].file, &v[i]);
		if (!have[i] && strcmp(fields[i].device, "gn25l95") == 0)
			have[i] = !hwmon_dir("rtl8290c", dir, sizeof(dir)) &&
				  !hwmon_value(dir, fields[i].file, &v[i]);
		found += have[i];
	}
	if (!found)
		return -ENODEV;

	pv_open(out, '{');
	for (i = 0; i < ARRAY_SIZE(fields); i++) {
		if (i)
			pv_comma(out);
		pv_key(out, fields[i].key);
		if (have[i])
			pv_fixed(out, v[i], 3);
		else
			pv_null(out);
	}
	pv_close(out, '}');
	return 0;
}

/*
 * Last O5 drop black-box snapshot written by "pon keep" to /run/pon-last-drop
 * when GPON leaves O5. Returns JSON null when no drop has occurred since boot.
 */
int prov_pon_drop(struct prov_buf *out)
{
	char buf[1024], to_state[64] = "", alarms[32] = "0x0";
	long long count = 0, ts = 0, prev_o5_ms = 0, bip = 0, ploam_crc = 0;
	long long bwmap_crc = 0, fec_uncorr = 0, rx_uw = -1, tx_uw = -1, temp_mc = -1000000;
	double uptime_s = 0.0;
	bool persisted = false;
	char *p;

	if (prov_slurp("/run/pon-last-drop", buf, sizeof(buf), NULL)) {
		if (prov_slurp("/config/pon-last-drop", buf, sizeof(buf), NULL)) {
			pv_null(out);
			return 0;
		}
		persisted = true;
	}
	for (p = buf; *p; ) {
		char *nl = strchr(p, '\n');
		char *eq;

		if (nl)
			*nl = '\0';
		eq = strchr(p, '=');
		if (eq) {
			*eq++ = '\0';
			if (!strcmp(p, "COUNT"))
				count = strtoll(eq, NULL, 10);
			else if (!strcmp(p, "TIME"))
				ts = strtoll(eq, NULL, 10);
			else if (!strcmp(p, "UPTIME"))
				uptime_s = strtod(eq, NULL);
			else if (!strcmp(p, "TO_STATE"))
				snprintf(to_state, sizeof(to_state), "%s", eq);
			else if (!strcmp(p, "PREV_O5_MS"))
				prev_o5_ms = strtoll(eq, NULL, 10);
			else if (!strcmp(p, "ALARMS"))
				snprintf(alarms, sizeof(alarms), "%s", eq);
			else if (!strcmp(p, "BIP_ERRORS"))
				bip = strtoll(eq, NULL, 10);
			else if (!strcmp(p, "PLOAM_CRC"))
				ploam_crc = strtoll(eq, NULL, 10);
			else if (!strcmp(p, "BWMAP_CRC"))
				bwmap_crc = strtoll(eq, NULL, 10);
			else if (!strcmp(p, "FEC_UNCORR"))
				fec_uncorr = strtoll(eq, NULL, 10);
			else if (!strcmp(p, "RX_UW"))
				rx_uw = strtoll(eq, NULL, 10);
			else if (!strcmp(p, "TX_UW"))
				tx_uw = strtoll(eq, NULL, 10);
			else if (!strcmp(p, "TEMP_MC"))
				temp_mc = strtoll(eq, NULL, 10);
		}
		if (!nl)
			break;
		p = nl + 1;
	}
	if (count <= 0) {
		pv_null(out);
		return 0;
	}
	pv_open(out, '{');
	pv_key(out, "count"); pv_num(out, count); pv_comma(out);
	pv_key(out, "time"); pv_num(out, ts); pv_comma(out);
	pv_key(out, "uptime_s"); pv_fixed(out, (long long)(uptime_s * 10.0), 1); pv_comma(out);
	pv_key(out, "to_state"); pv_str(out, to_state); pv_comma(out);
	pv_key(out, "prev_o5_ms"); pv_num(out, prev_o5_ms); pv_comma(out);
	pv_key(out, "alarms"); pv_str(out, alarms); pv_comma(out);
	pv_key(out, "bip_errors"); pv_num(out, bip); pv_comma(out);
	pv_key(out, "ploam_crc"); pv_num(out, ploam_crc); pv_comma(out);
	pv_key(out, "bwmap_crc"); pv_num(out, bwmap_crc); pv_comma(out);
	pv_key(out, "fec_uncorr"); pv_num(out, fec_uncorr); pv_comma(out);
	pv_key(out, "rx_uw");
	if (rx_uw >= 0)
		pv_num(out, rx_uw);
	else
		pv_null(out);
	pv_comma(out);
	pv_key(out, "tx_uw");
	if (tx_uw >= 0)
		pv_num(out, tx_uw);
	else
		pv_null(out);
	pv_comma(out);
	pv_key(out, "temp_c");
	if (temp_mc > -1000000)
		pv_fixed(out, temp_mc, 3);
	else
		pv_null(out);
	pv_comma(out);
	pv_key(out, "persisted");
	pv_bool(out, persisted);
	pv_close(out, '}');
	return 0;
}

/*
 * Persisted opt-in hardware options written by /usr/lib/onu/onu-hwopt to
 * /run/onu-hwopt.json (gpon_mcast_drop, sfp_pause).
 */
int prov_hwopt(struct prov_buf *out)
{
	char buf[256];

	if (prov_slurp("/run/onu-hwopt.json", buf, sizeof(buf), NULL) ||
	    buf[0] != '{') {
		pv_raw(out, "{\"gpon_mcast_drop\":false,\"sfp_pause\":true}");
		return 0;
	}
	pv_raw(out, buf);
	return 0;
}

#define OPTICS_HIST_CAP 288U
#define OPTICS_HIST_INTERVAL_S 300
#define OPTICS_HIST_FIRST_DELAY_S 15

struct optics_sample {
	int64_t time_s;
	int32_t rx_uw;
	int32_t tx_uw;
	int32_t bosa_mc;
	int32_t soc_mc;
	int32_t bias_ma;
};

static struct optics_sample g_optics_hist[OPTICS_HIST_CAP];
static unsigned int g_optics_head;
static unsigned int g_optics_count;
static time_t g_optics_next_mono;

static time_t mono_sec(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts))
		return 0;
	return ts.tv_sec;
}

void prov_optics_history_poll(void)
{
	char opt_dir[512], soc_dir[512];
	struct optics_sample s;
	long long v;
	time_t now = mono_sec();

	if (!g_optics_next_mono) {
		g_optics_next_mono = now + OPTICS_HIST_FIRST_DELAY_S;
		return;
	}
	if (now < g_optics_next_mono)
		return;
	g_optics_next_mono = now + OPTICS_HIST_INTERVAL_S;

	s.time_s = (int64_t)time(NULL);
	s.rx_uw = -1;
	s.tx_uw = -1;
	s.bosa_mc = -1000000;
	s.soc_mc = -1000000;
	s.bias_ma = -1;

	if (!hwmon_dir("rtl8290c", opt_dir, sizeof(opt_dir)) ||
	    !hwmon_dir("gn25l95", opt_dir, sizeof(opt_dir))) {
		if (!hwmon_value(opt_dir, "power2_input", &v))
			s.rx_uw = (int32_t)v;
		if (!hwmon_value(opt_dir, "power1_input", &v))
			s.tx_uw = (int32_t)v;
		if (!hwmon_value(opt_dir, "temp1_input", &v))
			s.bosa_mc = (int32_t)v;
		if (!hwmon_value(opt_dir, "curr1_input", &v))
			s.bias_ma = (int32_t)v;
	}
	if (!hwmon_dir("rtl9602c", soc_dir, sizeof(soc_dir))) {
		if (!hwmon_value(soc_dir, "temp1_input", &v))
			s.soc_mc = (int32_t)v;
	}

	g_optics_hist[g_optics_head] = s;
	g_optics_head = (g_optics_head + 1) % OPTICS_HIST_CAP;
	if (g_optics_count < OPTICS_HIST_CAP)
		g_optics_count++;
}

int prov_optics_history(struct prov_buf *out)
{
	unsigned int i, start;

	pv_open(out, '{');
	pv_key(out, "interval_s");
	pv_num(out, OPTICS_HIST_INTERVAL_S);
	pv_comma(out);
	pv_key(out, "capacity");
	pv_num(out, OPTICS_HIST_CAP);
	pv_comma(out);
	pv_key(out, "samples");
	pv_open(out, '[');
	start = g_optics_count == OPTICS_HIST_CAP ? g_optics_head : 0;
	for (i = 0; i < g_optics_count; i++) {
		const struct optics_sample *s =
			&g_optics_hist[(start + i) % OPTICS_HIST_CAP];

		if (i)
			pv_comma(out);
		pv_open(out, '{');
		pv_key(out, "time_s");
		pv_num(out, (long long)s->time_s);
		pv_comma(out);
		pv_key(out, "rx_uw");
		if (s->rx_uw >= 0)
			pv_num(out, s->rx_uw);
		else
			pv_null(out);
		pv_comma(out);
		pv_key(out, "tx_uw");
		if (s->tx_uw >= 0)
			pv_num(out, s->tx_uw);
		else
			pv_null(out);
		pv_comma(out);
		pv_key(out, "bosa_c");
		if (s->bosa_mc > -1000000)
			pv_fixed(out, s->bosa_mc, 3);
		else
			pv_null(out);
		pv_comma(out);
		pv_key(out, "soc_c");
		if (s->soc_mc > -1000000)
			pv_fixed(out, s->soc_mc, 3);
		else
			pv_null(out);
		pv_comma(out);
		pv_key(out, "bias_ma");
		if (s->bias_ma >= 0)
			pv_num(out, s->bias_ma);
		else
			pv_null(out);
		pv_close(out, '}');
	}
	pv_close(out, ']');
	pv_close(out, '}');
	return 0;
}

#define LOGS_BUF_CAP 32768
#define LOGS_MAX_LINES 45
#define LOGS_TAIL_CAP 16384
#define LOGS_TAIL_LINES 45

static const char *log_channel(const char *s)
{
	if (strstr(s, "<GPON>") || strstr(s, "rtl8290c") || strstr(s, "gn25l95") ||
	    strstr(s, "pon ") || strstr(s, "pon0") || strstr(s, "OMCI") ||
	    strstr(s, "omci") || strstr(s, "optics:"))
		return "gpon";
	if (strstr(s, "eth0") || strstr(s, "RTL8221B") || strstr(s, "rtl9602c-eth") ||
	    strstr(s, "rtl9602c-switch") || strstr(s, "DSA:") || strstr(s, "SFP lane"))
		return "network";
	return "system";
}

#ifdef __linux__
static void emit_log_entry(struct prov_buf *out, size_t limit, int level,
			   const char *channel, const char *raw, size_t len,
			   bool *need_comma)
{
	char clean[512];
	size_t clen;

	if (limit > out->cap)
		limit = out->cap;
	if (out->len + sizeof(clean) + 128 >= limit)
		return;
	while (len > 0 && (raw[len - 1] == '\r' || raw[len - 1] == '\n'))
		len--;
	if (len == 0)
		return;
	clen = len < sizeof(clean) - 1 ? len : sizeof(clean) - 1;
	memcpy(clean, raw, clen);
	clean[clen] = '\0';
	if (strstr(clean, "password=") || strstr(clean, "token=") ||
	    strstr(clean, "secret=") || strstr(clean, "ploam_password"))
		snprintf(clean, sizeof(clean), "<redacted sensitive line>");
	if (*need_comma)
		pv_comma(out);
	*need_comma = true;
	pv_open(out, '{');
	pv_key(out, "level");
	pv_num(out, level);
	pv_comma(out);
	pv_key(out, "channel");
	pv_str(out, channel);
	pv_comma(out);
	pv_key(out, "text");
	pv_str(out, clean);
	pv_close(out, '}');
}

static int infer_log_level(const char *s, size_t len)
{
	char tmp[256];
	size_t n = len < sizeof(tmp) - 1 ? len : sizeof(tmp) - 1;

	memcpy(tmp, s, n);
	tmp[n] = '\0';
	if (strstr(tmp, "ERROR") || strstr(tmp, "error") || strstr(tmp, "FAIL") ||
	    strstr(tmp, "failed") || strstr(tmp, "refused") || strstr(tmp, "err:"))
		return 3;
	if (strstr(tmp, "WARN") || strstr(tmp, "warn") || strstr(tmp, "did not"))
		return 4;
	return 6;
}

static bool is_kern_syslog(const char *s, size_t len)
{
	char tmp[128];
	size_t n = len < sizeof(tmp) - 1 ? len : sizeof(tmp) - 1;

	memcpy(tmp, s, n);
	tmp[n] = '\0';
	return strstr(tmp, " kern.") != NULL;
}

static void emit_tail_file(struct prov_buf *out, size_t limit, const char *path,
			   const char *channel, bool skip_kern, bool *need_comma)
{
	FILE *f = fopen(path, "re");
	char *buf;
	const char *lines[LOGS_TAIL_LINES];
	size_t lens[LOGS_TAIL_LINES];
	unsigned int head = 0, count = 0, start, i;
	long sz;
	size_t n;
	char *p;

	if (!f)
		return;
	sz = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
	if (sz <= 0) {
		fclose(f);
		return;
	}
	if (sz > LOGS_TAIL_CAP) {
		fseek(f, sz - LOGS_TAIL_CAP, SEEK_SET);
		sz = LOGS_TAIL_CAP;
	} else {
		fseek(f, 0, SEEK_SET);
	}
	buf = malloc((size_t)sz + 1);
	if (!buf) {
		fclose(f);
		return;
	}
	n = fread(buf, 1, (size_t)sz, f);
	fclose(f);
	buf[n] = '\0';
	p = buf;
	if (n == LOGS_TAIL_CAP) {
		char *nl = strchr(p, '\n');

		if (nl)
			p = nl + 1;
	}
	while (*p) {
		char *nl = strchr(p, '\n');
		size_t len = nl ? (size_t)(nl - p) : strlen(p);

		if (len > 0 && (!skip_kern || !is_kern_syslog(p, len))) {
			lines[head] = p;
			lens[head] = len;
			head = (head + 1) % LOGS_TAIL_LINES;
			if (count < LOGS_TAIL_LINES)
				count++;
		}
		if (!nl)
			break;
		p = nl + 1;
	}
	start = count == LOGS_TAIL_LINES ? head : 0;
	for (i = 0; i < count; i++) {
		unsigned int idx = (start + i) % LOGS_TAIL_LINES;

		emit_log_entry(out, limit, infer_log_level(lines[idx], lens[idx]),
			       channel, lines[idx], lens[idx], need_comma);
	}
	free(buf);
}
#endif

int prov_logs(struct prov_buf *out)
{
#ifdef __linux__
	char *buf = malloc(LOGS_BUF_CAP + 1);
	const char *lines[LOGS_MAX_LINES];
	size_t lens[LOGS_MAX_LINES];
	unsigned int head = 0, count = 0, start, i;
	bool need_comma = false;
	int n;
	char *p;

	if (!buf)
		return -ENOMEM;
	n = klogctl(3, buf, LOGS_BUF_CAP);
	pv_open(out, '{');
	pv_key(out, "entries");
	pv_open(out, '[');
	if (n > 0) {
		buf[n] = '\0';
		for (p = buf; *p; ) {
			char *nl = strchr(p, '\n');
			size_t len = nl ? (size_t)(nl - p) : strlen(p);

			if (len > 0) {
				lines[head] = p;
				lens[head] = len;
				head = (head + 1) % LOGS_MAX_LINES;
				if (count < LOGS_MAX_LINES)
					count++;
			}
			if (!nl)
				break;
			p = nl + 1;
		}
		size_t klimit = out->cap / 3;

		if (klimit < 4096)
			klimit = 4096;
		start = count == LOGS_MAX_LINES ? head : 0;
		for (i = 0; i < count; i++) {
			unsigned int idx = (start + i) % LOGS_MAX_LINES;
			const char *line = lines[idx];
			size_t len = lens[idx];
			int level = 6;
			char probe[512];
			size_t plen;

			if (len >= 3 && line[0] == '<' && line[1] >= '0' &&
			    line[1] <= '7' && line[2] == '>') {
				level = line[1] - '0';
				line += 3;
				len -= 3;
			}
			plen = len < sizeof(probe) - 1 ? len : sizeof(probe) - 1;
			memcpy(probe, line, plen);
			probe[plen] = '\0';
			emit_log_entry(out, klimit, level, log_channel(probe), line, len, &need_comma);
		}
	}
	free(buf);
	emit_tail_file(out, (out->cap * 2) / 3, "/run/messages", "service", true, &need_comma);
	emit_tail_file(out, out->cap, "/run/omcid.log", "omci", false, &need_comma);
	pv_close(out, ']');
	pv_close(out, '}');
	return 0;
#else
	pv_raw(out, "{\"entries\":[]}");
	return 0;
#endif
}
