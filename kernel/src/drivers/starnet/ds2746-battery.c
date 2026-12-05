// SPDX-License-Identifier: GPL-2.0-only
/*
 * The battery of an HTC QSD8250 phone through its DS2746 gauge, for Starnet OS (2 Dec 2026).
 *
 * The HD2 has a Maxim DS2746 at I2C address 0x26: voltage, current and the charge it has counted (ACR), each a
 * big-endian word. The scaling is the HD2's own (its Android ds2746_param.c, as qemu-hd2 models it): 2.44 mV a
 * step for the voltage, the current and the count through the board's sense factor 1580/625, the count offset
 * by 500 mAh. Linux sees it as /sys/class/power_supply/battery: capacity, status, voltage and current.
 *
 * Not proved on the Mozart: that it has this gauge, at this address, with this sense resistor. Its battery is
 * 1300 mAh (the HD2's 1230): charge-full-design-microamp-hours says which.
 */
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/power_supply.h>

#define DS_VOLT		0x0c
#define DS_CURRENT	0x0e
#define DS_ACR		0x10

struct gauge {
	struct i2c_client *client;
	struct power_supply *psy;
	u32 full_uah, num, den;
};

static int ds_word(struct gauge *g, u8 reg, u16 *v)
{
	u8 b[2];
	struct i2c_msg msgs[2] = {
		{ .addr = g->client->addr, .flags = 0, .len = 1, .buf = &reg },
		{ .addr = g->client->addr, .flags = I2C_M_RD, .len = 2, .buf = b },
	};
	int r = i2c_transfer(g->client->adapter, msgs, 2);

	if (r != 2)
		return r < 0 ? r : -EIO;
	*v = b[0] << 8 | b[1];
	return 0;
}

static int ds_read(struct gauge *g, int *mv, int *ma, int *mah)
{
	u16 v, i, a;
	int r = ds_word(g, DS_VOLT, &v) ?: ds_word(g, DS_CURRENT, &i) ?: ds_word(g, DS_ACR, &a);

	if (r)
		return r;
	*mv = (v >> 4) * 244 / 100;
	*ma = (int)(s16)i / 4 * (int)g->den / (int)g->num;
	*mah = DIV_ROUND_CLOSEST((int)(s16)a * (int)g->den, (int)g->num) - 500;     /* rounded: a full 1230 is not 1229 */
	return 0;
}

static int ds_capacity(struct gauge *g, int mah)
{
	int full = g->full_uah / 1000;

	return clamp_t(int, DIV_ROUND_CLOSEST(mah * 100, full), 0, 100);
}

static int ds_get(struct power_supply *psy, enum power_supply_property p, union power_supply_propval *val)
{
	struct gauge *g = power_supply_get_drvdata(psy);
	int mv, ma, mah, r;

	if (p == POWER_SUPPLY_PROP_TECHNOLOGY) {
		val->intval = POWER_SUPPLY_TECHNOLOGY_LION;
		return 0;
	}
	if (p == POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN) {
		val->intval = g->full_uah;
		return 0;
	}
	r = ds_read(g, &mv, &ma, &mah);
	if (p == POWER_SUPPLY_PROP_PRESENT) {
		val->intval = !r;
		return 0;
	}
	if (r)
		return r;
	switch (p) {
	case POWER_SUPPLY_PROP_STATUS:
		/* no charger driver says whether a cable is in: the current does. A running phone draws far more than
		 * 20 mA, so next to nothing flowing means a charger is carrying it: full if nearly full, else stopped */
		val->intval = ma > 20 ? POWER_SUPPLY_STATUS_CHARGING :
			      ma < -20 ? POWER_SUPPLY_STATUS_DISCHARGING :
			      ds_capacity(g, mah) >= 95 ? POWER_SUPPLY_STATUS_FULL : POWER_SUPPLY_STATUS_NOT_CHARGING;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = mv * 1000;
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = ma * 1000;
		break;
	case POWER_SUPPLY_PROP_CHARGE_NOW:
		val->intval = max(mah, 0) * 1000;
		break;
	case POWER_SUPPLY_PROP_CAPACITY:
		val->intval = ds_capacity(g, mah);
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static const enum power_supply_property ds_props[] = {
	POWER_SUPPLY_PROP_STATUS, POWER_SUPPLY_PROP_PRESENT, POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_VOLTAGE_NOW, POWER_SUPPLY_PROP_CURRENT_NOW, POWER_SUPPLY_PROP_CHARGE_NOW,
	POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN, POWER_SUPPLY_PROP_CAPACITY,
};

static const struct power_supply_desc ds_desc = {
	.name = "battery",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = ds_props,
	.num_properties = ARRAY_SIZE(ds_props),
	.get_property = ds_get,
};

static int ds_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct power_supply_config cfg = { };
	struct gauge *g;
	int mv, ma, mah, r;

	g = devm_kzalloc(dev, sizeof(*g), GFP_KERNEL);
	if (!g)
		return -ENOMEM;
	g->client = client;
	g->full_uah = 1230000;
	g->num = 1580;
	g->den = 625;
	of_property_read_u32(dev->of_node, "charge-full-design-microamp-hours", &g->full_uah);
	of_property_read_u32(dev->of_node, "starnet,sense-num", &g->num);
	of_property_read_u32(dev->of_node, "starnet,sense-den", &g->den);
	if (!g->num || !g->den || g->full_uah < 1000)
		return dev_err_probe(dev, -EINVAL, "bad scaling in the device tree\n");

	r = ds_read(g, &mv, &ma, &mah);
	if (r)
		return dev_err_probe(dev, r, "no gauge answered\n");
	dev_info(dev, "battery %d mV, %d mA, %d mAh, %d%%\n", mv, ma, mah, ds_capacity(g, mah));

	cfg.drv_data = g;
	cfg.fwnode = dev_fwnode(dev);
	g->psy = devm_power_supply_register(dev, &ds_desc, &cfg);
	return PTR_ERR_OR_ZERO(g->psy);
}

static const struct of_device_id ds_of_match[] = {
	{ .compatible = "starnet,ds2746" },
	{ }
};
MODULE_DEVICE_TABLE(of, ds_of_match);

static struct i2c_driver ds_driver = {
	.driver = {
		.name = "starnet-ds2746",
		.of_match_table = ds_of_match,
	},
	.probe = ds_probe,
};
module_i2c_driver(ds_driver);

MODULE_DESCRIPTION("DS2746 battery gauge on HTC QSD8250 phones");
MODULE_LICENSE("GPL");
