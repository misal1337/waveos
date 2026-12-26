// SPDX-License-Identifier: GPL-2.0-only
/*
 * Realtek RTL9602C switch: the copper PHY in the switch, behind port 1.
 *
 * The switch has a Gigabit PHY of its own for port 1, reached through a word
 * of command, one of data and one of the answer: a 16-bit register of the
 * address space Realtek's PHYs call OCP. Its clause 22 registers are there at
 * 0xa400, two addresses each, and register 31 chooses another page for the
 * registers from 16 on, as the r8169 driver does for the same kind of PHY.
 * So the PHY is an ordinary one on an MDIO bus of the switch, at the address
 * of its port, and phylib runs it.
 *
 * The access words, the parameters of the PHY's receiver and the layout of the
 * corrections in the chip's fuses are as AliLostInTheDark/openwrt-rtkpon
 * describes them for the VSOL V2802RH. None is verified by this project.
 */

#define pr_fmt(fmt) "rtl9602c-switch: " fmt

#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/iopoll.h>
#include <linux/mii.h>
#include <linux/phy.h>
#include <net/dsa.h>

#include "rtl9602c.h"

#define RTL9602C_GPHY_DATA		0x000000
#define RTL9602C_GPHY_CMD		0x000004
#define RTL9602C_GPHY_CMD_WRITE		BIT(22)
#define RTL9602C_GPHY_CMD_START		BIT(21)
#define RTL9602C_GPHY_CMD_PHY		GENMASK(20, 16)
#define RTL9602C_GPHY_CMD_ADDR		GENMASK(15, 0)
#define RTL9602C_GPHY_ANSWER		0x000008
#define RTL9602C_GPHY_ANSWER_BUSY	BIT(16)
#define RTL9602C_GPHY_ANSWER_DATA	GENMASK(15, 0)
#define RTL9602C_GPHY_TIMEOUT_US	10000

#define RTL9602C_GPHY_PAGE_REG		0x1f
#define RTL9602C_GPHY_STD_PAGE		0xa400

/* The receiver's parameters: an address, then the value at it. */
#define RTL9602C_GPHY_PARAM_ADDR	0xa436
#define RTL9602C_GPHY_PARAM_DATA	0xa438

#define RTL9602C_FUSE_CMD		0x00001c
#define RTL9602C_FUSE_ANSWER		0x000020
#define RTL9602C_FUSE_BUSY		BIT(16)
#define RTL9602C_FUSE_COUNT		11
#define RTL9602C_FUSE_FIRST		12
#define RTL9602C_FUSE_WORDS		256

static int rtl9602c_gphy_idle(struct rtl9602c_priv *p, u32 *v)
{
	return readl_poll_timeout(p->reg + RTL9602C_GPHY_ANSWER, *v,
				  !(*v & RTL9602C_GPHY_ANSWER_BUSY), 1,
				  RTL9602C_GPHY_TIMEOUT_US);
}

static int rtl9602c_gphy_ocp(struct rtl9602c_priv *p, unsigned int phy,
			     u16 addr, bool write, u16 *val)
{
	u32 cmd = FIELD_PREP(RTL9602C_GPHY_CMD_PHY, phy) |
		  FIELD_PREP(RTL9602C_GPHY_CMD_ADDR, addr) |
		  RTL9602C_GPHY_CMD_START;
	u32 v;
	int err;

	err = rtl9602c_gphy_idle(p, &v);
	if (err)
		return err;
	if (write) {
		rtl9602c_w(p, RTL9602C_GPHY_DATA, *val);
		cmd |= RTL9602C_GPHY_CMD_WRITE;
	}
	rtl9602c_w(p, RTL9602C_GPHY_CMD, cmd);
	err = rtl9602c_gphy_idle(p, &v);
	if (!err && !write)
		*val = FIELD_GET(RTL9602C_GPHY_ANSWER_DATA, v);
	return err;
}

static int rtl9602c_gphy_put(struct rtl9602c_priv *p, unsigned int phy,
			     u16 addr, u16 val)
{
	return rtl9602c_gphy_ocp(p, phy, addr, true, &val);
}

/* The address of a register of the page chosen last. */
static u16 rtl9602c_gphy_addr(struct rtl9602c_priv *p, int reg)
{
	if (p->gphy_page != RTL9602C_GPHY_STD_PAGE)
		reg -= 0x10;
	return p->gphy_page + reg * 2;
}

static int rtl9602c_gphy_mdio_read(struct mii_bus *bus, int addr, int reg)
{
	struct rtl9602c_priv *p = bus->priv;
	u16 val;
	int err;

	if (reg == RTL9602C_GPHY_PAGE_REG)
		return p->gphy_page == RTL9602C_GPHY_STD_PAGE ?
			       0 : p->gphy_page >> 4;
	err = rtl9602c_gphy_ocp(p, addr, rtl9602c_gphy_addr(p, reg), false,
				&val);
	return err ?: val;
}

static int rtl9602c_gphy_mdio_write(struct mii_bus *bus, int addr, int reg,
				    u16 val)
{
	struct rtl9602c_priv *p = bus->priv;

	if (reg == RTL9602C_GPHY_PAGE_REG) {
		p->gphy_page = val ? val << 4 : RTL9602C_GPHY_STD_PAGE;
		return 0;
	}
	return rtl9602c_gphy_put(p, addr, rtl9602c_gphy_addr(p, reg), val);
}

static int rtl9602c_fuse(struct rtl9602c_priv *p, unsigned int word, u16 *val)
{
	u32 v;
	int err;

	if (word >= RTL9602C_FUSE_WORDS)
		return -ERANGE;
	rtl9602c_w(p, RTL9602C_FUSE_CMD, RTL9602C_FUSE_BUSY | word);
	err = readl_poll_timeout(p->reg + RTL9602C_FUSE_ANSWER, v,
				 !(v & RTL9602C_FUSE_BUSY), 1, 1000);
	if (!err)
		*val = v & 0xffff;
	return err;
}

/*
 * The corrections of this chip's PHYs in its fuses: the first three words say
 * whether there are any, a word how many, and three words each which PHYs one
 * is for, a bit each, the address and the value. Returns how many were for
 * the PHY of port 1, or a negative error.
 */
static int rtl9602c_gphy_fuses(struct rtl9602c_priv *p)
{
	unsigned int i, n, done = 0;
	u16 w[3];
	int err = 0;

	for (i = 0; i < 3 && !err; i++)
		err = rtl9602c_fuse(p, i, &w[i]);
	if (err || ((w[0] ^ w[1]) & 1) == (w[2] & 1))
		return err;
	err = rtl9602c_fuse(p, RTL9602C_FUSE_COUNT, &w[0]);
	if (err)
		return err;
	n = min_t(unsigned int, w[0] & 0xff,
		  (RTL9602C_FUSE_WORDS - RTL9602C_FUSE_FIRST) / 3);
	for (i = 0; i < n; i++) {
		unsigned int k;

		for (k = 0; k < 3 && !err; k++)
			err = rtl9602c_fuse(p, RTL9602C_FUSE_FIRST + 3 * i + k,
					    &w[k]);
		if (err)
			return err;
		if (!(w[0] | w[1] | w[2]))
			break;
		if ((w[0] & w[1] & w[2]) == 0xffff ||
		    !(w[0] & BIT(RTL9602C_PORT_GPHY)))
			continue;
		err = rtl9602c_gphy_put(p, RTL9602C_PORT_GPHY, w[1], w[2]);
		if (err)
			return err;
		done++;
	}
	return done;
}

/* The receiver's parameters and the chip's own corrections. */
static int rtl9602c_gphy_tune(struct rtl9602c_priv *p)
{
	static const struct {
		u16 addr;
		u16 val;
	} param[] = {
		{ 0x809a, 0x4ad4 }, { 0x809e, 0x0506 }, { 0x809c, 0xd107 },
		{ 0x80a4, 0x930c }, { 0x80a2, 0x8b19 }, { 0x80b0, 0x8006 },
		{ 0x80ac, 0x429c }, { 0x80b4, 0x5319 }, { 0x80b2, 0xff7f },
		{ 0x808e, 0x15a4 }, { 0x8089, 0x6bf7 }, { 0x808a, 0xf708 },
		{ 0x8092, 0x401e }, { 0x8090, 0xe61f }, { 0x8088, 0xb06b },
		{ 0x8062, 0x2000 }, { 0x806a, 0x2300 }, { 0x8072, 0x2300 },
		{ 0x804d, 0x2444 },
	};
	const unsigned int phy = RTL9602C_PORT_GPHY;
	unsigned int i;
	int err;

	/* A setting both PHYs share, which the first one holds. */
	err = rtl9602c_gphy_put(p, 0, 0xa430, 0x019c);
	if (!err)
		err = rtl9602c_gphy_put(p, phy, 0xbce4, 0);
	for (i = 0; i < ARRAY_SIZE(param) && !err; i++) {
		err = rtl9602c_gphy_put(p, phy, RTL9602C_GPHY_PARAM_ADDR,
					param[i].addr);
		if (!err)
			err = rtl9602c_gphy_put(p, phy,
						RTL9602C_GPHY_PARAM_DATA,
						param[i].val);
	}
	return err ?: rtl9602c_gphy_fuses(p);
}

/**
 * rtl9602c_gphy_setup() - the PHY of port 1 on an MDIO bus of the switch
 * @p: the switch
 *
 * Nothing where the device tree has no port 1. The PHY is restarted on its
 * parameters, and the PHY of port 0, whose MAC is on the SerDes lane, is
 * powered down. Parameters that do not take are logged, and the PHY runs on
 * those it has.
 *
 * Context: setup, with PATCH_DONE of RTL9602C_GPHY_CTRL set.
 * Return: 0, or a negative error without the bus.
 */
int rtl9602c_gphy_setup(struct rtl9602c_priv *p)
{
	const u16 bmcr = MII_BMCR * 2 + RTL9602C_GPHY_STD_PAGE;
	struct dsa_switch *ds = &p->ds;
	struct mii_bus *bus;
	int err;

	if (!dsa_is_user_port(ds, RTL9602C_PORT_GPHY))
		return 0;

	p->gphy_page = RTL9602C_GPHY_STD_PAGE;
	err = rtl9602c_gphy_tune(p);
	if (err < 0)
		pr_warn("port 1: the PHY keeps the parameters it had: %pe\n",
			ERR_PTR(err));
	else
		pr_info("port 1: PHY parameters written, %d from the fuses\n",
			err);
	rtl9602c_gphy_put(p, 0, bmcr, BMCR_ANENABLE | BMCR_PDOWN);
	rtl9602c_gphy_put(p, RTL9602C_PORT_GPHY, bmcr,
			  BMCR_ANENABLE | BMCR_PDOWN);
	usleep_range(10000, 12000);
	err = rtl9602c_gphy_put(p, RTL9602C_PORT_GPHY, bmcr,
				BMCR_ANENABLE | BMCR_FULLDPLX | BMCR_SPEED1000);
	if (err)
		return err;

	bus = devm_mdiobus_alloc(p->dev);
	if (!bus)
		return -ENOMEM;
	bus->name = "rtl9602c internal PHY";
	snprintf(bus->id, MII_BUS_ID_SIZE, "rtl9602c-gphy");
	bus->priv = p;
	bus->parent = p->dev;
	bus->read = rtl9602c_gphy_mdio_read;
	bus->write = rtl9602c_gphy_mdio_write;
	bus->phy_mask = ~BIT(RTL9602C_PORT_GPHY);
	err = devm_mdiobus_register(p->dev, bus);
	if (err)
		return err;
	/* DSA takes the PHY at the port's own number from here. */
	ds->user_mii_bus = bus;
	return 0;
}

#if IS_ENABLED(CONFIG_NET_DSA_RTL9602C_KUNIT_TEST)
#include "rtl9602c-gphy-test.c"
#endif
