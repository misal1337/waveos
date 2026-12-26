// SPDX-License-Identifier: GPL-2.0-only
/*
 * KUnit tests of the PHY behind port 1 (rtl9602c-gphy.c), whose file includes
 * this one: the words its accesses write, over memory in place of the switch.
 */

#include <kunit/test.h>

static struct mii_bus *rtl9602c_gphy_test_bus(struct kunit *test, u32 answer)
{
	struct rtl9602c_priv *p = kunit_kzalloc(test, sizeof(*p), GFP_KERNEL);
	struct mii_bus *bus = kunit_kzalloc(test, sizeof(*bus), GFP_KERNEL);
	u32 *window = kunit_kzalloc(test, 0x40, GFP_KERNEL);

	KUNIT_ASSERT_NOT_NULL(test, p);
	KUNIT_ASSERT_NOT_NULL(test, bus);
	KUNIT_ASSERT_NOT_NULL(test, window);
	p->reg = (void __iomem *)window;
	p->gphy_page = RTL9602C_GPHY_STD_PAGE;
	rtl9602c_w(p, RTL9602C_GPHY_ANSWER, answer);
	bus->priv = p;
	return bus;
}

static u32 rtl9602c_gphy_test_reg(struct mii_bus *bus, u32 off)
{
	return rtl9602c_r(bus->priv, off);
}

/* Register 1 of PHY 1: a read of 0xa402, the answer without its flag. */
static void rtl9602c_test_gphy_read(struct kunit *test)
{
	struct mii_bus *bus = rtl9602c_gphy_test_bus(test, 0x796d);

	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_mdio_read(bus, 1, MII_BMSR), 0x796d);
	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_test_reg(bus, RTL9602C_GPHY_CMD),
			0x0021a402u);
}

/* Register 0 of PHY 1 written: the data first, then the write at 0xa400. */
static void rtl9602c_test_gphy_write(struct kunit *test)
{
	struct mii_bus *bus = rtl9602c_gphy_test_bus(test, 0);

	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_mdio_write(bus, 1, MII_BMCR, 0x1140), 0);
	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_test_reg(bus, RTL9602C_GPHY_DATA),
			0x1140u);
	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_test_reg(bus, RTL9602C_GPHY_CMD),
			0x0061a400u);
}

/* Page 0xa43, register 0x1a, as Realtek's PHY driver reads the link: 0xa434. */
static void rtl9602c_test_gphy_page(struct kunit *test)
{
	struct mii_bus *bus = rtl9602c_gphy_test_bus(test, 0);

	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_mdio_read(bus, 1, 0x1f), 0);
	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_mdio_write(bus, 1, 0x1f, 0xa43), 0);
	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_mdio_read(bus, 1, 0x1f), 0xa43);
	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_mdio_read(bus, 1, 0x1a), 0);
	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_test_reg(bus, RTL9602C_GPHY_CMD),
			0x0021a434u);
	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_mdio_write(bus, 1, 0x1f, 0), 0);
	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_mdio_read(bus, 1, MII_PHYSID1), 0);
	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_test_reg(bus, RTL9602C_GPHY_CMD),
			0x0021a404u);
}

/* A PHY that never answers is an error, not a value. */
static void rtl9602c_test_gphy_busy(struct kunit *test)
{
	struct mii_bus *bus = rtl9602c_gphy_test_bus(test, RTL9602C_GPHY_ANSWER_BUSY);

	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_mdio_read(bus, 1, MII_BMSR), -ETIMEDOUT);
	KUNIT_EXPECT_EQ(test, rtl9602c_gphy_mdio_write(bus, 1, MII_BMCR, 0), -ETIMEDOUT);
}

static struct kunit_case rtl9602c_gphy_test_cases[] = {
	KUNIT_CASE(rtl9602c_test_gphy_read),
	KUNIT_CASE(rtl9602c_test_gphy_write),
	KUNIT_CASE(rtl9602c_test_gphy_page),
	KUNIT_CASE(rtl9602c_test_gphy_busy),
	{ }
};

static struct kunit_suite rtl9602c_gphy_test_suite = {
	.name = "rtl9602c-gphy",
	.test_cases = rtl9602c_gphy_test_cases,
};

kunit_test_suite(rtl9602c_gphy_test_suite);
