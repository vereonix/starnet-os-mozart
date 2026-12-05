// SPDX-License-Identifier: GPL-2.0-only
/*
 * The HTC 7 Mozart's battery, read from the radio side over HTC's DEX link, for Starnet OS (4 Dec 2026).
 *
 * The Mozart has no battery gauge chip the system can read (the HD2's DS2746 is not there): its radio processor
 * measures the battery with its own ADC and hands the readings over on request. Windows' way, read from the Orange
 * UK 1.30 ROM, is HTC's old "DEX" link, the one its Windows Mobile phones had:
 *
 *   the link         a block in the memory both processors share, at 0x001EFE00 (OEM_Misc.dll, 0xedd836bc, uses
 *                    0x8E9EFE00, and Windows' kernel maps 0x8E900000 to 0x00100000): the command word at +0x00,
 *                    the answer's status at +0x04 (bit 0x200 failed), a serial number at +0x08 that we raise, its
 *                    copy at +0x0C that the radio side sets when it has answered, a word of data each way at +0x20
 *                    and +0x24. Then a 1 written to 0xAC100410 rings the radio side (its interrupt 4)
 *   the readings     command 0x8A (OEM_Misc.dll, 0xedd824ec, for battery.dll's IOCTL_DEX_GET_BATT_ALL); five 16 bit
 *                    ADC values land at +0x10: the battery's ID, its temperature, its voltage, its current, one more
 *   their scaling    battery.dll, 0xedcb91c0 on: millivolts = raw * 1340 / VREF, VREF the word at 0x001EF2E0 (1250
 *                    if it is not sane); milliamps = (raw - 2816) * 1.0254, more than none going in; the temperature
 *                    by the thermistor's own curve (B 4360, raw / (4096 - raw) its resistance against 25 C). A
 *                    voltage outside 2554 to 4012 raw is thrown away, as battery.dll does
 *   how full         battery.dll's own table of volts for each tenth (its data at 0xedcbe0d8: 4055 mV full, 3581 mV
 *                    one tenth). Ours: the straight lines between its points, nothing at 3400 mV, and the voltage
 *                    put right for the current flowing by a guessed 0.15 ohm. Windows counts the charge in and out
 *                    as well, which this does not, so the figure here moves a little as the load does
 *
 * Whether it is charging comes from the charger's own driver (tps65200-charger.c) when there is one, the current
 * when not.
 *
 * Not proved on the phone: any of it, and above all that the radio side still answers DEX once Windows is not
 * there to start its drivers. If it does not, there is no battery figure, and the charger still charges.
 * Tested against a stand-in for the radio side in qemu-hd2.
 */
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>

#define DEX_COMMAND		0x00
#define DEX_STATUS		0x04
#define DEX_SERIAL		0x08
#define DEX_SERIAL_CHECK	0x0c
#define DEX_BATT		0x10
#define DEX_DATA		0x20
#define DEX_DATA_RESULT		0x24
#define DEX_FAILED		0x200
#define DEX_GET_BATTERY_DATA	0x8a

#define FRESH_MS	2000		/* a reading is good for this long */
#define SULK_MS		30000		/* after no answer, do not ask again for this long */

struct dexbatt {
	struct device *dev;
	void __iomem *dex, *vref, *ring;
	struct mutex lock;
	struct power_supply *psy;
	u32 full_uah, ir_mohm;
	bool have;
	int err;
	unsigned long at, sulk_until;
	u16 raw[5];
	u32 vrefv;
	int mv, ma, tenths;
	unsigned int asked, answered;
};

static int dex_cmd(struct dexbatt *b, u32 cmd)
{
	u32 serial, status;
	int i;

	/* the radio side must have answered the last command before it is given another */
	for (i = 0; readl(b->dex + DEX_SERIAL) != readl(b->dex + DEX_SERIAL_CHECK); i++) {
		if (i >= 100)
			return -EBUSY;
		usleep_range(1000, 2000);
	}
	serial = readl(b->dex + DEX_SERIAL) + 1;
	writel(cmd, b->dex + DEX_COMMAND);
	writel(0, b->dex + DEX_DATA);
	writel(serial, b->dex + DEX_SERIAL);
	wmb();
	writel(1, b->ring);
	for (i = 0; readl(b->dex + DEX_SERIAL_CHECK) != serial; i++) {
		if (i >= 300)
			return -ETIMEDOUT;
		usleep_range(1000, 2000);
	}
	status = readl(b->dex + DEX_STATUS);
	writel(0, b->dex + DEX_STATUS);			/* as Windows leaves them */
	writel(0, b->dex + DEX_DATA_RESULT);
	return status & DEX_FAILED ? -EIO : 0;
}

/* the thermistor: raw ADC against tenths of a degree, from battery.dll's formula (B 4360, 25 C in the middle) */
static const struct { u16 raw; s16 tenths; } ntc[] = {
	{ 3813, -200 }, { 3711, -150 }, { 3584, -100 }, { 3428, -50 }, { 3245, 0 }, { 3035, 50 }, { 2804, 100 },
	{ 2557, 150 }, { 2302, 200 }, { 2048, 250 }, { 1802, 300 }, { 1571, 350 }, { 1359, 400 }, { 1168, 450 },
	{ 999, 500 }, { 852, 550 }, { 725, 600 }, { 617, 650 }, { 525, 700 },
};

static int dex_tenths(int raw)
{
	int i;

	if (raw >= ntc[0].raw)
		return ntc[0].tenths;
	for (i = 1; i < ARRAY_SIZE(ntc); i++)
		if (raw >= ntc[i].raw)
			return ntc[i].tenths - (raw - ntc[i].raw) * 50 / (ntc[i - 1].raw - ntc[i].raw);
	return ntc[ARRAY_SIZE(ntc) - 1].tenths;
}

/* millivolts for 100 % down to 0 % in tenths: the first ten are battery.dll's, the last is ours */
static const u16 curve[11] = { 4055, 3974, 3907, 3845, 3795, 3764, 3743, 3719, 3675, 3581, 3400 };

static int dex_capacity(struct dexbatt *b)
{
	int mv = b->mv - DIV_ROUND_CLOSEST(b->ma * (int)b->ir_mohm, 1000), i;	/* what it would read with nothing flowing */

	if (mv >= curve[0])
		return 100;
	for (i = 1; i <= 10; i++)
		if (mv >= curve[i])
			return (10 - i) * 10 + DIV_ROUND_CLOSEST((mv - curve[i]) * 10, curve[i - 1] - curve[i]);
	return 0;
}

/* called with the lock held; 0 when b's readings are fresh */
static int dex_read(struct dexbatt *b)
{
	int r, tries;

	if (b->have && time_before(jiffies, b->at + msecs_to_jiffies(FRESH_MS)))
		return 0;
	if (b->err && time_before(jiffies, b->sulk_until))
		return b->err;
	for (tries = 0; tries < 2; tries++) {
		b->asked++;
		r = dex_cmd(b, DEX_GET_BATTERY_DATA);
		if (r)
			break;
		memcpy_fromio(b->raw, b->dex + DEX_BATT, sizeof(b->raw));
		if (b->raw[2] >= 2554 && b->raw[2] <= 4012 && b->raw[1] <= 4096 && b->raw[3] <= 4096)
			break;
		r = -ERANGE;				/* battery.dll asks again when a reading is not sane */
	}
	if (r) {
		if (!b->err || b->err != r)
			dev_warn(b->dev, "no battery reading from the radio side (%d)%s\n", r,
				 r == -ERANGE ? ": its values are not sane" : r == -EIO ? ": it refused" : ": it did not answer");
		b->err = r;
		b->have = false;
		b->sulk_until = jiffies + msecs_to_jiffies(SULK_MS);
		return r;
	}
	b->answered++;
	b->vrefv = readl(b->vref);
	if (b->vrefv < 1000 || b->vrefv > 1500)
		b->vrefv = 1250;
	b->mv = DIV_ROUND_CLOSEST(b->raw[2] * 1340, b->vrefv);
	b->ma = DIV_ROUND_CLOSEST(((int)b->raw[3] - 2816) * 10254, 10000);
	b->tenths = dex_tenths(b->raw[1]);
	b->err = 0;
	b->have = true;
	b->at = jiffies;
	return 0;
}

static int dex_charger_status(void)
{
	struct power_supply *c = power_supply_get_by_name("tps65200");
	union power_supply_propval v;
	int st = POWER_SUPPLY_STATUS_UNKNOWN;

	if (!c)
		return st;
	if (!power_supply_get_property(c, POWER_SUPPLY_PROP_STATUS, &v))
		st = v.intval;
	power_supply_put(c);
	return st;
}

static int dex_get(struct power_supply *psy, enum power_supply_property p, union power_supply_propval *val)
{
	struct dexbatt *b = power_supply_get_drvdata(psy);
	int r, mv, ma, tenths, pct, st;

	if (p == POWER_SUPPLY_PROP_TECHNOLOGY) {
		val->intval = POWER_SUPPLY_TECHNOLOGY_LION;
		return 0;
	}
	if (p == POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN) {
		val->intval = b->full_uah;
		return 0;
	}
	mutex_lock(&b->lock);
	r = dex_read(b);
	mv = b->mv; ma = b->ma; tenths = b->tenths;
	pct = r ? -1 : dex_capacity(b);
	mutex_unlock(&b->lock);

	if (p == POWER_SUPPLY_PROP_PRESENT) {
		val->intval = !r;
		return 0;
	}
	if (p == POWER_SUPPLY_PROP_STATUS) {
		/* the charger knows best; with none (or none answering), the current says */
		st = dex_charger_status();
		if (st == POWER_SUPPLY_STATUS_UNKNOWN && !r)
			st = ma > 20 ? POWER_SUPPLY_STATUS_CHARGING : ma < -20 ? POWER_SUPPLY_STATUS_DISCHARGING :
			     pct >= 95 ? POWER_SUPPLY_STATUS_FULL : POWER_SUPPLY_STATUS_NOT_CHARGING;
		val->intval = st;
		return 0;
	}
	if (r)
		return r == -ERANGE ? -ENODATA : r;
	switch (p) {
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = mv * 1000;
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = ma * 1000;
		break;
	case POWER_SUPPLY_PROP_TEMP:
		val->intval = tenths;
		break;
	case POWER_SUPPLY_PROP_CAPACITY:
		val->intval = pct;
		break;
	case POWER_SUPPLY_PROP_HEALTH:
		val->intval = tenths > 550 ? POWER_SUPPLY_HEALTH_OVERHEAT : tenths < 0 ? POWER_SUPPLY_HEALTH_COLD : POWER_SUPPLY_HEALTH_GOOD;
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static const enum power_supply_property dex_props[] = {
	POWER_SUPPLY_PROP_STATUS, POWER_SUPPLY_PROP_PRESENT, POWER_SUPPLY_PROP_TECHNOLOGY, POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_VOLTAGE_NOW, POWER_SUPPLY_PROP_CURRENT_NOW, POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN, POWER_SUPPLY_PROP_CAPACITY,
};

static const struct power_supply_desc dex_desc = {
	.name = "battery",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = dex_props,
	.num_properties = ARRAY_SIZE(dex_props),
	.get_property = dex_get,
};

/* for the first start on the phone: what the radio side really sent, to check the scaling by */
static ssize_t raw_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct dexbatt *b = dev_get_drvdata(dev);
	int r;
	ssize_t n;

	mutex_lock(&b->lock);
	r = dex_read(b);
	n = sysfs_emit(buf, "result %d  id %u temp %u volt %u current %u fifth %u  vref %u  serial %u check %u  asked %u answered %u\n",
		       r, b->raw[0], b->raw[1], b->raw[2], b->raw[3], b->raw[4], readl(b->vref),
		       readl(b->dex + DEX_SERIAL), readl(b->dex + DEX_SERIAL_CHECK), b->asked, b->answered);
	mutex_unlock(&b->lock);
	return n;
}
static DEVICE_ATTR_RO(raw);

static struct attribute *dex_attrs[] = { &dev_attr_raw.attr, NULL };
ATTRIBUTE_GROUPS(dex);

static int dex_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct power_supply_config cfg = { };
	struct dexbatt *b;
	int r;

	b = devm_kzalloc(dev, sizeof(*b), GFP_KERNEL);
	if (!b)
		return -ENOMEM;
	b->dev = dev;
	mutex_init(&b->lock);
	/* mapped, not claimed: the shared memory is also the proc_comm driver's, and the ring is beside the timer.
	 * Never unmapped: the driver is built in and stays */
	b->dex = of_iomap(dev->of_node, 0);
	b->vref = of_iomap(dev->of_node, 1);
	b->ring = of_iomap(dev->of_node, 2);
	if (!b->dex || !b->vref || !b->ring)
		return dev_err_probe(dev, -ENOMEM, "the link's three addresses are not in the device tree\n");
	b->full_uah = 1300000;
	b->ir_mohm = 150;
	of_property_read_u32(dev->of_node, "charge-full-design-microamp-hours", &b->full_uah);
	of_property_read_u32(dev->of_node, "starnet,internal-resistance-milliohm", &b->ir_mohm);
	platform_set_drvdata(pdev, b);

	mutex_lock(&b->lock);
	r = dex_read(b);
	if (!r)
		dev_info(dev, "battery over DEX: %d mV, %d mA, %d.%d C, %d%% (raw id %u temp %u volt %u current %u, vref %u)\n",
			 b->mv, b->ma, b->tenths / 10, abs(b->tenths % 10), dex_capacity(b),
			 b->raw[0], b->raw[1], b->raw[2], b->raw[3], b->vrefv);
	else
		dev_warn(dev, "battery over DEX: the radio side gave no reading (%d); serial %u, check %u\n", r,
			 readl(b->dex + DEX_SERIAL), readl(b->dex + DEX_SERIAL_CHECK));
	mutex_unlock(&b->lock);

	cfg.drv_data = b;
	cfg.fwnode = dev_fwnode(dev);
	b->psy = devm_power_supply_register(dev, &dex_desc, &cfg);
	return PTR_ERR_OR_ZERO(b->psy);
}

static const struct of_device_id dex_of_match[] = {
	{ .compatible = "starnet,htc-dex-battery" },
	{ }
};
MODULE_DEVICE_TABLE(of, dex_of_match);

static struct platform_driver dex_driver = {
	.driver = {
		.name = "starnet-dex-battery",
		.of_match_table = dex_of_match,
		.dev_groups = dex_groups,
	},
	.probe = dex_probe,
};
module_platform_driver(dex_driver);

MODULE_DESCRIPTION("The HTC 7 Mozart's battery, read from its radio side over HTC's DEX link");
MODULE_LICENSE("GPL");
