// SPDX-License-Identifier: GPL-2.0-only
/*
 * The one light on an HTC HD2-family phone, for Starnet OS (2 Dec 2026).
 *
 * The MicroP chip on the HD2 (and, by its bootloader's "MicroP(LED) 0x07", the Mozart) takes one command for its
 * front light, LED_CTRL 0x51 {0, look}, and shows one look at a time, blinking by itself: 0 off, 1 green,
 * 2 amber, 3 green slow, 4 green fast, 5 amber fast (marc1706's HD2 leds-microp.c; 1 and 2 also HtcLeoPkg's
 * MicroPDxe). The Nexus One's chip takes another command (0x53, htc-top-led.c), hence this driver.
 * Two lights for Linux, microp:green and microp:amber, which Starnet OS's light.c looks for by name; the timer
 * trigger's blinking is handed to the chip, so the light blinks with the processor asleep. Green wins when both
 * are asked for, as the chip can show only one.
 *
 * Not proved on the Mozart: that its chip is at the HD2's address and takes this command.
 *
 * 6 Dec: the Mozart's MicroP refused it at the third start on the phone (an I2C bus error, -5, at every ask, and the
 * LED core said so again at every change). Now three refusals in a row and the driver says so once and asks no more,
 * telling the LED core all is well, so the kernel's log keeps room for what matters. The Mozart's own light command is
 * still to be read from its ROM (AllLedMgr, OEM_Misc).
 */
#include <linux/i2c.h>
#include <linux/leds.h>
#include <linux/microp.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>

enum { OFF, ON, SLOW, FAST };

struct mled {
	struct i2c_client *client;
	struct led_classdev green, amber;
	struct mutex lock;
	u8 g, a;
	u8 refused;	/* refusals in a row; at GIVE_UP nothing more is sent */
};

#define GIVE_UP 3

static int mled_send(struct mled *m)
{
	static const u8 green[] = { 0, 1, 3, 4 }, amber[] = { 0, 2, 5, 5 };
	u8 buf[3] = { MICROP_I2C_WCMD_LED_CTRL, 0, m->g ? green[m->g] : amber[m->a] };
	int r;

	if (m->refused >= GIVE_UP)
		return 0;
	r = i2c_master_send(m->client, buf, sizeof(buf));
	r = r == sizeof(buf) ? 0 : r < 0 ? r : -EIO;
	if (!r) {
		m->refused = 0;
		return 0;
	}
	if (++m->refused < GIVE_UP)
		return r;
	dev_warn(&m->client->dev, "the MicroP refused the light command 0x%02x %d times in a row (%d): no more is asked of it\n",
		 MICROP_I2C_WCMD_LED_CTRL, GIVE_UP, r);
	return 0;
}

static int mled_set(struct mled *m, u8 *which, u8 how)
{
	int r;

	mutex_lock(&m->lock);
	*which = how;
	r = mled_send(m);
	mutex_unlock(&m->lock);
	return r;
}

static int green_set(struct led_classdev *c, enum led_brightness b)
{
	struct mled *m = container_of(c, struct mled, green);

	return mled_set(m, &m->g, b ? ON : OFF);
}

static int amber_set(struct led_classdev *c, enum led_brightness b)
{
	struct mled *m = container_of(c, struct mled, amber);

	return mled_set(m, &m->a, b ? ON : OFF);
}

/* the chip has two beats for green and one for amber: a long period is the slow one */
static int green_blink(struct led_classdev *c, unsigned long *on, unsigned long *off)
{
	struct mled *m = container_of(c, struct mled, green);

	if (!*on && !*off)
		*on = *off = 500;
	return mled_set(m, &m->g, *on + *off >= 1000 ? SLOW : FAST);
}

static int amber_blink(struct led_classdev *c, unsigned long *on, unsigned long *off)
{
	struct mled *m = container_of(c, struct mled, amber);

	if (!*on && !*off)
		*on = *off = 150;
	return mled_set(m, &m->a, FAST);
}

static int mled_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct mled *m;
	int r;

	m = devm_kzalloc(dev, sizeof(*m), GFP_KERNEL);
	if (!m)
		return -ENOMEM;
	m->client = client;
	mutex_init(&m->lock);

	m->green.name = "microp:green";
	m->green.max_brightness = 1;
	m->green.brightness_set_blocking = green_set;
	m->green.blink_set = green_blink;
	m->amber.name = "microp:amber";
	m->amber.max_brightness = 1;
	m->amber.brightness_set_blocking = amber_set;
	m->amber.blink_set = amber_blink;

	r = mled_send(m);
	if (r)
		dev_warn(dev, "the light did not answer (%d)\n", r);
	r = devm_led_classdev_register(dev, &m->green);
	if (r)
		return dev_err_probe(dev, r, "green\n");
	r = devm_led_classdev_register(dev, &m->amber);
	if (r)
		return dev_err_probe(dev, r, "amber\n");
	return 0;
}

static const struct of_device_id mled_of_match[] = {
	{ .compatible = "starnet,microp-led-ctrl" },
	{ }
};
MODULE_DEVICE_TABLE(of, mled_of_match);

static struct i2c_driver mled_driver = {
	.driver = {
		.name = "starnet-microp-led",
		.of_match_table = mled_of_match,
	},
	.probe = mled_probe,
};
module_i2c_driver(mled_driver);

MODULE_DESCRIPTION("The front light of HTC HD2-family phones (MicroP LED_CTRL)");
MODULE_LICENSE("GPL");
