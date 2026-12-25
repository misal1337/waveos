// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* DS-Lite's end on the stick (dslite.h). */

#define _GNU_SOURCE

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/if.h>
#include <linux/ip.h>
#include <linux/if_tunnel.h>
#include <linux/ip6_tunnel.h>
#include <linux/rtnetlink.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include "dslite.h"

/* <net/if.h> has it, which cannot stand beside <linux/if.h>, the tunnel's own need. */
unsigned int if_nametoindex(const char *name);

#define TUNNEL "dslite"
#define TUNNEL_ANY "ip6tnl0"
#define TUNNEL_HOPS 64
#define TUNNEL_HEADER 40
#define ROUTE_METRIC 1024
/* The stick's IPv4 address in the tunnel, which RFC 6333 keeps for it. */
#define B4_ADDRESS 0xc0000002u
#define B4_LEN 29
/* A question is asked again after 2 s, and after 30 s once 6 had no answer. */
#define ASK_AGAIN 2000
#define ASK_LATER 30000
#define ASK_FAST 6
/* An address is asked for anew when it ends, within these, in seconds. */
#define TTL_MIN 300
#define TTL_MAX 3600

#define FAR_FUTURE (INT64_MAX / 4)

void dslite_init(struct dslite *d)
{
	d->sock = -1;
	d->next = FAR_FUTURE;
}

struct request {
	struct nlmsghdr nh;
	union {
		struct ifaddrmsg ifa;
		struct rtmsg rt;
	};
	uint8_t attrs[96];
};

static void attr(struct request *r, unsigned short type, const void *v, size_t len)
{
	struct rtattr *a = (struct rtattr *)(void *)((uint8_t *)r + NLMSG_ALIGN(r->nh.nlmsg_len));

	a->rta_type = type;
	a->rta_len = (unsigned short)RTA_LENGTH(len);
	memcpy(RTA_DATA(a), v, len);
	r->nh.nlmsg_len = NLMSG_ALIGN(r->nh.nlmsg_len) + RTA_ALIGN(a->rta_len);
}

static int address(bool add, int family, const void *addr, uint8_t len, const char *ifname)
{
	const size_t alen = family == AF_INET6 ? 16 : 4;
	struct request r;
	int err;

	memset(&r, 0, sizeof(r));
	r.nh.nlmsg_len = NLMSG_LENGTH(sizeof(r.ifa));
	r.nh.nlmsg_type = add ? RTM_NEWADDR : RTM_DELADDR;
	r.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK | (add ? NLM_F_CREATE | NLM_F_REPLACE : 0);
	r.ifa.ifa_family = (uint8_t)family;
	r.ifa.ifa_prefixlen = len;
	r.ifa.ifa_flags = family == AF_INET6 ? IFA_F_NODAD : 0;
	r.ifa.ifa_index = if_nametoindex(ifname);
	attr(&r, IFA_LOCAL, addr, alen);
	attr(&r, IFA_ADDRESS, addr, alen);
	err = nl_request(&r, r.nh.nlmsg_len);
	return (add && err == -EEXIST) || (!add && err == -EADDRNOTAVAIL) ? 0 : err;
}

/* The IPv4 default route of @table through the tunnel. */
static int default4(uint32_t table)
{
	const uint32_t metric = ROUTE_METRIC, oif = if_nametoindex(TUNNEL);
	struct request r;

	memset(&r, 0, sizeof(r));
	r.nh.nlmsg_len = NLMSG_LENGTH(sizeof(r.rt));
	r.nh.nlmsg_type = RTM_NEWROUTE;
	r.nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK | NLM_F_CREATE | NLM_F_REPLACE;
	r.rt.rtm_family = AF_INET;
	r.rt.rtm_table = table < 256 ? (uint8_t)table : RT_TABLE_UNSPEC;
	r.rt.rtm_protocol = RTPROT_DHCP;
	r.rt.rtm_scope = RT_SCOPE_LINK;
	r.rt.rtm_type = RTN_UNICAST;
	attr(&r, RTA_OIF, &oif, sizeof(oif));
	attr(&r, RTA_PRIORITY, &metric, sizeof(metric));
	attr(&r, RTA_TABLE, &table, sizeof(table));
	return nl_request(&r, r.nh.nlmsg_len);
}

/* An ioctl of the tunnel driver, with the tunnel from @local to @remote. */
static int tunnel(unsigned long cmd, const char *dev, const uint8_t *local, const uint8_t *remote)
{
	struct ip6_tnl_parm p;
	struct ifreq ifr;
	int fd = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0), err;

	if (fd < 0)
		return -errno;
	memset(&p, 0, sizeof(p));
	memset(&ifr, 0, sizeof(ifr));
	memcpy(p.name, TUNNEL, sizeof(TUNNEL));
	p.proto = IPPROTO_IPIP;
	p.hop_limit = TUNNEL_HOPS;
	p.flags = IP6_TNL_F_IGN_ENCAP_LIMIT;
	if (local)
		memcpy(&p.laddr, local, 16);
	if (remote)
		memcpy(&p.raddr, remote, 16);
	strcpy(ifr.ifr_name, dev);
	ifr.ifr_data = (void *)&p;
	err = ioctl(fd, cmd, &ifr) ? -errno : 0;
	close(fd);
	return err;
}

/* The tunnel's MTU, what of the line's its header leaves, and the interface up. */
static int link_up(const char *wan)
{
	struct ifreq ifr;
	int fd = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0), err = 0, mtu = 1280;

	if (fd < 0)
		return -errno;
	memset(&ifr, 0, sizeof(ifr));
	strncpy(ifr.ifr_name, wan, IFNAMSIZ - 1);
	if (!ioctl(fd, SIOCGIFMTU, &ifr) && ifr.ifr_mtu > 1280)
		mtu = ifr.ifr_mtu;
	memset(&ifr, 0, sizeof(ifr));
	strcpy(ifr.ifr_name, TUNNEL);
	ifr.ifr_mtu = mtu - TUNNEL_HEADER;
	if (ioctl(fd, SIOCSIFMTU, &ifr))
		err = -errno;
	if (!err && ioctl(fd, SIOCGIFFLAGS, &ifr))
		err = -errno;
	ifr.ifr_flags |= IFF_UP;
	if (!err && ioctl(fd, SIOCSIFFLAGS, &ifr))
		err = -errno;
	close(fd);
	return err;
}

static void tunnel_down(struct dslite *d)
{
	if (!d->up)
		return;
	/* Its address and routes go with it. */
	tunnel(SIOCDELTUNNEL, TUNNEL, NULL, NULL);
	d->up = false;
	DHCP6D_INFO("DS-Lite: the tunnel is down");
}

/* The tunnel as the stick's end and the AFTR's address have it now. */
static void tunnel_sync(struct dslite *d)
{
	const uint32_t b4 = htonl(B4_ADDRESS);
	char a[INET6_ADDRSTRLEN];
	int err;

	if (!d->have_local || !d->known) {
		tunnel_down(d);
		return;
	}
	if (d->up && !memcmp(d->up_local, d->local, 16) && !memcmp(d->up_remote, d->remote, 16))
		return;
	tunnel_down(d);
	tunnel(SIOCDELTUNNEL, TUNNEL, NULL, NULL);
	err = tunnel(SIOCADDTUNNEL, TUNNEL_ANY, d->local, d->remote);
	if (err) {
		DHCP6D_WARN("DS-Lite: no tunnel: %s", strerror(-err));
		return;
	}
	d->up = true;
	memcpy(d->up_local, d->local, 16);
	memcpy(d->up_remote, d->remote, 16);
	err = address(true, AF_INET, &b4, B4_LEN, TUNNEL);
	if (!err)
		err = link_up(d->wan);
	for (unsigned int i = 0; !err && i < d->ntables; i++)
		err = default4(d->table[i]);
	if (err) {
		DHCP6D_WARN("DS-Lite: the tunnel does not come up: %s", strerror(-err));
		tunnel_down(d);
		return;
	}
	DHCP6D_INFO("DS-Lite: IPv4 goes to %s",
		    inet_ntop(AF_INET6, d->remote, a, sizeof(a)) ? a : "?");
}

static void sock_close(struct dslite *d)
{
	if (d->sock >= 0)
		close(d->sock);
	d->sock = -1;
}

static void local_down(struct dslite *d)
{
	if (d->have_local)
		address(false, AF_INET6, d->local, 128, "lo");
	d->have_local = false;
}

/* ::b4 of the first network of @p: the stick's end of the tunnel. */
static void local_of(const struct prefix *p, uint8_t out[16])
{
	memcpy(out, p->addr, 16);
	out[15] = 0xb4;
}

void dslite_follow(struct dslite *d, const struct client *c, int64_t now)
{
	const char *name = d->want;
	uint8_t local[16], fixed[16];
	bool ask = false;

	if (!name)
		return;
	if (!strcmp(name, "auto"))
		name = c->aftr;
	if (c->bound && c->prefix.len <= 120)
		local_of(&c->prefix, local);
	if (d->have_local && (!c->bound || c->prefix.len > 120 || memcmp(local, d->local, 16))) {
		sock_close(d);
		tunnel_down(d);
		local_down(d);
	}
	if (c->bound && c->prefix.len <= 120 && !d->have_local) {
		int err = address(true, AF_INET6, local, 128, "lo");

		if (err) {
			DHCP6D_WARN("DS-Lite: no address: %s", strerror(-err));
			return;
		}
		memcpy(d->local, local, 16);
		d->have_local = true;
		ask = true;
	}
	if (strcmp(d->name, name)) {
		strcpy(d->name, name);
		d->known = false;
		ask = true;
	}
	if (d->nservers != c->ndns || memcmp(d->servers, c->dns, sizeof(d->servers))) {
		memcpy(d->servers, c->dns, sizeof(d->servers));
		d->nservers = c->ndns;
		ask |= !d->known;
	}
	if (inet_pton(AF_INET6, d->name, fixed) == 1) {
		memcpy(d->remote, fixed, 16);
		d->known = true;
		d->next = FAR_FUTURE;
	} else if (!*d->name) {
		d->next = FAR_FUTURE;
		if (c->bound && !d->warned) {
			DHCP6D_WARN("DS-Lite: the operator names no AFTR (option 64)");
			d->warned = true;
		}
	} else if (ask) {
		d->tries = 0;
		d->next = now;
	}
	tunnel_sync(d);
}

/* The question for the AFTR's address, to the next of the name servers. */
static void ask(struct dslite *d, int64_t now)
{
	struct sockaddr_in6 to = { .sin6_family = AF_INET6, .sin6_port = htons(53) };
	struct sockaddr_in6 from = { .sin6_family = AF_INET6 };
	uint16_t id = (uint16_t)now;
	int fd;

	sock_close(d);
	d->next = now + (d->tries < ASK_FAST ? ASK_AGAIN : ASK_LATER);
	if (!d->have_local || !d->nservers) {
		d->next = FAR_FUTURE;
		return;
	}
	if (d->tries == ASK_FAST)
		DHCP6D_WARN("DS-Lite: no answer for %s", d->name);
	fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	if (fd >= 0) {
		if (read(fd, &id, sizeof(id)) != sizeof(id))
			id = (uint16_t)now;
		close(fd);
	}
	d->qlen = aftr_query(d->name, id, d->query, sizeof(d->query));
	if (!d->qlen) {
		DHCP6D_WARN("DS-Lite: %s: no name", d->name);
		d->next = FAR_FUTURE;
		return;
	}
	memcpy(&to.sin6_addr, d->servers[d->tries++ % d->nservers], 16);
	/* From the prefix's address, by which the session's own table routes. */
	memcpy(&from.sin6_addr, d->local, 16);
	d->sock = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	if (d->sock < 0 || bind(d->sock, (struct sockaddr *)&from, sizeof(from)) ||
	    connect(d->sock, (struct sockaddr *)&to, sizeof(to)) ||
	    send(d->sock, d->query, d->qlen, 0) < 0)
		DHCP6D_DEBUG("DS-Lite: the question did not go out: %s", strerror(errno));
}

void dslite_step(struct dslite *d, int64_t now)
{
	uint8_t in[1232], addr[16];
	uint32_t ttl;
	ssize_t n;

	if (d->sock >= 0) {
		n = recv(d->sock, in, sizeof(in), 0);
		if (n > 0 && aftr_answer(in, (size_t)n, d->query, d->qlen, addr, &ttl)) {
			ttl = ttl < TTL_MIN ? TTL_MIN : ttl > TTL_MAX ? TTL_MAX : ttl;
			sock_close(d);
			memcpy(d->remote, addr, 16);
			d->known = true;
			d->tries = 0;
			d->next = now + (int64_t)ttl * 1000;
			tunnel_sync(d);
		}
	}
	if (now >= d->next)
		ask(d, now);
}

int64_t dslite_deadline(const struct dslite *d)
{
	return d->next;
}

void dslite_down(struct dslite *d)
{
	sock_close(d);
	tunnel_down(d);
	local_down(d);
	d->next = FAR_FUTURE;
}

void dslite_clear(const struct dslite *d, const struct prefix *p)
{
	uint8_t local[16];

	if (!d->want)
		return;
	tunnel(SIOCDELTUNNEL, TUNNEL, NULL, NULL);
	if (p && p->len <= 120) {
		local_of(p, local);
		address(false, AF_INET6, local, 128, "lo");
	}
}
