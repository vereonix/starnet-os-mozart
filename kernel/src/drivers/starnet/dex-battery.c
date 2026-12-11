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
 *                    put right for the current flowing by the battery's own resistance (the tree's, in milliohm)
 *   the figure shown  (11 Dec) the volts alone are not a figure: the curve is so flat in its middle (2 mV a percent)
 *                    and the cell moves so much with the current that the phone read 25 %, 56 % as the cable went in
 *                    and 68, 60, 44, 30 % in the seconds after it came out, and once 1 % (Vereonix's film). Windows counts
 *                    the charge in and out as well; this cannot yet. So: a reading every 5 s, the middle one of the
 *                    last minute's, none kept across the cable going in or out, and the figure moved by 1 % in 20 s
 *                    at most, only up while charging and only down while not. It starts again freely in the first
 *                    minute after the start, is 100 when the charger says full, and drops at once under 3.45 V
 *
 * Whether it is charging comes from the charger's own driver (tps65200-charger.c) when there is one, the current
 * when not.
 *
 * Not proved on the phone: any of it, and above all that the radio side still answers DEX once Windows is not
 * there to start its drivers. If it does not, there is no battery figure, and the charger still charges.
 * Tested against a stand-in for the radio side in qemu-hd2. (5 Dec, the first start: it reads, 4005 mV, 98%.)
 *
 * 8 Dec: the phone switched off and restarted as Windows does, since this driver holds the DEX link (Vereonix: "holding
 * the power (screen lock button) for 10 seconds should turn the device off completely, as currently I keep having to
 * remove the battery every time"). Until then Linux's switch off was the Leo kernel's msm-poweroff-proc_comm.c:
 * proc_comm's PCOM_POWER_DOWN, then a loop for ever, and its restart PCOM_RESET_CHIP the same; the Mozart's radio
 * side has said no to most of what proc_comm asks, so either could leave the phone hung, screen and all.
 *
 *   switch off   OEM_Misc.dll's DEX_IOControl, ioctl 0x90000094 (0xedd82474 on): "Enter SYSTEM POWER OFF",
 *                "PMIC- Shutdown device++.", then DEX command 0x14 with no data, sent as 0x8A is (0xedd83244, the
 *                command byte with bit 8 clear). Then, if the phone is still on: proc_comm's PCOM_POWER_DOWN, then
 *                PS_HOLD (below), which on Windows restarts it: something, rather than a phone hung for ever
 *   restart      nk.exe's SoftReset (0x80516b64): 350 ms, then for ever: pin 25's owner bit (9) set in 0xA8F00504,
 *                the pin set up as a plain GPIO (its number to PAGE 0xA8F00410, 0 to CONFIG 0xA8F00414) and driven
 *                low (bit 9 cleared at 0xA9100C00, set at 0xA9100C08: out, then output enable), through its pin
 *                helper 0x8051581c. Pin 25 is PS_HOLD, the line that keeps the power chip on; the HD2's Android
 *                restarts the same way (htcleo_reset). Windows' crash path tells the radio side first (DEX 0x22,
 *                "DEX restart ARM9"), its ordinary restart does not
 *
 * Both are taken only with `starnet,ps-hold-pin` in the node (the Mozart's tree: 25), and run ahead of the Leo
 * kernel's (priority SYS_OFF_PRIO_HIGH). Interrupts are off by then, so the link is asked here without sleeping.
 *
 * 9 Dec: NOT the motor. A motor over DEX (command 0x17 with a value, 0x18 off, from OEM_Misc.dll's "Turn on Vibrator
 * Motor(%d)") was tried and RESTARTED THE PHONE a few seconds after Starnet OS started (SOS 5.0), so it is gone. The
 * Mozart's real motor is GPIO 112, driven by AllLEDMgr.dll through the GIO1: driver (handset-power.md), in the tree.
 */
#include <linux/delay.h>
#include <linux/devm-helpers.h>
#include <linux/io.h>
#include <linux/jiffies.h>
#include <linux/mach-msm/msm-proc_comm.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/reboot.h>

#define DEX_COMMAND		0x00
#define DEX_STATUS		0x04
#define DEX_SERIAL		0x08
#define DEX_SERIAL_CHECK	0x0c
#define DEX_BATT		0x10
#define DEX_DATA		0x20
#define DEX_DATA_RESULT		0x24
#define DEX_FAILED		0x200
#define DEX_GET_BATTERY_DATA	0x8a
#define DEX_PMIC_SHUTDOWN	0x14		/* Windows' "SYSTEM POWER OFF" */

/* PS_HOLD's registers, for pins 16 to 42 (the second pin setup block and the second GPIO block), from the ROM */
#define TLMM2_BASE		0xa8f00000
#define TLMM2_PAGE		0x410
#define TLMM2_CONFIG		0x414
#define TLMM2_OWNER		0x504		/* a set bit: the pin is this side's */
#define GPIO2_BASE		0xa9100c00
#define GPIO2_OUT		0x00
#define GPIO2_OE		0x08

#define FRESH_MS	2000		/* a reading is good for this long */
#define SULK_MS		30000		/* after no answer, do not ask again for this long */
#define SAMPLE_MS	5000		/* the figure shown: a reading this often */
#define SAMPLES		12		/* and the middle one of this many */
#define SETTLE_SAMPLES	4		/* after the cable goes in or out, this many before the figure moves */
#define STEP_MS		20000		/* 1 % at most this often */
#define STARTING_MS	60000		/* after the start, the figure follows the readings freely */
#define EMPTY_MV	3450		/* under this at rest the figure drops at once */

struct dexbatt {
	struct device *dev;
	void __iomem *dex, *vref, *ring;
	struct mutex lock;
	struct power_supply *psy;
	void __iomem *tlmm2, *gpio2;		/* for PS_HOLD, when the node names its pin */
	u32 pshold;
	u32 full_uah, ir_mohm;
	bool have;
	int err;
	unsigned long at, sulk_until;
	u16 raw[5];
	u32 vrefv;
	int mv, ma, tenths;
	unsigned int asked, answered;
	struct delayed_work work;	/* the figure shown, worked out every SAMPLE_MS */
	u16 hist[SAMPLES];		/* the last readings as at rest, mV */
	int count, next;
	int way;			/* 1 charging, 2 full, -1 not charging */
	int shown;			/* percent, -1 none yet */
	unsigned long stepped, started;
};

static int dex_cmd_data(struct dexbatt *b, u32 cmd, u32 data)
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
	writel(data, b->dex + DEX_DATA);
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

static int dex_cmd(struct dexbatt *b, u32 cmd)
{
	return dex_cmd_data(b, cmd, 0);
}

/* The same, for the switch off: interrupts are off and nothing may sleep, and a battery read cut short where its task
 * stopped may never finish, so after 100 ms the command goes in all the same. wait_ms for the answer */
static int dex_cmd_now(struct dexbatt *b, u32 cmd, int wait_ms)
{
	u32 serial;
	int i;

	for (i = 0; i < 100 && readl(b->dex + DEX_SERIAL) != readl(b->dex + DEX_SERIAL_CHECK); i++)
		mdelay(1);
	serial = readl(b->dex + DEX_SERIAL) + 1;
	writel(cmd, b->dex + DEX_COMMAND);
	writel(0, b->dex + DEX_DATA);
	writel(serial, b->dex + DEX_SERIAL);
	wmb();
	writel(1, b->ring);
	for (i = 0; readl(b->dex + DEX_SERIAL_CHECK) != serial; i++) {
		if (i >= wait_ms)
			return -ETIMEDOUT;
		mdelay(1);
	}
	return readl(b->dex + DEX_STATUS) & DEX_FAILED ? -EIO : 0;
}

/* PS_HOLD low, as nk.exe's SoftReset does it, once (it is done again and again: the radio side may take the pin back) */
static void dex_ps_hold_low(struct dexbatt *b)
{
	u32 bit = BIT(b->pshold - 16);

	writel(readl(b->tlmm2 + TLMM2_OWNER) | bit, b->tlmm2 + TLMM2_OWNER);
	writel(b->pshold, b->tlmm2 + TLMM2_PAGE);
	writel(0, b->tlmm2 + TLMM2_CONFIG);
	writel(readl(b->gpio2 + GPIO2_OUT) & ~bit, b->gpio2 + GPIO2_OUT);
	writel(readl(b->gpio2 + GPIO2_OE) | bit, b->gpio2 + GPIO2_OE);
}

static void __noreturn dex_ps_hold_forever(struct dexbatt *b)
{
	for (;;) {
		dex_ps_hold_low(b);
		mdelay(1);
	}
}

static int dex_power_off(struct sys_off_data *d)
{
	struct dexbatt *b = d->cb_data;
	int r, i;

	pr_emerg("starnet: switching off as Windows does: DEX 0x14, the power chip's shutdown\n");
	r = dex_cmd_now(b, DEX_PMIC_SHUTDOWN, 1000);
	if (!r)
		for (i = 0; i < 3000; i++)		/* it said yes: the power goes in its own time */
			mdelay(1);
	pr_emerg("starnet: still on after DEX 0x14 (%s); asking proc_comm's POWER_DOWN\n",
		 r == -EIO ? "it said no" : r ? "no answer" : "it said yes");
	r = msm_proc_comm(PCOM_POWER_DOWN, NULL, NULL);
	for (i = 0; i < 2000; i++)
		mdelay(1);
	pr_emerg("starnet: still on after POWER_DOWN (%d); pin %u (PS_HOLD) low, which on Windows restarts it\n", r, b->pshold);
	dex_ps_hold_forever(b);
}

static int dex_restart(struct sys_off_data *d)
{
	struct dexbatt *b = d->cb_data;

	pr_emerg("starnet: restarting as Windows does: pin %u (PS_HOLD) low in 350 ms\n", b->pshold);
	mdelay(350);
	dex_ps_hold_forever(b);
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

static int dex_rest_mv(struct dexbatt *b)
{
	return b->mv - DIV_ROUND_CLOSEST(b->ma * (int)b->ir_mohm, 1000);	/* what it would read with nothing flowing */
}

static int dex_percent(int mv)
{
	int i;

	if (mv >= curve[0])
		return 100;
	for (i = 1; i <= 10; i++)
		if (mv >= curve[i])
			return (10 - i) * 10 + DIV_ROUND_CLOSEST((mv - curve[i]) * 10, curve[i - 1] - curve[i]);
	return 0;
}

static int dex_capacity(struct dexbatt *b)
{
	return dex_percent(dex_rest_mv(b));
}

/* the middle one of the readings kept (the lock held, count above 0) */
static int dex_middle(struct dexbatt *b)
{
	u16 s[SAMPLES], t;
	int i, j;

	memcpy(s, b->hist, b->count * sizeof(s[0]));
	for (i = 1; i < b->count; i++)
		for (j = i; j > 0 && s[j] < s[j - 1]; j--) {
			t = s[j];
			s[j] = s[j - 1];
			s[j - 1] = t;
		}
	return s[b->count / 2];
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

/* the figure shown, moved on by one reading (the note at the top) */
static void dex_sample(struct work_struct *work)
{
	struct dexbatt *b = container_of(to_delayed_work(work), struct dexbatt, work);
	int st = dex_charger_status();		/* asked without our lock: the charger asks the battery too */
	int way, mv, target;

	mutex_lock(&b->lock);
	if (!dex_read(b)) {
		way = st == POWER_SUPPLY_STATUS_FULL ? 2 : st == POWER_SUPPLY_STATUS_CHARGING ? 1 :
		      st == POWER_SUPPLY_STATUS_UNKNOWN && b->ma > 20 ? 1 : -1;
		if (way != b->way) {		/* the cable in or out: the old readings were of another thing */
			b->way = way;
			b->count = 0;
			b->next = 0;
		}
		b->hist[b->next] = clamp(dex_rest_mv(b), 0, 65535);
		b->next = (b->next + 1) % SAMPLES;
		if (b->count < SAMPLES)
			b->count++;
		mv = dex_middle(b);
		target = dex_percent(mv);
		if (b->shown < 0 || time_before(jiffies, b->started + msecs_to_jiffies(STARTING_MS))) {
			b->shown = target;
		} else if (way == 2) {
			b->shown = 100;
		} else if (b->count >= SETTLE_SAMPLES) {
			if (way < 0 && mv < EMPTY_MV && target < b->shown) {
				b->shown = target;
			} else if (time_after_eq(jiffies, b->stepped + msecs_to_jiffies(STEP_MS)) &&
				   (way > 0 ? target > b->shown : target < b->shown)) {
				b->shown += way > 0 ? 1 : -1;
				b->stepped = jiffies;
			}
		}
	}
	mutex_unlock(&b->lock);
	schedule_delayed_work(&b->work, msecs_to_jiffies(SAMPLE_MS));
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
	pct = r ? -1 : b->shown < 0 ? dex_capacity(b) : b->shown;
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
	n = sysfs_emit(buf, "result %d  id %u temp %u volt %u current %u fifth %u  vref %u  serial %u check %u  asked %u answered %u  shown %d\n",
		       r, b->raw[0], b->raw[1], b->raw[2], b->raw[3], b->raw[4], readl(b->vref),
		       readl(b->dex + DEX_SERIAL), readl(b->dex + DEX_SERIAL_CHECK), b->asked, b->answered, b->shown);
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
	b->shown = -1;
	b->started = jiffies;
	b->stepped = jiffies;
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

	/* the switch off and the restart (8 Dec, above), only where the tree names PS_HOLD's pin */
	if (!of_property_read_u32(dev->of_node, "starnet,ps-hold-pin", &b->pshold)) {
		if (b->pshold < 16 || b->pshold > 42)
			dev_warn(dev, "PS_HOLD on pin %u: only 16 to 42 are known, so Linux's own switch off stays\n", b->pshold);
		else {
			b->tlmm2 = ioremap(TLMM2_BASE, 0x1000);		/* mapped, not claimed: the pin driver's */
			b->gpio2 = ioremap(GPIO2_BASE, 0x20);
			if (!b->tlmm2 || !b->gpio2)
				return dev_err_probe(dev, -ENOMEM, "PS_HOLD's registers would not map\n");
			r = devm_register_sys_off_handler(dev, SYS_OFF_MODE_POWER_OFF, SYS_OFF_PRIO_HIGH, dex_power_off, b);
			if (!r)
				r = devm_register_sys_off_handler(dev, SYS_OFF_MODE_RESTART, SYS_OFF_PRIO_HIGH, dex_restart, b);
			if (r)
				return dev_err_probe(dev, r, "the switch off and restart would not register\n");
			dev_info(dev, "switch off by DEX 0x14 and restart by pin %u (PS_HOLD), as Windows does\n", b->pshold);
		}
	}

	cfg.drv_data = b;
	cfg.fwnode = dev_fwnode(dev);
	b->psy = devm_power_supply_register(dev, &dex_desc, &cfg);
	if (IS_ERR(b->psy))
		return PTR_ERR(b->psy);
	r = devm_delayed_work_autocancel(dev, &b->work, dex_sample);
	if (r)
		return r;
	schedule_delayed_work(&b->work, 0);
	return 0;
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
