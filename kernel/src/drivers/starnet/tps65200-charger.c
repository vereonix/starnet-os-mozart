// SPDX-License-Identifier: GPL-2.0-only
/*
 * The HTC 7 Mozart's battery charger, a Texas Instruments TPS65200 on the phone's I2C bus, for Starnet OS (4 Dec 2026).
 *
 * Under this kernel nothing else charges the battery: Windows' own battery driver (battery.dll in the Mozart's ROM)
 * switches the charger on and sets its current by writing this chip's registers, so Linux must do the same. Every
 * number here is from that driver, read from the Orange UK 1.30 ROM, and agrees with TI's datasheet (SLVSA48A):
 *
 *   the chip             battery.dll names it (BAHW_TSP65200_Workaround) and talks to I2C device 0xD4, which is 0x6A
 *   setting it up        InitBatteryHWInterface, 0xedcb8ba8: 0x04 (CONFIG_D) 0x50 first of all (the most the charger
 *                        may ever give: 1050 mA, 4.20 V; the chip locks it at the next write), 0x0F 0x01 (HTC's own,
 *                        not in the datasheet), CONTROL bit 5 on (the current monitor the radio side's ADC reads the
 *                        charge current from), 0x01 (CONFIG_A) 0x29 (1050 mA charge, 100 mA to finish), and the
 *                        interrupt masks 0x0B to 0x0D BF FF FF
 *   charging on and off  OnOffCharger, 0xedcbb99c: CONTROL's two lowest bits 10 for on, 00 for off (and CONFIG_A's
 *                        bit 7 cleared when switching off)
 *   how much current     SetChargingCurrent, 0xedcbbc44: CONFIG_B's top two bits, 00 100 mA, 01 500 mA (a USB port),
 *                        10 975 mA (a wall charger); CONFIG_C 0x83 (hold the input above 4.44 V)
 *   how full             0xedcbbb14: CONFIG_B's low six bits 0x23, 4.20 V, up to 48 C; 0x1C, 4.06 V, above
 *
 * Two things here are ours and not Windows' way, both from the datasheet: the chip ends the charge by itself when
 * the current has fallen to 100 mA (CONFIG_C's TERM_EN) and starts again by itself when the battery has dropped
 * (CONTROL's lowest bits 11, not 10), where Windows worked both out from its own battery sums. So a charge ends
 * even if this kernel cannot read the battery.
 *
 * What keeps it safe: the chip stops charging by itself 32 minutes after the last I2C word from us (its own
 * watchdog), so a kernel that has hung does not charge; we look every 30 s; above 55 C or below 0 C we switch it
 * off (Windows has such a limit; its numbers were not read, these are ours); with no temperature known we fill to
 * 4.06 V only; and after 8 hours of charging without a stop we rest it for half an hour (Windows stops at 8 hours).
 *
 * The chip has no bit that says a cable is in. We ask it to charge; with no cable it says "bad adaptor" and goes
 * back to off, and we ask again. So since 11 Dec a quick look asks every half second, and a cable put in or pulled
 * out is noticed within about a second; temperature, limits and faults are still looked at every 30 s.
 *
 * Not proved on the phone: any of it. Tested against a stand-in for the chip in qemu-hd2.
 */
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/power_supply.h>
#include <linux/workqueue.h>

#define R_CONTROL	0x00
#define R_CONFIG_A	0x01
#define R_CONFIG_B	0x02
#define R_CONFIG_C	0x03
#define R_CONFIG_D	0x04
#define R_STATUS_A	0x06
#define R_INT1		0x08
#define R_INT2		0x09
#define R_INT3		0x0a
#define R_MASK1		0x0b
#define R_CHIPID	0x0e
#define R_HTC_0F	0x0f

#define CONTROL_SMON	0x20		/* the current monitor */
#define CONTROL_CH_EN	0x03		/* 00 off, 10 charge, 11 charge and start again by itself */
#define CONFIG_A_LMTSEL	0x80		/* the limit in CONFIG_B rules, whatever the chip thinks the cable is */
#define CONFIG_C_ROM	0x83		/* as battery.dll writes it */
#define CONFIG_C_TERM	0x10		/* ours: end the charge at the finishing current */
#define VOREG_4V20	0x23
#define VOREG_4V06	0x1c
#define INT1_TSD	0x80
#define INT1_VBUSOVP	0x40
#define INT2_BATOVP	0x20
#define INT2_TIMEOUT	0x04
#define INT2_FAULTS	0xa4		/* reverse current, battery over voltage, watchdog; not 0x40, "bad adaptor" */

#define LOOK_MS		30000		/* the full look: temperature, limits, faults */
#define CABLE_MS	500		/* the quick look for a cable put in or pulled out (Vereonix, 11 Dec: "near instant") */
#define SETTLE_MS	300		/* the chip takes a moment to judge a cable */
#define LONGEST_CHARGE	(8 * 3600 * HZ)
#define REST		(30 * 60 * HZ)
#define TOO_HOT		550		/* tenths of a degree */
#define TOO_COLD	0
#define WARM		480		/* above this Windows fills to 4.06 V only */

struct tps {
	struct i2c_client *client;
	struct power_supply *psy;
	struct delayed_work work;
	struct mutex lock;
	u32 limit_ua;			/* 100000, 500000 or 975000 */
	int status;			/* POWER_SUPPLY_STATUS_* */
	int health;
	bool online;
	u32 voreg_uv, said_uv;
	unsigned long charging_since, rest_until, next_look;
	bool was_charging, resting;
	u8 seen1, seen2, seen3;
};

static int tps_read(struct tps *t, u8 reg)
{
	return i2c_smbus_read_byte_data(t->client, reg);
}

static int tps_write(struct tps *t, u8 reg, u8 v)
{
	return i2c_smbus_write_byte_data(t->client, reg, v);
}

/* tenths of a degree from the battery's own driver (the radio side's ADC); false when it has none */
static bool tps_battery_temp(int *tenths)
{
	struct power_supply *b = power_supply_get_by_name("battery");
	union power_supply_propval v;
	bool ok;

	if (!b)
		return false;
	ok = !power_supply_get_property(b, POWER_SUPPLY_PROP_TEMP, &v);
	power_supply_put(b);
	if (ok)
		*tenths = v.intval;
	return ok;
}

static void tps_look(struct tps *t)
{
	struct device *dev = &t->client->dev;
	int control, a, b, i1, i2, i3, st, tenths = 0, want, was = t->status;
	bool temp = tps_battery_temp(&tenths), cold_or_hot = temp && (tenths > TOO_HOT || tenths < TOO_COLD);
	u8 voreg = temp && tenths <= WARM ? VOREG_4V20 : VOREG_4V06, iin, wantb;

	mutex_lock(&t->lock);
	control = tps_read(t, R_CONTROL);		/* any word to the chip also keeps its 32 minute watchdog fed */
	a = tps_read(t, R_CONFIG_A);
	b = tps_read(t, R_CONFIG_B);
	i1 = tps_read(t, R_INT1);			/* reading these clears what they hold */
	i2 = tps_read(t, R_INT2);
	i3 = tps_read(t, R_INT3);
	if (control < 0 || a < 0 || b < 0 || i1 < 0 || i2 < 0 || i3 < 0) {
		t->status = POWER_SUPPLY_STATUS_UNKNOWN;
		t->online = false;
		mutex_unlock(&t->lock);
		dev_warn_ratelimited(dev, "the charger chip did not answer\n");
		return;
	}
	/* "bad adaptor" is what the chip says whenever it is asked to charge with no cable in: not a fault to report */
	i1 &= INT1_TSD | INT1_VBUSOVP;
	i2 &= INT2_FAULTS;
	if ((i1 || i2 || i3) && (i1 != t->seen1 || i2 != t->seen2 || i3 != t->seen3))
		dev_warn(dev, "charger faults: INT1 0x%02x INT2 0x%02x INT3 0x%02x%s%s%s%s\n", i1, i2, i3,
			 i1 & INT1_TSD ? ", the chip too hot" : "", i1 & INT1_VBUSOVP ? ", too many volts on the cable" : "",
			 i2 & INT2_BATOVP ? ", too many volts on the battery" : "", i2 & INT2_TIMEOUT ? ", its watchdog ran out" : "");
	t->seen1 = i1; t->seen2 = i2; t->seen3 = i3;

	if (t->resting && time_after(jiffies, t->rest_until))
		t->resting = false;
	want = !cold_or_hot && !t->resting;

	/* how full and how much current: CONFIG_B, and CONFIG_A's top bit for the 100 mA way, as battery.dll */
	iin = t->limit_ua <= 100000 ? 0 : t->limit_ua <= 500000 ? 1 : 2;
	wantb = iin << 6 | voreg;
	if (b != wantb)
		tps_write(t, R_CONFIG_B, wantb);
	if (!!(a & CONFIG_A_LMTSEL) != (iin == 0))
		tps_write(t, R_CONFIG_A, iin == 0 ? a | CONFIG_A_LMTSEL : a & ~CONFIG_A_LMTSEL);
	t->voreg_uv = 3500000 + voreg * 20000;

	if (want && (control & CONTROL_CH_EN) != CONTROL_CH_EN) {
		tps_write(t, R_CONTROL, control | CONTROL_CH_EN | CONTROL_SMON);
		msleep(SETTLE_MS);
	} else if (!want && (control & CONTROL_CH_EN)) {
		tps_write(t, R_CONTROL, control & ~CONTROL_CH_EN);
		tps_write(t, R_CONFIG_A, tps_read(t, R_CONFIG_A) & ~CONFIG_A_LMTSEL);
	}
	st = tps_read(t, R_STATUS_A);
	st = st < 0 ? 0 : (st >> 2) & 7;		/* 0 off, 1 charging, 2 done, 4 the gentle start of a charge */

	if (st == 1 || st == 4) {
		t->status = POWER_SUPPLY_STATUS_CHARGING;
		t->online = true;
	} else if (st == 2) {
		t->status = POWER_SUPPLY_STATUS_FULL;
		t->online = true;
	} else if (!want && t->online) {
		t->status = POWER_SUPPLY_STATUS_NOT_CHARGING;	/* a cable was in when we stopped it; we cannot see it go */
	} else {
		t->status = POWER_SUPPLY_STATUS_DISCHARGING;
		t->online = false;
	}
	t->health = (i1 & INT1_TSD) || (temp && tenths > TOO_HOT) ? POWER_SUPPLY_HEALTH_OVERHEAT :
		    temp && tenths < TOO_COLD ? POWER_SUPPLY_HEALTH_COLD :
		    (i1 & INT1_VBUSOVP) || (i2 & INT2_BATOVP) ? POWER_SUPPLY_HEALTH_OVERVOLTAGE : POWER_SUPPLY_HEALTH_GOOD;

	/* Windows stops a charge that has run 8 hours; we rest it half an hour, then let it go on */
	if (t->status == POWER_SUPPLY_STATUS_CHARGING) {
		if (!t->was_charging)
			t->charging_since = jiffies;
		else if (time_after(jiffies, t->charging_since + LONGEST_CHARGE)) {
			t->resting = true;
			t->rest_until = jiffies + REST;
			dev_info(dev, "charging for 8 hours: resting the charger half an hour\n");
		}
	}
	t->was_charging = t->status == POWER_SUPPLY_STATUS_CHARGING;
	mutex_unlock(&t->lock);

	/* said when what it is doing changes, and when how full it will fill does (the temperature came, or went) */
	if (t->status != was || t->voreg_uv != t->said_uv) {
		static const char * const say[] = { "unknown", "charging", "no cable", "cable in, not charging", "full" };

		t->said_uv = t->voreg_uv;
		if (temp)
			dev_info(dev, "charger: %s (limit %u mA, to %u mV, battery %d.%d C)\n", say[t->status],
				 t->limit_ua / 1000, t->voreg_uv / 1000, tenths / 10, abs(tenths % 10));
		else
			dev_info(dev, "charger: %s (limit %u mA, to %u mV, battery temperature not known)\n", say[t->status],
				 t->limit_ua / 1000, t->voreg_uv / 1000);
		if (t->psy && t->status != was)
			power_supply_changed(t->psy);
	}
}

/*
 * Has a cable gone in or out since the last full look? The chip alone is asked (a read or two, and with no cable the
 * same asking to charge as the full look does): nothing of the battery's, so the radio side is left in peace.
 * Not while we hold the charger off (too hot or cold, resting): the full look has that.
 */
static bool tps_cable_moved(struct tps *t)
{
	int control, st = -1;
	bool moved = false;

	mutex_lock(&t->lock);
	if (t->status == POWER_SUPPLY_STATUS_NOT_CHARGING || t->status == POWER_SUPPLY_STATUS_UNKNOWN)
		goto out;
	control = tps_read(t, R_CONTROL);
	if (control < 0)
		goto out;
	if (!t->online) {
		if (tps_write(t, R_CONTROL, control | CONTROL_CH_EN | CONTROL_SMON))
			goto out;
		msleep(SETTLE_MS);
		st = tps_read(t, R_STATUS_A);
	} else {
		st = tps_read(t, R_STATUS_A);
	}
	if (st < 0)
		goto out;
	st = (st >> 2) & 7;
	/* charging or full means a cable; with none the chip says neither, and has switched CH_EN off */
	moved = t->online ? (st == 0 || (control & CONTROL_CH_EN) != CONTROL_CH_EN) : st != 0;
out:
	mutex_unlock(&t->lock);
	return moved;
}

static void tps_work(struct work_struct *w)
{
	struct tps *t = container_of(to_delayed_work(w), struct tps, work);

	if (time_after_eq(jiffies, t->next_look) || tps_cable_moved(t)) {
		tps_look(t);
		t->next_look = jiffies + msecs_to_jiffies(LOOK_MS);
	}
	schedule_delayed_work(&t->work, msecs_to_jiffies(CABLE_MS));
}

static int tps_get(struct power_supply *psy, enum power_supply_property p, union power_supply_propval *val)
{
	struct tps *t = power_supply_get_drvdata(psy);

	switch (p) {
	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = t->online;
		break;
	case POWER_SUPPLY_PROP_STATUS:
		val->intval = t->status;
		break;
	case POWER_SUPPLY_PROP_HEALTH:
		val->intval = t->health;
		break;
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		val->intval = t->limit_ua;
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		val->intval = t->voreg_uv;
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

/* the most the cable may be asked for: 100000, 500000 (a USB port, as it starts) or 975000 (a wall charger).
 * Nothing here can tell a wall charger from a PC, so it is for the one holding the phone to say */
static int tps_set(struct power_supply *psy, enum power_supply_property p, const union power_supply_propval *val)
{
	struct tps *t = power_supply_get_drvdata(psy);

	if (p != POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT)
		return -EINVAL;
	t->limit_ua = val->intval <= 100000 ? 100000 : val->intval <= 500000 ? 500000 : 975000;
	t->next_look = jiffies;
	mod_delayed_work(system_wq, &t->work, 0);
	return 0;
}

static int tps_writeable(struct power_supply *psy, enum power_supply_property p)
{
	return p == POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT;
}

static const enum power_supply_property tps_props[] = {
	POWER_SUPPLY_PROP_ONLINE, POWER_SUPPLY_PROP_STATUS, POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT, POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE,
};

static const struct power_supply_desc tps_desc = {
	.name = "tps65200",
	.type = POWER_SUPPLY_TYPE_USB,
	.properties = tps_props,
	.num_properties = ARRAY_SIZE(tps_props),
	.get_property = tps_get,
	.set_property = tps_set,
	.property_is_writeable = tps_writeable,
};

static void tps_stop(void *data)
{
	struct tps *t = data;

	cancel_delayed_work_sync(&t->work);
}

static int tps_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct power_supply_config cfg = { };
	struct tps *t;
	int id, control, r;

	t = devm_kzalloc(dev, sizeof(*t), GFP_KERNEL);
	if (!t)
		return -ENOMEM;
	t->client = client;
	mutex_init(&t->lock);
	t->limit_ua = 500000;
	of_property_read_u32(dev->of_node, "starnet,input-current-limit-microamp", &t->limit_ua);
	t->status = POWER_SUPPLY_STATUS_UNKNOWN;
	t->health = POWER_SUPPLY_HEALTH_GOOD;

	id = tps_read(t, R_CHIPID);
	if (id < 0)
		return dev_err_probe(dev, id, "no charger chip answered\n");

	/* as battery.dll sets it up, in its order: CONFIG_D must be the first register written */
	r = tps_write(t, R_CONFIG_D, 0x50);
	r = r ?: tps_write(t, R_HTC_0F, 0x01);
	control = tps_read(t, R_CONTROL);
	if (control < 0)
		r = r ?: control;
	r = r ?: tps_write(t, R_CONTROL, control | CONTROL_SMON);
	r = r ?: tps_write(t, R_CONFIG_A, 0x29);
	r = r ?: tps_write(t, R_MASK1, 0xbf);
	r = r ?: tps_write(t, R_MASK1 + 1, 0xff);
	r = r ?: tps_write(t, R_MASK1 + 2, 0xff);
	r = r ?: tps_write(t, R_CONFIG_C, CONFIG_C_ROM | CONFIG_C_TERM);
	if (r)
		return dev_err_probe(dev, r, "the charger chip would not be set up\n");
	dev_info(dev, "charger chip TPS65200, id 0x%02x, CONTROL was 0x%02x; cable limit %u mA\n", id, control, t->limit_ua / 1000);

	cfg.drv_data = t;
	cfg.fwnode = dev_fwnode(dev);
	t->psy = devm_power_supply_register(dev, &tps_desc, &cfg);
	if (IS_ERR(t->psy))
		return PTR_ERR(t->psy);

	INIT_DELAYED_WORK(&t->work, tps_work);
	r = devm_add_action_or_reset(dev, tps_stop, t);
	if (r)
		return r;
	/* the first look a second on, so the battery's own driver is there to say how warm it is */
	t->next_look = jiffies;
	schedule_delayed_work(&t->work, HZ);
	return 0;
}

static const struct of_device_id tps_of_match[] = {
	{ .compatible = "starnet,tps65200" },
	{ }
};
MODULE_DEVICE_TABLE(of, tps_of_match);

static struct i2c_driver tps_driver = {
	.driver = {
		.name = "starnet-tps65200",
		.of_match_table = tps_of_match,
	},
	.probe = tps_probe,
};
module_i2c_driver(tps_driver);

MODULE_DESCRIPTION("TPS65200 battery charger on the HTC 7 Mozart");
MODULE_LICENSE("GPL");
