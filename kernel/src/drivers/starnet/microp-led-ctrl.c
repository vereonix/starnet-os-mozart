// SPDX-License-Identifier: GPL-2.0-only
/*
 * The one light on an HTC HD2-family phone, for Starnet OS (2 Dec 2026).
 *
 * The MicroP chip on the HD2 (and, by its bootloader's "MicroP(LED) 0x07", the Mozart) takes one command for its
 * front light, LED_CTRL 0x51 {0, look}, and shows one look at a time, blinking by itself: 0 off, 1 green,
 * 2 amber, 3 green slow, 4 green fast, 5 amber fast (marc1706's HD2 leds-microp.c; 1 and 2 also HtcLeoPkg's
 * MicroPDxe). The Nexus One's chip takes another command (0x53, htc-top-led.c), hence this driver.
 * Two lights for Linux, microp:green and microp:amber, which Starnet OS's light.c looks for by name; the timer
 * trigger's blinking is handed to the chip, so the light blinks with the processor asleep. On the HD2 green wins
 * when both are asked for, as its chip can show only one; the Mozart's shows both, as solid yellow.
 *
 * 10 Dec: the Mozart's own command, read from its ROM (AllLedMgr.dll, SetLEDBehaviorCommand at 0xee255394), is 0x53
 * with seven bytes {3, green look, green off timer high, low, amber look, amber off timer high, low}, to the same chip
 * (0xCC there, 0x66 here): the Nexus One's LED_MODE format. A timer of 0xffff stays until told otherwise. Windows uses
 * green looks 1 (steady), 2 and 3, amber 1 (steady), 2, 4 and 5. A tree says "starnet,microp-led-mode" for this chip.
 *
 * Seen on the phone 10 Dec (Vereonix's film, docs/handset/photos/2026-12-10-01): green 1 steady, 2 and 3 alike, a 0.1 s
 * blip every 2 s; amber (it films red) 1 steady, 2 and 4 that same blip, 5 one second on, one off. So the chip has no
 * fast beat: a fast blink is refused here, and the LED core then blinks it itself.
 *
 * 6 Dec: the Mozart's MicroP refused it at the third start on the phone (an I2C bus error, -5, at every ask, and the
 * LED core said so again at every change). Now three refusals in a row and the driver says so once and asks no more,
 * telling the LED core all is well, so the kernel's log keeps room for what matters. The Mozart's own light command is
 * still to be read from its ROM (AllLedMgr, OEM_Misc).
 */
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/leds.h>
#include <linux/microp.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>

enum { OFF, ON, SLOW, FAST };

/* the 0x53 chip's look used for the LED core's slow beat; writable */
static uint green_slow = 2, amber_slow = 2;
module_param(green_slow, uint, 0644);
module_param(amber_slow, uint, 0644);

struct mled {
	struct i2c_client *client;
	bool mode;	/* takes 0x53 (the Mozart), not 0x51 (the HD2) */
	struct led_classdev green, amber;
	struct mutex lock;
	u8 g, a;
	u8 refused;	/* refusals in a row; at GIVE_UP nothing more is sent */
};

#define GIVE_UP 3

static int mled_send(struct mled *m)
{
	static const u8 green[] = { 0, 1, 3, 4 }, amber[] = { 0, 2, 5, 5 };
	u8 buf[8] = { MICROP_I2C_WCMD_LED_CTRL, 0, m->g ? green[m->g] : amber[m->a] };
	int r, len = 3;

	if (m->refused >= GIVE_UP)
		return 0;
	if (m->mode) {
		const uint gl[] = { 0, 1, green_slow }, al[] = { 0, 1, amber_slow };   /* never FAST: see green_blink */
		u8 g = gl[m->g], a = al[m->a];	/* both together mix to yellow (seen 10 Dec) */

		buf[0] = MICROP_I2C_WCMD_LED_MODE;
		buf[1] = 3;	/* both lamps in one write, as Windows does */
		buf[2] = g;
		buf[3] = buf[4] = g ? 0xff : 0;
		buf[5] = a;
		buf[6] = buf[7] = a ? 0xff : 0;
		len = 8;
	}
	/* the bus is shared and a message now and then comes back with an error (11 Dec, on the phone): tried again */
	for (int try = 0; try < 3; try++) {
		r = i2c_master_send(m->client, buf, len);
		r = r == len ? 0 : r < 0 ? r : -EIO;
		if (!r)
			break;
		usleep_range(3000, 6000);
	}
	if (!r) {
		m->refused = 0;
		return 0;
	}
	if (++m->refused < GIVE_UP)
		return r;
	dev_warn(&m->client->dev, "the MicroP refused the light command 0x%02x %d times in a row (%d): no more is asked of it\n",
		 buf[0], GIVE_UP, r);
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

/*
 * A long period is the slow beat, handed to the chip. The HD2's has a fast one too; the Mozart's has none, so there the
 * fast beat is refused and the LED core's own timer blinks the light through brightness_set.
 */
static int green_blink(struct led_classdev *c, unsigned long *on, unsigned long *off)
{
	struct mled *m = container_of(c, struct mled, green);

	if (!*on && !*off)
		*on = *off = 500;
	if (*on + *off >= 1000)
		return mled_set(m, &m->g, SLOW);
	return m->mode ? -EINVAL : mled_set(m, &m->g, FAST);
}

static int amber_blink(struct led_classdev *c, unsigned long *on, unsigned long *off)
{
	struct mled *m = container_of(c, struct mled, amber);

	if (!*on && !*off)
		*on = *off = 150;
	if (m->mode)
		return *on + *off >= 1000 ? mled_set(m, &m->a, SLOW) : -EINVAL;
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
	m->mode = of_device_is_compatible(dev->of_node, "starnet,microp-led-mode");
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
	{ .compatible = "starnet,microp-led-mode" },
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
