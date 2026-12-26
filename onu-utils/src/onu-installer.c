// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * onu-installer: the first of the two steps that put WaveOS on a V2802RH.
 *
 * The update page of the maker's firmware holds a file in memory and takes
 * none as large as WaveOS. It takes this one: the kernel, and this program as
 * the only one of its root filesystem and as init. It gives each LAN port an
 * address, serves one page over HTTP, takes WaveOS or the maker's firmware
 * from it (single.c checks the file), writes it over itself and restarts.
 *
 * As no other program runs, none has to be stopped. The program is locked
 * into memory before the first block is erased, and when a block cannot be
 * written it goes on serving, so that a person can send a file again.
 *
 *   onu-installer                    as init
 *   onu-installer --serve PORT ROOT  the tests: the page on 127.0.0.1, the
 *                                    flash in files under ROOT, until a file
 *                                    is installed
 */

#define _GNU_SOURCE

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <linux/watchdog.h>

#include "single.h"

#define HEAD_MAX 4096
#define IDLE_S 30

static const char *root = "";
static int watchdog = -1;

static const char page[] =
	"<!doctype html><html lang=en><meta charset=utf-8>\n"
	"<meta name=viewport content='width=device-width,initial-scale=1'>\n"
	"<title>WaveOS installer</title><style>\n"
	":root{color-scheme:light dark}\n"
	"body{font:16px/1.5 system-ui,sans-serif;max-width:34rem;margin:8vh auto;padding:0 1rem}\n"
	"h1{font-size:1.5rem}button,input{font:inherit}\n"
	"button{padding:.5rem 1.2rem;margin-top:1rem}progress{width:100%;margin-top:1rem}\n"
	"#m{margin-top:1rem;font-weight:600}</style>\n"
	"<h1>WaveOS installer</h1>\n"
	"<p>Step 2 of 2: choose the WaveOS file (.img). VSOL's own firmware file is taken too.\n"
	"<p><input type=file id=f accept='.img,.bin'><br><button id=b>Install</button>\n"
	"<progress id=p max=100 value=0 hidden></progress><div id=m role=status></div>\n"
	"<script>\n"
	"const $=i=>document.getElementById(i),say=t=>{$('m').textContent=t};"
	"$('b').onclick=()=>{const f=$('f').files[0];if(!f)return say('Choose a file first.');"
	"const x=new XMLHttpRequest();$('b').disabled=true;$('p').hidden=false;say('Sending the file...');"
	"x.upload.onprogress=e=>{$('p').value=100*e.loaded/e.total};"
	"const no=t=>{$('b').disabled=false;$('p').hidden=true;say(t)};"
	"x.onerror=()=>no('The connection was lost. Load this page again before another try.');"
	"x.onload=()=>{if(x.status!==200)return no('Nothing was written: '+x.responseText);"
	"$('p').removeAttribute('value');"
	"say('Installing '+x.responseText+'. Do not switch the power off.'+\n"
	"' In about 3 minutes, open https://192.168.0.1 on the blue port.')};"
	"x.open('POST','/install');x.setRequestHeader('X-Install','1');x.send(f)}\n"
	"</script></html>";

static void say(const char *fmt, ...)
{
	va_list ap;

	fputs("onu-installer: ", stderr);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

static void feed(void)
{
	if (watchdog >= 0)
		ioctl(watchdog, WDIOC_KEEPALIVE, 0);
}

static void put(const char *path, const char *text)
{
	int fd = open(path, O_WRONLY | O_CLOEXEC);

	if (fd < 0)
		return;
	if (write(fd, text, strlen(text)) < 0)
		say("%s: %s", path, strerror(errno));
	close(fd);
}

/* Whether @name is up with @address/24; without an address, whether it is up. */
static bool port_up(const char *name, const char *address)
{
	struct ifreq ifr = { 0 };
	struct sockaddr_in in = { .sin_family = AF_INET };
	int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	bool ok = false;

	if (s < 0)
		return false;
	snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", name);
	if (ioctl(s, SIOCGIFFLAGS, &ifr))
		goto out;
	ifr.ifr_flags |= IFF_UP;
	if (ioctl(s, SIOCSIFFLAGS, &ifr))
		goto out;
	ok = true;
	if (!address)
		goto out;
	inet_pton(AF_INET, address, &in.sin_addr);
	memcpy(&ifr.ifr_addr, &in, sizeof(in));
	ok = !ioctl(s, SIOCSIFADDR, &ifr);
	inet_pton(AF_INET, "255.255.255.0", &in.sin_addr);
	memcpy(&ifr.ifr_netmask, &in, sizeof(in));
	ok = ok && !ioctl(s, SIOCSIFNETMASK, &ifr);
out:
	close(s);
	return ok;
}

/* The ports, as they appear: each call sees to those still missing. */
static void ports(void)
{
	static bool cpu, blue, yellow;

	if (!cpu)
		cpu = port_up("cpu", NULL);
	if (!blue) {
		blue = port_up("eth0", "192.168.0.1");
		if (blue)
			say("eth0 (blue port): http://192.168.0.1");
	}
	if (!yellow) {
		yellow = port_up("eth1", "192.168.1.1");
		if (yellow)
			say("eth1 (yellow port): http://192.168.1.1");
	}
}

/* Wait up to @seconds until @fd can be read. */
static bool readable(int fd, int seconds)
{
	struct pollfd p = { .fd = fd, .events = POLLIN };
	int i;

	for (i = 0; i < seconds; i++) {
		feed();
		if (poll(&p, 1, 1000) > 0)
			return true;
	}
	feed();
	return false;
}

static void send_all(int c, const char *p, size_t n)
{
	while (n) {
		ssize_t w = send(c, p, n, MSG_NOSIGNAL);

		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0)
			return;
		p += w;
		n -= (size_t)w;
	}
}

static void answer(int c, const char *status, const char *type, const char *body)
{
	char head[300];

	snprintf(head, sizeof(head),
		 "HTTP/1.1 %s\r\nContent-Type: %s; charset=utf-8\r\nContent-Length: %zu\r\n"
		 "Cache-Control: no-store\r\nX-Frame-Options: DENY\r\nConnection: close\r\n\r\n",
		 status, type, strlen(body));
	send_all(c, head, strlen(head));
	send_all(c, body, strlen(body));
}

/* The value of the header @name in @head, or NULL. */
static const char *header(const char *head, const char *name)
{
	size_t n = strlen(name);
	const char *p = head;

	while ((p = strstr(p, "\r\n"))) {
		p += 2;
		if (!strncasecmp(p, name, n) && p[n] == ':')
			return p + n + 1 + strspn(p + n + 1, " \t");
	}
	return NULL;
}

/* Let the other end take the answer, then close. */
static void finish(int c)
{
	char junk[1024];
	int i;

	shutdown(c, SHUT_WR);
	for (i = 0; i < 64 && readable(c, 2); i++)
		if (recv(c, junk, sizeof(junk), 0) <= 0)
			break;
	close(c);
}

/*
 * Take the file from @c, whose first @have bytes are at @start, and install
 * it. Return: whether it is installed, which the board's restart follows.
 */
static bool install(int c, const char *head, const char *start, size_t have)
{
	const char *length = header(head, "Content-Length"), *expect = header(head, "Expect");
	const char *mine = header(head, "X-Install"), *why;
	struct single_file f;
	unsigned long size;
	unsigned int wrong;
	uint8_t *buf;
	char *end;

	/* Another site's page cannot send this header without being asked first. */
	if (!mine || *mine != '1') {
		answer(c, "403 Forbidden", "text/plain", "use the installer's own page");
		return false;
	}
	size = length ? strtoul(length, &end, 10) : 0;
	if (!size || size > SINGLE_MAX_FILE) {
		answer(c, "413 Content Too Large", "text/plain",
		       size ? "the file is too large" : "there is no file");
		return false;
	}
	buf = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (buf == MAP_FAILED) {
		answer(c, "500 Internal Server Error", "text/plain", "not enough memory");
		return false;
	}
	if (have > size)
		have = size;
	memcpy(buf, start, have);
	if (expect && !strncasecmp(expect, "100-continue", 12))
		send_all(c, "HTTP/1.1 100 Continue\r\n\r\n", 25);
	while (have < size && readable(c, IDLE_S)) {
		ssize_t n = recv(c, buf + have, size - have, 0);

		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			break;
		have += (size_t)n;
	}
	why = have < size ? "the file did not arrive whole" : single_parse(buf, size, &f);
	if (why) {
		say("refused: %s", why);
		answer(c, "400 Bad Request", "text/plain", why);
		munmap(buf, size);
		return false;
	}
	say("installing %s", f.version);
	answer(c, "200 OK", "text/plain", f.version);
	finish(c);
	put("/sys/class/leds/power:green/trigger", "timer");
	put("/sys/class/leds/power:green/delay_on", "100");
	put("/sys/class/leds/power:green/delay_off", "100");
	wrong = single_install_alone(root, &f, watchdog);
	munmap(buf, size);
	if (!wrong)
		return true;
	say("%u blocks could not be written: send the file again, keep the power on", wrong);
	put("/sys/class/leds/power:green/trigger", "heartbeat");
	return false;
}

/* One request. Return: whether a file was installed. */
static bool serve(int c)
{
	struct timeval limit = { .tv_sec = 10 };
	char buf[HEAD_MAX + 1], *body = NULL;
	size_t len = 0;
	bool done = false;

	setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
	setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
	while (!body && len < HEAD_MAX && readable(c, 5)) {
		ssize_t n = recv(c, buf + len, HEAD_MAX - len, 0);

		if (n <= 0)
			break;
		len += (size_t)n;
		buf[len] = '\0';
		body = strstr(buf, "\r\n\r\n");
	}
	if (!body) {
		close(c);
		return false;
	}
	body[2] = '\0';
	body += 4;
	if (!strncmp(buf, "POST /install ", 14))
		done = install(c, buf, body, len - (size_t)(body - buf));
	else if (!strncmp(buf, "GET / ", 6))
		answer(c, "200 OK", "text/html", page);
	else
		answer(c, "404 Not Found", "text/plain", "not found");
	if (!done)
		finish(c);
	return done;
}

static int listener(uint32_t address, uint16_t port)
{
	struct sockaddr_in in = { .sin_family = AF_INET, .sin_port = htons(port),
				  .sin_addr.s_addr = htonl(address) };
	int s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), on = 1;

	if (s < 0)
		return -1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	if (bind(s, (struct sockaddr *)&in, sizeof(in)) || listen(s, 8)) {
		close(s);
		return -1;
	}
	return s;
}

static void start_system(void)
{
	int fd, seconds = 60;

	mount("devtmpfs", "/dev", "devtmpfs", MS_NOSUID, NULL);
	mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
	mount("sysfs", "/sys", "sysfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
	fd = open("/dev/console", O_RDWR);
	if (fd >= 0) {
		dup2(fd, 0);
		dup2(fd, 1);
		dup2(fd, 2);
		if (fd > 2)
			close(fd);
	}
	watchdog = open("/dev/watchdog", O_WRONLY | O_CLOEXEC);
	if (watchdog >= 0)
		ioctl(watchdog, WDIOC_SETTIMEOUT, &seconds);
	feed();
	put("/sys/class/leds/power:green/trigger", "heartbeat");
	/* Each port answers for its own address only. */
	put("/proc/sys/net/ipv4/conf/all/arp_ignore", "1");
}

int main(int argc, char **argv)
{
	const bool init = getpid() == 1;
	int s = -1, c;

	signal(SIGPIPE, SIG_IGN);
	if (init) {
		start_system();
		say("WaveOS installer");
	} else if (argc == 4 && !strcmp(argv[1], "--serve")) {
		root = argv[3];
	} else {
		fputs("usage: onu-installer --serve PORT ROOT\n", stderr);
		return 2;
	}
	for (;;) {
		if (init)
			ports();
		if (s < 0)
			s = init ? listener(INADDR_ANY, 80) :
				   listener(INADDR_LOOPBACK, (uint16_t)atoi(argv[2]));
		if (s < 0) {
			if (!init) {
				say("no page: %s", strerror(errno));
				return 1;
			}
			feed();
			sleep(1);
			continue;
		}
		if (!readable(s, 1))
			continue;
		c = accept4(s, NULL, NULL, SOCK_CLOEXEC);
		if (c < 0 || !serve(c))
			continue;
		if (!init)
			return 0;
		reboot(RB_AUTOBOOT);
	}
}
