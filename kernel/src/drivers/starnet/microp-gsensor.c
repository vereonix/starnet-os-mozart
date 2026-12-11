// SPDX-License-Identifier: GPL-2.0-only
/*
 * The tilt sensor of an HTC HD2-family phone, for Starnet OS's AUTO-ROTATE (3 Dec 2026; Vereonix: "confirm you can make
 * adriver for this, do so").
 *
 * On these phones the accelerometer (a Bosch BMA150 on the HD2) hangs off the MicroP chip, not the processor's I2C,
 * and is reached only through MicroP commands. The Mozart's own MicroP.dll lists them in its command table (in its
 * data section, rows of device, command, 1 write or 2 read, bytes; device 0xCC, which is I2C 0x66):
 *   0x73 write 2   a sensor register and the value for it
 *   0x74 write 1   ask for a sensor register, then
 *   0x75 read 2    read it back, the value second
 *   0x76 write 1   ask for a reading, then
 *   0x7A read 6    X, Y and Z, two bytes each, high byte first, the 10 bit value at the top
 * and the pairs 0x74 then 0x75, 0x76 then 0x7A as its "combo" commands. They are HTC's own MicroP commands for the
 * sensor (include/linux/microp.h in the Leo tree; HTC's Android board files read 0x7A this way) and what qemu-hd2's
 * MicroP answers.
 *
 * Linux sees an input device marked an accelerometer, ABS_X, ABS_Y and ABS_Z in steps of 1/256 g (the BMA150 at its
 * +-2 g range), which Starnet OS's tilt reading looks for. It is read only while something has it open (the input
 * poller), and the chip is put to sleep when nothing has: Starnet OS opens it only while the screen is on and
 * AUTO-ROTATE is. On closing it reports 0, 0, 0, so whoever opens it next is not shown a stale way up.
 * "starnet,axes" in the device tree says which chip axis feeds each of Android's (X to the right, Y to the top,
 * Z out of the screen): 1, 2, 3 for the chip's X, Y, Z, negative to turn it round. With none, the chip's own.
 *
 * Not proved on the Mozart: the chip under its MicroP, which way it faces, and that its MicroP's readings come high
 * byte first as HTC's Android code reads them.
 */
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/microp.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>

#define MGS_POWER_CMD		0x21	/* write 1: the MicroP's sensor on (1) or off (0) */
#define BMA150_CHIP_ID_REG	0x00
#define BMA150_CHIP_ID		0x02
#define BMA150_CTRL_0_REG	0x0A	/* bit 0 sleep; bit 1 soft reset, never written */
#define BMA150_RANGE_BW_REG	0x14	/* bits 4:3 range, 2:0 bandwidth; 7:5 the chip's own, kept */

struct mgs {
	struct i2c_client *client;
	struct input_dev *input;
	struct mutex lock;		/* one ask-then-read at a time */
	int axes[3];
	bool told;			/* a failed reading said once, not every poll */
};

static int mgs_send(struct mgs *g, u8 cmd, const u8 *data, int n)
{
	u8 buf[3] = { cmd };
	int r;

	memcpy(buf + 1, data, n);
	r = i2c_master_send(g->client, buf, n + 1);
	return r == n + 1 ? 0 : r < 0 ? r : -EIO;
}

static int mgs_read(struct mgs *g, u8 cmd, u8 *out, int n)
{
	struct i2c_msg m[2] = {
		{ .addr = g->client->addr, .flags = 0, .len = 1, .buf = &cmd },
		{ .addr = g->client->addr, .flags = I2C_M_RD, .len = n, .buf = out },
	};
	int r = i2c_transfer(g->client->adapter, m, 2);

	return r == 2 ? 0 : r < 0 ? r : -EIO;
}

static int mgs_reg_get(struct mgs *g, u8 reg, u8 *val)
{
	u8 b[2];
	int r;

	mutex_lock(&g->lock);
	r = mgs_send(g, MICROP_I2C_WCMD_GSENSOR_REG_DATA_REQ, &reg, 1);
	if (!r) {
		usleep_range(1000, 2000);
		r = mgs_read(g, MICROP_I2C_RCMD_GSENSOR_REG_DATA, b, 2);
	}
	mutex_unlock(&g->lock);
	if (!r)
		*val = b[1];
	return r;
}

static int mgs_reg_set(struct mgs *g, u8 reg, u8 val)
{
	u8 b[2] = { reg, val };
	int r;

	mutex_lock(&g->lock);
	r = mgs_send(g, MICROP_I2C_WCMD_GSENSOR_REG, b, 2);
	mutex_unlock(&g->lock);
	return r;
}

static int mgs_sleep(struct mgs *g, bool sleep)
{
	u8 v;
	int r = mgs_reg_get(g, BMA150_CTRL_0_REG, &v);

	return r ? r : mgs_reg_set(g, BMA150_CTRL_0_REG, (v & ~0x03) | sleep);
}

/*
 * The MicroP's own switch for the sensor (9 Dec 2026, found in the Mozart's HtcSensorDrv.dll, GSNREnable at 0xee21d19c
 * and GSNRDisable at 0xee21d390: UPI2CWriteMultiByteCommand(0xCC, 0x21, 1, {1 or 0})). Until it is sent the MicroP
 * answers every sensor command with zeros (the chip id read 0x00, and the first real command could leave the shared
 * I2C bus stuck busy, which also took touch and the charger down). Windows sends it before the first register write.
 */
static int mgs_power(struct mgs *g, bool on)
{
	u8 v = on;
	int r;

	mutex_lock(&g->lock);
	r = mgs_send(g, MGS_POWER_CMD, &v, 1);
	mutex_unlock(&g->lock);
	if (!r && on)
		usleep_range(5000, 6000);
	return r;
}

static int mgs_xyz(struct mgs *g, s16 *xyz)
{
	u8 ask = 1, b[6];
	int i, r;

	mutex_lock(&g->lock);
	r = mgs_send(g, MICROP_I2C_WCMD_GSENSOR_DATA_REQ, &ask, 1);
	if (!r) {
		usleep_range(10000, 11000);	/* HTC's code gives the MicroP 10 ms to fetch it */
		r = mgs_read(g, MICROP_I2C_RCMD_GSENSOR_DATA, b, 6);
	}
	mutex_unlock(&g->lock);
	if (r)
		return r;
	for (i = 0; i < 3; i++)
		xyz[i] = (s16)(b[2 * i] << 8 | b[2 * i + 1]) >> 6;
	return 0;
}

static void mgs_report(struct mgs *g, const s16 *xyz)
{
	int i;

	for (i = 0; i < 3; i++) {
		int a = g->axes[i], v = xyz ? xyz[abs(a) - 1] : 0;

		input_report_abs(g->input, ABS_X + i, a < 0 ? -v : v);
	}
	input_sync(g->input);
}

static void mgs_poll(struct input_dev *in)
{
	struct mgs *g = input_get_drvdata(in);
	s16 xyz[3];
	int r = mgs_xyz(g, xyz);

	if (r) {
		if (!g->told)
			dev_warn(&g->client->dev, "no reading (%d)\n", r);
		g->told = true;
		return;
	}
	g->told = false;
	mgs_report(g, xyz);
}

static int mgs_open(struct input_dev *in)
{
	struct mgs *g = input_get_drvdata(in);
	u8 rb = 0;
	int r = mgs_power(g, true);

	if (r) {
		dev_warn(&g->client->dev, "the MicroP would not switch the sensor on (%d)\n", r);
		return 0;
	}
	r = mgs_sleep(g, false);
	if (r)
		dev_warn(&g->client->dev, "would not wake (%d)\n", r);
	usleep_range(2000, 3000);		/* the BMA150 starts in about 1 ms */
	/* the range and filter again: they do not survive the switch off */
	if (!mgs_reg_get(g, BMA150_RANGE_BW_REG, &rb))
		mgs_reg_set(g, BMA150_RANGE_BW_REG, rb & 0xe0);
	msleep(35);				/* HTC's driver waits 35 ms before its first reading */
	return 0;
}

static void mgs_close(struct input_dev *in)
{
	struct mgs *g = input_get_drvdata(in);

	mgs_sleep(g, true);
	mgs_power(g, false);
	mgs_report(g, NULL);
}

static int mgs_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct mgs *g;
	u8 id = 0, rb = 0;
	int i, r;

	g = devm_kzalloc(dev, sizeof(*g), GFP_KERNEL);
	if (!g)
		return -ENOMEM;
	g->client = client;
	mutex_init(&g->lock);
	for (i = 0; i < 3; i++)
		g->axes[i] = i + 1;
	if (of_property_read_u32_array(dev->of_node, "starnet,axes", (u32 *)g->axes, 3) == 0) {
		int seen = 0;

		for (i = 0; i < 3; i++)
			if (abs(g->axes[i]) >= 1 && abs(g->axes[i]) <= 3)
				seen |= 1 << abs(g->axes[i]);
		if (seen != 0x0e) {
			dev_warn(dev, "starnet,axes is not each of 1, 2, 3 once: the chip's own axes used\n");
			for (i = 0; i < 3; i++)
				g->axes[i] = i + 1;
		}
	}

	/* no answer to a sensor command: no sensor, and Starnet OS goes by UPRIGHT */
	r = mgs_power(g, true);
	if (r)
		return dev_err_probe(dev, r, "the MicroP did not take the sensor's switch on\n");
	r = mgs_reg_get(g, BMA150_CHIP_ID_REG, &id);
	if (r) {
		mgs_power(g, false);
		return dev_err_probe(dev, r, "the MicroP did not answer for the tilt sensor\n");
	}
	if (id != BMA150_CHIP_ID)
		dev_warn(dev, "chip id 0x%02x, not the BMA150's 0x02: read as one all the same\n", id);
	/* +-2 g and the slowest filter, the chip's own bits kept, as HTC's code sets it */
	r = mgs_reg_get(g, BMA150_RANGE_BW_REG, &rb);
	if (!r)
		r = mgs_reg_set(g, BMA150_RANGE_BW_REG, rb & 0xe0);
	if (r)
		dev_warn(dev, "range not set (%d)\n", r);
	mgs_sleep(g, true);
	mgs_power(g, false);

	g->input = devm_input_allocate_device(dev);
	if (!g->input)
		return -ENOMEM;
	g->input->name = "microp-gsensor";
	g->input->id.bustype = BUS_I2C;
	g->input->open = mgs_open;
	g->input->close = mgs_close;
	__set_bit(INPUT_PROP_ACCELEROMETER, g->input->propbit);
	for (i = 0; i < 3; i++) {
		input_set_abs_params(g->input, ABS_X + i, -512, 511, 0, 0);
		input_abs_set_res(g->input, ABS_X + i, 256);
	}
	input_set_drvdata(g->input, g);
	r = input_setup_polling(g->input, mgs_poll);
	if (r)
		return r;
	input_set_poll_interval(g->input, 200);
	input_set_min_poll_interval(g->input, 50);
	input_set_max_poll_interval(g->input, 1000);
	r = input_register_device(g->input);
	if (r)
		return r;
	dev_info(dev, "tilt sensor behind the MicroP, chip id 0x%02x, axes %d %d %d\n", id, g->axes[0], g->axes[1], g->axes[2]);
	return 0;
}

static const struct of_device_id mgs_of_match[] = {
	{ .compatible = "starnet,microp-gsensor" },
	{ }
};
MODULE_DEVICE_TABLE(of, mgs_of_match);

static struct i2c_driver mgs_driver = {
	.driver = {
		.name = "starnet-microp-gsensor",
		.of_match_table = mgs_of_match,
	},
	.probe = mgs_probe,
};
module_i2c_driver(mgs_driver);

MODULE_DESCRIPTION("The tilt sensor of HTC HD2-family phones, behind the MicroP chip");
MODULE_LICENSE("GPL");
