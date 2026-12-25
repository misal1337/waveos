// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 Paweł Phan <szop.hektar_1w@icloud.com>

/*
 * applyhost: the host side of passthrough: the links a session hands its
 * address down by, and the local networks the stick routes, with their DHCP
 * servers.
 */

#define _GNU_SOURCE

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include <linux/ethtool.h>
#include <linux/sockios.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>

#include "applyconf.h"
#include "applyfw.h"
#include "applyhost.h"
#include "applyipoe.h"
#include "applyppp.h"
#include "applyutil.h"

static bool state_field(const char *path, const char *key, char *out);
static bool cidr4_overlap(const char *a, const char *b);

/*
 * The address network $1 had before the change on trial, where it has another
 * now: whoever made the change reached the stick there, and must again to
 * confirm it. Empty without one, or for a network in another VLAN then.
 */
static char *addr_before(int n, char *out)
{
	char path[PATH_MAX], addr[32], vlan[32], conn[32], v[VAL];

	out[0] = '\0';
	if (!g_in_trial && !exists(TRIAL))
		return out;
	snprintf(addr, sizeof(addr), "LAN%d_ADDRESS", n);
	snprintf(vlan, sizeof(vlan), "LAN%d_VLAN", n);
	snprintf(conn, sizeof(conn), "LAN%d_CONN", n);
	PATHF(path, "%s/onu.conf", KEPT);
	if (!state_field(path, conn, v) || !*v)
		return out;
	state_field(path, vlan, v);
	if (strcmp(v, lan_setting(n, "VLAN")))
		return out;
	state_field(path, addr, out);
	if (!only_of(out, "0123456789./") || !strcmp(out, lan_setting(n, "ADDRESS")))
		out[0] = '\0';
	return out;
}

/*
 * The management address, when a change on trial gives the host link's network
 * @addr, which takes the place of the management interface (lan_mgmt_sync()),
 * another address of the same subnet: whoever made the change is at the
 * management address and must reach it to confirm. Empty otherwise.
 */
static char *mgmt_before(const char *addr, char *out)
{
	char path[PATH_MAX];

	out[0] = '\0';
	if (!g_in_trial && !exists(TRIAL))
		return out;
	PATHF(path, "%s/run/onu-mgmt", g_root);
	if (!state_field(path, "ADDRESS", out) || !only_of(out, "0123456789./") ||
	    !strcmp(out, addr) || !cidr4_overlap(addr, out))
		out[0] = '\0';
	return out;
}

/*
 * The local networks as netifd's part "nets": each one's interface, a VLAN on
 * the host link or the host link itself, with the stick's address in it and
 * a strict reverse-path check, and a rule that sends what comes from the
 * network to its connection's table; in the table of each connection that
 * networks go out by, the routes to all of the networks, and a session's
 * default route (an IPoE connection's is its own part's, ipoe_net()).
 * Without networks the part goes.
 */
void lans_net(void)
{
	int l[MAX_LANS], c = lans(l);
	struct words conns = { 0 };
	struct buf b = { 0 };
	char ifn[VAL], net[VAL], table[VAL], was[VAL];

	if (!c) {
		run(0, "onu-net", "del", "nets", NULL);
		return;
	}
	for (int i = 0; i < c; i++) {
		bool v6 = false;

		for (int n = 1; n <= MAX_SESSIONS; n++)
			v6 |= lan6_of(n) == l[i];
		lan_if(l[i], ifn);
		buf_puts(&b, "config device\n");
		if (strcmp(ifn, "eth0"))
			buf_printf(&b,
				   "\toption type '8021q'\n\toption ifname 'eth0'\n\toption vid '%s'\n",
				   lan_setting(l[i], "VLAN"));
		buf_printf(&b, "\toption name '%s'\n\toption rpfilter 'strict'\n", ifn);
		buf_printf(&b, "\toption ipv6 '%d'\n\n", v6);
		buf_printf(&b,
			   "config interface 'net%d'\n\toption device '%s'\n\toption proto 'static'\n",
			   l[i], ifn);
		addr_before(l[i], was);
		if (!*was && !strcmp(ifn, "eth0"))
			mgmt_before(lan_setting(l[i], "ADDRESS"), was);
		if (*was)
			buf_printf(&b, "\tlist ipaddr '%s'\n\tlist ipaddr '%s'\n\n",
				   lan_setting(l[i], "ADDRESS"), was);
		else
			buf_printf(&b, "\toption ipaddr '%s'\n\n", lan_setting(l[i], "ADDRESS"));
		buf_printf(&b, "config rule\n\toption src '%s'\n\toption lookup '%s'\n\n",
			   lan_net(l[i], net),
			   table_of_conn(lan_conn(l[i]), table));
	}
	lan_conns(&conns);
	for (size_t k = 0; k < conns.n; k++) {
		table_of_conn(conns.v[k], table);
		if (starts(conns.v[k], "pppoe:")) {
			buf_printf(&b, "config route\n\toption interface 'ses%s'\n",
				   conns.v[k] + 6);
			buf_printf(&b, "\toption target '0.0.0.0/0'\n\toption table '%s'\n\n",
				   table);
		}
		for (int i = 0; i < c; i++) {
			buf_printf(&b, "config route\n\toption interface 'net%d'\n", l[i]);
			buf_printf(&b, "\toption target '%s'\n\toption table '%s'\n\n",
				   lan_net(l[i], net),
				   table);
		}
	}
	if (run_in(0, &b, "onu-net", "set", "nets", NULL))
		log_msg("netifd was not given the local networks");
	words_free(&conns);
	buf_free(&b);
}

/*
 * Network $1's DHCP server, when its DHCP is on: the addresses of its pool,
 * all of the network's but its first and last when none is given (the server
 * never leases its own), the stick as the router, the IPv4 name servers of
 * its connection once it has them, the lease's time, and the fixed address
 * of each of its devices. It writes its leases every ten seconds, so that the
 * status daemon shows a device soon.
 */
void lan_dhcp(int n)
{
	char name[32], conf[PATH_MAX], leases[PATH_MAX];
	char host[VAL], from[VAL], to[VAL], v[VAL], prefix[32];
	struct words lines = { 0 }, dns = { 0 };
	struct buf b = { 0 };
	const char *addr, *conn;
	uint32_t mask, net;
	long long count;

	snprintf(name, sizeof(name), "udhcpd-net%d", n);
	PATHF(conf, "%s/run/udhcpd-net%d.conf", g_root, n);
	PATHF(leases, "%s/run/udhcpd-net%d.leases", g_root, n);
	svc_stop(name);
	if (strcmp(lan_setting(n, "DHCP"), "on") || !*lan_setting(n, "CONN")) {
		rm_f(conf);
		return;
	}
	addr = lan_setting(n, "ADDRESS");
	mask = len_mask(addr_len(addr));
	net = ip_num(addr_only(addr, host)) & mask;
	copy_val(from, lan_setting(n, "POOL_FROM"));
	copy_val(to, lan_setting(n, "POOL_TO"));
	if (!*from)
		num_ip(net + 1, from);
	if (!*to)
		num_ip(net + (~mask & 0xffffffffu) - 1, to);
	count = (long long)ip_num(to) - (long long)ip_num(from) + 1;
	if (count > 512)
		count = 512;
	conn = lan_conn(n);
	if (starts(conn, "pppoe:")) {
		session_dns((int)num_of(conn + 6), '.', &dns);
	} else {
		/* udhcpd gives IPv4 name servers alone. */
		struct words all = { 0 };

		ipoe_dns((int)num_of(after_colon(conn)), &all);
		for (size_t i = 0; i < all.n; i++)
			if (!strchr(all.v[i], ':'))
				words_add(&dns, all.v[i]);
		words_free(&all);
	}
	buf_printf(&b, "interface %s\nstart %s\nend %s\nmax_leases %lld\n", lan_if(n, v), from, to,
		   count);
	buf_printf(&b, "lease_file %s\npidfile %s/udhcpd-net%d.pid\nauto_time 10\n", leases, RUN,
		   n);
	buf_printf(&b, "opt subnet %s\nopt router %s\n", num_ip(mask, v), host);
	if (dns.n) {
		buf_puts(&b, "opt dns ");
		words_join(&dns, " ", &b);
		buf_puts(&b, "\n");
	}
	buf_printf(&b, "opt lease %s\n", lan_setting(n, "LEASE"));
	snprintf(prefix, sizeof(prefix), "=%d/", n);
	conf_lines(&lines);
	for (size_t i = 0; i < lines.n; i++) {
		const char *eq = keyed(lines.v[i], "FIXED", false);
		struct words f = { 0 };
		const char *s;

		if (!eq || !starts(eq, prefix))
			continue;
		/* IFS='=/' read -r _ _ MAC IP: the fourth field takes the rest. */
		s = lines.v[i];
		for (int k = 0; k < 3; k++) {
			size_t len = strcspn(s, "=/");

			words_addn(&f, s, len);
			s += len;
			if (*s)
				s++;
		}
		buf_printf(&b, "static_lease %s %s\n", field(&f, 2), s);
		words_free(&f);
	}
	write_text(conf, b.p, b.len);
	if (!exists(leases))
		write_text(leases, "", 0);
	SVC_START(name, "--", "udhcpd", "-f", conf);
	words_free(&lines);
	words_free(&dns);
	buf_free(&b);
}

/*
 * Keep /run/onu-lan-addrs in sync with the active HGU LAN gateway IPs so
 * onu-run binds pond (Web UI) and dropbear (SSH) on each LAN gateway IP too.
 * When the address list changes on a live device, respawn pond and dropbear
 * after a 2-second delay so pond finishes replying to the caller and netifd
 * finishes adding the new LAN IP first.
 */
void lan_addrs_sync(bool active)
{
	char path[PATH_MAX], host[VAL];
	struct buf want = { 0 }, have = { 0 };
	int l[MAX_LANS], c = active ? lans(l) : 0;
	bool changed;

	if (g_in_trial || exists(TRIAL))
		return;
	PATHF(path, "%s/run/onu-lan-addrs", g_root);
	cat(path, &have);
	for (int i = 0; i < c; i++) {
		const char *addr = lan_setting(l[i], "ADDRESS");

		if (addr && *addr) {
			addr_only(addr, host);
			buf_printf(&want, "%s\n", host);
		}
	}
	changed = strcmp(buf_str(&want), buf_str(&have)) != 0;
	if (changed) {
		if (want.len)
			write_text(path, want.p, want.len);
		else
			rm_f(path);
		if (!getenv("ONU_ROOT")) {
			pid_t pid = fork();

			if (pid == 0) {
				setsid();
				sleep(2);
				execl("/bin/sh", "sh", "-c",
				      "killall pond dropbear 2>/dev/null || true", NULL);
				_exit(0);
			}
		}
	}
	buf_free(&want);
	buf_free(&have);
}

/* Read KEY=... from a simple KEY=VALUE file into @out; false if absent. */
static bool state_field(const char *path, const char *key, char *out)
{
	struct buf text = { 0 };
	struct words lines = { 0 };
	size_t klen = strlen(key);
	bool found = false;

	*out = '\0';
	cat(path, &text);
	words_lines(&lines, buf_str(&text));
	for (size_t i = 0; i < lines.n; i++) {
		if (!strncmp(lines.v[i], key, klen) && lines.v[i][klen] == '=') {
			copy_val(out, lines.v[i] + klen + 1);
			found = true;
			break;
		}
	}
	words_free(&lines);
	buf_free(&text);
	return found;
}

/*
 * When an untagged HGU LAN (eth0) is active and the 2.5GbE port's PVID is
 * still the default management VLAN (e.g. 4094), switch runtime PVID to 1 so
 * untagged frames reach the HGU LAN (DHCP + Web UI on the LAN gateway IP).
 * When the untagged LAN is removed, restore the stored management PVID.
 */
bool g_in_trial;

static bool parse_cidr4(const char *s, uint32_t *ip, unsigned int *plen)
{
	unsigned int a, b, c, d, p;

	if (!s || sscanf(s, "%u.%u.%u.%u/%u", &a, &b, &c, &d, &p) != 5)
		return false;
	if (a > 255 || b > 255 || c > 255 || d > 255 || p > 32)
		return false;
	*ip = (a << 24) | (b << 16) | (c << 8) | d;
	*plen = p;
	return true;
}

static bool cidr4_overlap(const char *a, const char *b)
{
	uint32_t ia, ib, mask;
	unsigned int pa, pb, p;

	if (!parse_cidr4(a, &ia, &pa) || !parse_cidr4(b, &ib, &pb))
		return false;
	p = pa < pb ? pa : pb;
	mask = p == 0 ? 0u : (~0u << (32 - p));
	return (ia & mask) == (ib & mask);
}

/*
 * When an untagged HGU LAN (eth0) shares a subnet with /run/onu-mgmt's
 * ADDRESS (e.g. both 192.168.1.1/24), suppress the duplicate mgmt VLAN
 * interface from netifd so eth0 is the sole owner of that subnet. When a
 * separate out-of-band management subnet is configured (e.g. 192.168.10.1/24),
 * both remain active simultaneously.
 *
 * A change on trial does so at once: with the subnet on both interfaces, and
 * what is for the address still handed to the management VLAN, the answers to
 * the stick's ARP requests on eth0 went there too, so eth0 reached no host of
 * the network by IPv4, the one that is to confirm the change among them
 * (measured, 2026-12-25). What the trial leaves as it was is the management
 * interface suppressed while a network of the stick's own is there: the
 * address of before is on eth0 (addr_before()). Without a network it is back
 * at once, as nothing else has the address.
 */
void lan_mgmt_sync(bool active)
{
	char marker[PATH_MAX], mgmt_path[PATH_MAX], mgmt_addr[VAL], ifn[VAL];
	int l[MAX_LANS], c = active ? lans(l) : 0;
	bool overlap = false;

	PATHF(marker, "%s/run/onu-mgmt-suppressed", g_root);
	PATHF(mgmt_path, "%s/run/onu-mgmt", g_root);
	if (state_field(mgmt_path, "ADDRESS", mgmt_addr) && *mgmt_addr) {
		for (int i = 0; i < c; i++) {
			if (!strcmp(lan_if(l[i], ifn), "eth0")) {
				const char *addr = lan_setting(l[i], "ADDRESS");

				if (addr && cidr4_overlap(addr, mgmt_addr)) {
					overlap = true;
					break;
				}
			}
		}
	}
	if (!overlap && c && (g_in_trial || exists(TRIAL)))
		return;
	if (overlap) {
		if (!exists(marker)) {
			write_text(marker, "1\n", 2);
			run(RUN_QUIET_ERR, "onu-net", "del", "mgmt", NULL);
		}
	} else if (exists(marker)) {
		char vlan[VAL] = "", data[VAL] = "", gw[VAL] = "";

		rm_f(marker);
		if (state_field(mgmt_path, "VLAN", vlan) && *vlan && *mgmt_addr) {
			state_field(mgmt_path, "DATA_ADDRESS", data);
			state_field(mgmt_path, "GATEWAY", gw);
			/*
			 * onu-mgmt has "onu-apply guard" run, which would wait
			 * for the lock held here: this one does it instead.
			 */
			setenv("ONU_APPLY_WITHIN", "1", 1);
			run(RUN_QUIET_ERR, "onu-mgmt", "start", vlan, mgmt_addr, data, gw, NULL);
			unsetenv("ONU_APPLY_WITHIN");
			guard_fw();
		}
	}
}

/*
 * The VLAN the untagged network $1 is in inside the switch: its session's,
 * when it is the one network and the session is up, so that the switch
 * forwards its flows itself; else "1", for none. With several networks the tag
 * cannot be taken from all that comes in that VLAN, and the CPU forwards the
 * untagged one's. Before the session is up nothing of the host's may enter its
 * VLAN: a router that still dials by itself, with the MAC address the session
 * was given of it, takes the concentrator's answers, and the discovery times
 * out for as long as it does (measured). An IPoE connection has none: its
 * lease and its gateway's ARP come untagged by the same way.
 */
static char *untagged_vlan(int l, int count, char *out)
{
	const char *conn = lan_conn(l);
	char up[PATH_MAX];

	out[0] = '\0';
	if (count == 1 && starts(conn, "pppoe:") &&
	    readable(PATHF(up, "%s/%s/up", SESSIONS, conn + 6)))
		session_vlan(atoi(conn + 6), out);
	if (!*out)
		copy_val(out, "1");
	return out;
}

/*
 * An untagged network of the stick's own has the host's untagged frames,
 * whatever PVID the store holds, a service's too: onu-pvid keeps that one for
 * when the network goes. In a trial it follows the management interface: the
 * untagged frames are the network's once that is suppressed (lan_mgmt_sync()).
 * It runs again when a session comes up or ends (untagged_vlan()).
 */
void lan_pvid_sync(bool active)
{
	char marker[PATH_MAX], pvid_path[PATH_MAX];
	char cur_pvid[VAL], ifn[VAL], vlan[VAL];
	int l[MAX_LANS], c = active ? lans(l) : 0;
	bool has_untagged = false;

	PATHF(marker, "%s/run/onu-mgmt-suppressed", g_root);
	if (c && (g_in_trial || exists(TRIAL)) && !exists(marker))
		return;
	for (int i = 0; i < c; i++) {
		if (!strcmp(lan_if(l[i], ifn), "eth0")) {
			has_untagged = true;
			untagged_vlan(l[i], c, vlan);
			break;
		}
	}
	PATHF(marker, "%s/run/onu-pvid-hgu", g_root);
	PATHF(pvid_path, "%s/run/onu-pvid", g_root);
	if (has_untagged) {
		if (state_field(pvid_path, "PVID", cur_pvid)) {
			write_line(marker, vlan);
			if (run(0, "onu-pvid", "runtime", "1", NULL))
				rm_f(marker);
		}
	} else if (exists(marker)) {
		rm_f(marker);
		run(0, "onu-pvid", "apply", NULL);
	}
}

/*
 * The local networks up: netifd's part, each network's DHCP server, and the
 * NAT they go out through; a network that went takes its server with it.
 */
void lans_up(void)
{
	lans_net();
	for (int n = 1; n <= MAX_LANS; n++)
		lan_dhcp(n);
	lans_fw();
	lan_mgmt_sync(true);
	lan_addrs_sync(true);
	lan_pvid_sync(true);
}

static void lans_down(void)
{
	for (int n = 1; n <= MAX_LANS; n++) {
		char name[32], path[PATH_MAX];

		snprintf(name, sizeof(name), "udhcpd-net%d", n);
		svc_stop(name);
		rm_f(PATHF(path, "%s/run/udhcpd-net%d.conf", g_root, n));
	}
	run(0, "onu-net", "del", "nets", NULL);
	fw_clear();
	lan_mgmt_sync(false);
	lan_addrs_sync(false);
	lan_pvid_sync(false);
}

/*
 * The devices behind the stick ask for their addresses again when what the
 * host link gives them is another network, or none of the stick's any more:
 * its link is negotiated again, as a cable pulled and put back, once the
 * answer to whoever made the change is out. Not at boot, when the link has
 * just come up, nor in a trial, whose maker must reach the stick yet. A lane
 * that negotiates nothing, an SFP stick's, has nothing to start again: its
 * host asks when its lease ends, or when the stick is plugged in anew.
 */
void lan_renew(bool active)
{
	char path[PATH_MAX];
	struct buf want = { 0 }, have = { 0 };
	int l[MAX_LANS], c = active ? lans(l) : 0;
	bool first;

	if (g_in_trial || exists(TRIAL))
		return;
	for (int i = 0; i < c; i++)
		buf_printf(&want, "%s %s %s %s %s\n", lan_setting(l[i], "VLAN"),
			   lan_setting(l[i], "ADDRESS"), lan_setting(l[i], "DHCP"),
			   lan_setting(l[i], "POOL_FROM"), lan_setting(l[i], "POOL_TO"));
	if (!want.len)
		buf_puts(&want, "none\n");
	PATHF(path, "%s/run/onu-lan-given", g_root);
	first = !exists(path);
	cat(path, &have);
	buf_chomp(&want);
	if (!strcmp(buf_str(&want), buf_str(&have)))
		goto out;
	write_line(path, buf_str(&want));
	if (first)
		goto out;
	log_msg("the host link is negotiated again, so that the devices ask for new addresses");
	if (!getenv("ONU_ROOT") && fork() == 0) {
		struct ethtool_value again = { .cmd = ETHTOOL_NWAY_RST };
		struct ifreq ifr = { .ifr_name = "eth0" };
		int fd;

		setsid();
		sleep(3);
		ifr.ifr_data = (void *)&again;
		fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
		if (fd >= 0)
			ioctl(fd, SIOCETHTOOL, &ifr);
		_exit(0);
	}
out:
	buf_free(&want);
	buf_free(&have);
}

/* Whether the switch's L3 engine decrements the TTL or hop limit of what it routes. */
static void ttl_decrement(const char *on)
{
	if (run(0, "onu-nl", "param", "l3_ttl_decrement", on, NULL))
		log_msg("the switch did not take l3_ttl_decrement %s", on);
}

/*
 * The links $1 as netifd's part "links": each a VLAN on the host link, or the
 * host link itself, with the stick's address, a strict reverse-path check,
 * and IPv6 where a session hands its prefix down by it (the host link keeps
 * its own). Without links the part goes.
 */
static void links_net(const struct words *links)
{
	int s[MAX_SESSIONS], cs = sessions(s);
	struct buf b = { 0 };

	if (!links->n) {
		run(0, "onu-net", "del", "links", NULL);
		return;
	}
	for (size_t i = 0; i < links->n; i++) {
		const char *lan = links->v[i];
		int v6 = !strcmp(lan, "eth0");

		for (int n = 0; n < cs; n++) {
			char dv[VAL], lk[VAL];

			if (!strcmp(link_of(down_vlan(s[n], dv), lk), lan) && hands(s[n], "ipv6"))
				v6 = 1;
		}
		buf_puts(&b, "config device\n");
		if (strcmp(lan, "eth0"))
			buf_printf(&b,
				   "\toption type '8021q'\n\toption ifname 'eth0'\n\toption vid '%s'\n",
				   starts(lan, "lan") ? lan + 3 : lan);
		buf_printf(&b, "\toption name '%s'\n\toption rpfilter 'strict'\n", lan);
		buf_printf(&b, "\toption ipv6 '%d'\n\n", v6);
		buf_printf(&b, "config interface '%s'\n\toption device '%s'\n", lan, lan);
		buf_puts(&b, "\toption proto 'static'\n");
		buf_printf(&b, "\toption ipaddr '%s/32'\n\n", LINK_ADDRESS);
	}
	if (run_in(0, &b, "onu-net", "set", "links", NULL))
		log_msg("netifd was not given the links to the host");
	buf_free(&b);
}

/*
 * Passthrough mode: the links to the host, one for each VLAN the sessions
 * hand their addresses down in, a VLAN on the host link or the host link
 * itself, with the stick's address on each; the sessions' addresses come
 * later. The stick stands in for the operator's ONT between the router and
 * the concentrator, which is no hop: the switch routes the sessions' packets
 * with their TTL unchanged, as it does the gateway the router is given.
 * A link forwards only what comes from the address it hands on (BCP 38): a
 * strict reverse-path check drops a packet whose source the stick would not
 * route back by the link. Without it, packets of any source that reached the
 * stick's MAC on the link went out into the session (measured: about half of
 * 1000, the rest cut by the limit on the frames to the CPU). The switch routes
 * only the handed address's own packets in hardware.
 */
void pass_up(void)
{
	struct words links = { 0 };
	int l[MAX_LANS];

	write_line(FORWARD, "1");
	/* A router of local networks is a hop: what it routes counts it. */
	ttl_decrement(lans(l) ? "true" : "false");
	pass_links(&links);
	links_net(&links);
	words_free(&links);
}

void pass_down(void)
{
	struct words none = { 0 };
	char path[PATH_MAX];

	lans_down();
	ipoes_down();
	sessions_down();
	links_net(&none);
	rm_f(PATHF(path, "%s/run/onu-lan", g_root));
	rm_f(PATHF(path, "%s/run/onu-pass", g_root));
	rm_f(PATHF(path, "%s/run/onu-pass-proxy", g_root));
	ttl_decrement("true");
	write_line(FORWARD, "0");
	write_line(FORWARD6, "0");
}
