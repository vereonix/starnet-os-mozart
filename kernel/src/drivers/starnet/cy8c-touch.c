// SPDX-License-Identifier: GPL-2.0-only
/*
 * The HTC 7 Mozart's touch screen, a Cypress TrueTouch chip (CY8CTMA300, its third generation protocol, TTSP), for
 * Starnet OS (8 Dec 2026). Vereonix, 8 Dec: "get the touch sceen working. I currently can't get passed the lock screen."
 *
 * Until now nothing read it: the phone started Starnet OS with no touch driver at all, so its lock screen, which a
 * swipe up opens, could not be passed. Every number here is from Windows' own touch driver, 8K_touchpdd_res.dll in the
 * Mozart's Orange UK 1.30 ROM (its code at 0xedcf1000), and agrees with the Cypress driver Linux already has
 * (drivers/input/touchscreen/cyttsp_core.c), which is not used because it gives up too soon (20 ms for the chip's
 * bootloader to step aside, where Windows waits 500) and has no way round an interrupt that never comes.
 *
 *   which chip       the bootloader screen says TOUCH C1(v69): C1 is Cypress (A1 Atmel, S1 Synaptics in the SPL's
 *                    own strings), firmware 0x69
 *   where            I2C device 0xCE on the phone's first bus, which is 0x67 (the MicroP is 0x66 beside it)
 *   its pins         at 0xedcfd1b8: power GPIO 154, high for on; reset GPIO 34, low to hold it; its interrupt
 *                    GPIO 40, low while it has something to say (set up with no edge flag, so a level)
 *   switching on     both pins outputs and low (power off, reset held), 200 ms, power on, 200 ms, reset let go,
 *                    200 ms (0xedcfd2fc on)
 *   leaving the      at 0xedcfa89c: 00 FF A5 00 01 02 03 04 05 06 07 written from register 0 (the exit command and
 *   bootloader       its eight keys), 500 ms; register 0 (the host mode) read, its bits 4 to 6 cleared, written back;
 *                    20 ms; then 0x04 written to it (working, low power while nothing touches)
 *   a frame          32 bytes from register 0: the host mode, the mode (bit 5: a bad frame, dropped), how many
 *                    fingers (the low four bits; 15 is the chip's "too many", taken as 4), then up to four fingers,
 *                    each x and y high byte first and a pressure, their ids two to a byte (0xedcfaf04 on)
 *   the handshake    when a frame has no finger, bit 7 of the host mode is turned over and written back (0xedcfb1c8)
 *   where on screen  x = (x - 15) * 479 / 994, y = (y - 6) * 799 / 894 (0xedcfbb54 on): the panel reaches past the
 *                    screen, over the three touch keys under it
 *   the touch keys   InitVirtualKey (0xedd01560): below y 810 on that scale, x 15 to 159 is Back, 160 to 319 Start,
 *                    320 to 473 Search. Sent here as KEY_BACK, KEY_HOMEPAGE and KEY_SEARCH, which Starnet OS's
 *                    keyOf() already knows
 *
 * Ours, not Windows': one finger is followed (the first down) until it lifts, as Starnet OS reads one; a finger that
 * starts on the screen stays on it (held at its bottom edge) and one that starts on a key stays that key, until it
 * lifts. The interrupt is backed up: a look every 50 ms reads the chip if its pin says it has news the interrupt did
 * not bring, and reads it whatever the pin says until the first interrupt has come; an interrupt that fires on and on
 * with no finger (a pin the wrong way up) is switched off and the chip read every 20 ms instead. After 20 failed
 * reads in a row it looks only once a second, as the bus is the charger's and the MicroP's too. Each line it logs
 * starts "touch:", and what went wrong is logged as an error, which Starnet OS's THE KERNEL SAID shows. Its pins
 * are taken as plain pins (power-gpios, reset-gpios, irq-gpios), with no pin setup state in the tree: the pin
 * driver sets each up when it is taken, and a state claimed them first, so the driver's claim was refused.
 *
 * 9 Dec, on the phone (SOS 3, started over the cable): it worked, Vereonix used it, then it stopped. The chip had sent a
 * frame with no finger and was waiting for its handshake, which never came: one was lost to a bus error (the tilt
 * sensor shares the bus), and the driver had gone over to reading every 20 ms, where it only sent the handshake on
 * the first frame after a lift. Read by hand, register 0 said 84 80 00 the same every time; one handshake written by
 * hand and the next frame had a finger. Vereonix: "touch screen isi not working". So now: a frame with no finger that
 * was read by looking gets its handshake anyway if none was sent for CY_HS_MS; with the interrupt working the chip is
 * also looked at once every CY_IDLE_MS while nothing touches, in case it waits with its pin high; a read that failed
 * no longer counts as an interrupt with no finger; the clocks start at the probe, not at 0, which jiffies does not
 * pass for five minutes (so 80 lifts in all, not in a second, had switched the interrupt off); and a handshake whose
 * write failed is tried again (hs_retry, the tilt session's, 9 Dec 14:34).
 *
 * 9 Dec, evening, with touch working on the phone (SOS 6.0): Vereonix held it his thumb way (upside down, the face buttons
 * at the top) and could not pull Starnet OS's bar down: "I can't open the settings while the phone is in Thumb
 * orientation (upsidedown) as the setting swipe is from top of screen its not working from its over the face
 * buttons". Upside down the page's top edge is the panel's bottom, the keys, and a finger that came down on a key
 * was sent as that key at once, so the swipe never reached Starnet OS. Now a finger that comes down on the keys waits
 * (CY_KEYWAIT): if it goes up onto the screen, key_out screen pixels past the keys' line, it becomes a touch that came
 * in at the screen's bottom edge, where it crossed, and moves on from there (a swipe in from that edge, whichever way
 * the phone is held); if it lifts first it is a press of the key (down and up together); if it stays key_wait_ms
 * within key_still of where it came down it is the key, sent then, and stays the key (held jobs, as SEARCH held). His
 * touch training that evening (docs/handset/touch-training/2026-12-09-221927.md): all 8 of his swipes from the buttons'
 * edge began on a key, every way up, even when asked to start from the edge; a plain press was on its key 73 to 120 ms,
 * a swipe from it 133 to 298 ms until it lifted. So time alone cannot part them: the moving up decides. All three are
 * module parameters (writable, under
 * /sys/module/cy8c_touch/parameters/), so the touch training's figures can be tried without a new kernel. trace, also
 * there, logs every frame with a finger at debug level (raw x, y, pressure), for the training's log; off by default.
 *
 * Proved on the phone (9 Dec): the chip, its pins, leaving the bootloader, frames, fingers (touch: down lines while
 * Vereonix used it). Not yet: the stall's fix. Tested against a stand-in for the chip in qemu-hd2 (kernel/touch/),
 * which since 9 Dec can also wait for the handshake, lose one, and leave a transfer unanswered.
 */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/workqueue.h>

#define CY_FRAME	32
#define CY_HST_HANDSHAKE 0x80
#define CY_HST_MODE	0x70		/* bits 4 to 6: 0 working, 1 its system information */
#define CY_HST_LOWPOWER	0x04
#define CY_BL_RUNNING	0x10		/* the bootloader's status (register 1): it is still in the bootloader */
#define CY_BL_VALID	0x01		/* the bootloader's status: it holds a good program */
#define CY_BAD_FRAME	0x20		/* the mode (register 1) of a frame */

#define CY_W		480
#define CY_H		800
#define CY_KEYS_Y	810		/* below this, on the screen's scale, the three touch keys */

#define CY_WATCH_MS	50
#define CY_POLL_MS	20
#define CY_STORM	80		/* interrupts in a second with no finger: the pin is not what we think */
#define CY_FAILS	20		/* reads failed in a row before the looks slow down (the bus is shared) */
#define CY_HS_MS	200		/* a frame with no finger read by looking: its handshake sent if none for this long */
#define CY_IDLE_MS	1000		/* the interrupt working and nothing heard for this long: looked at anyway */

/* 9 Dec, evening: a swipe in from over the face buttons (the head of this file); both can be changed while it runs */
static unsigned int key_wait_ms = 300;
module_param(key_wait_ms, uint, 0644);
MODULE_PARM_DESC(key_wait_ms, "a finger held still on a touch key this long without lifting is that key, sent then");
static unsigned int key_still = 20;
module_param(key_still, uint, 0644);
MODULE_PARM_DESC(key_still, "screen pixels up from where it came down a finger on a key may roll and still be a press");
static unsigned int key_out = 12;
module_param(key_out, uint, 0644);
MODULE_PARM_DESC(key_out, "screen pixels past the keys' line a finger from a key must go to be a swipe in from the edge");
static bool trace;
module_param(trace, bool, 0644);
MODULE_PARM_DESC(trace, "every frame with a finger logged at debug level, raw: for the touch training");

struct cy8c {
	struct i2c_client *client;
	struct input_dev *input;
	struct gpio_desc *power, *reset, *pin;
	struct mutex lock;
	struct delayed_work watch;
	int irq;
	bool polling;			/* no interrupt, or one switched off: read every CY_POLL_MS */
	unsigned long last_read;	/* jiffies */
	unsigned int irqs, frames, errors, touches, handshakes, swipes_in, key_taps;
	unsigned long hs_at;		/* jiffies: the last handshake written */
	unsigned int fails;		/* reads failed in a row: past CY_FAILS the looks slow to one a second */
	unsigned long storm_at;
	unsigned int storm_n;

	int id;				/* the chip's id for the finger followed (0: it gives none, the first), -1 none */
	bool wait_up;			/* the finger followed lifted while others stayed: wait for none */
	enum { CY_NONE, CY_SCREEN, CY_KEY, CY_KEYWAIT } on;	/* where the finger followed is: KEYWAIT, on the keys
							 * and not yet sent (key 0: between two, or left of Back) */
	unsigned int key;		/* the touch key it is on */
	unsigned long key_at;		/* jiffies: when it came down on the keys */
	int key_x, key_y;		/* and where, on the screen's scale */
	int last_n;
	bool hs_retry;			/* a handshake write failed (the bus is shared): do it again at the next frame */
};

static int cy_read(struct cy8c *c, u8 reg, u8 *buf, int len)
{
	struct i2c_msg m[2] = {
		{ .addr = c->client->addr, .flags = 0, .len = 1, .buf = &reg },
		{ .addr = c->client->addr, .flags = I2C_M_RD, .len = len, .buf = buf },
	};
	int r = i2c_transfer(c->client->adapter, m, 2);

	return r == 2 ? 0 : r < 0 ? r : -EIO;
}

static int cy_write(struct cy8c *c, u8 reg, const u8 *buf, int len)
{
	u8 b[16];
	int r;

	if (len > (int)sizeof(b) - 1)
		return -EINVAL;
	b[0] = reg;
	memcpy(b + 1, buf, len);
	r = i2c_master_send(c->client, b, len + 1);
	return r == len + 1 ? 0 : r < 0 ? r : -EIO;
}

static int cy_write1(struct cy8c *c, u8 reg, u8 v)
{
	return cy_write(c, reg, &v, 1);
}

/* power off and reset held, 200 ms, power on, 200 ms, reset let go, 200 ms: Windows' order (0xedcfd2fc) */
static void cy_power_up(struct cy8c *c)
{
	if (c->reset)
		gpiod_set_value_cansleep(c->reset, 1);
	if (c->power)
		gpiod_set_value_cansleep(c->power, 0);
	msleep(200);
	if (c->power)
		gpiod_set_value_cansleep(c->power, 1);
	msleep(200);
	if (c->reset)
		gpiod_set_value_cansleep(c->reset, 0);
	msleep(200);
}

static int cy_bl(struct cy8c *c, u8 *bl, const char *when)
{
	struct device *dev = &c->client->dev;
	int r, i;

	for (i = 0; i < 5; i++) {
		r = cy_read(c, 0, bl, 16);
		if (!r)
			break;
		msleep(50);
	}
	if (r) {
		dev_err(dev, "touch: the chip at 0x%02x does not answer %s (%d)\n", c->client->addr, when, r);
		return r;
	}
	if (bl[1] & CY_BL_RUNNING)
		dev_info(dev, "touch: %s: %*ph (in its bootloader, program %s, its version %02x%02x)\n", when, 16, bl,
			 bl[1] & CY_BL_VALID ? "good" : "not marked good", bl[11], bl[12]);
	else
		dev_info(dev, "touch: %s: %*ph (out of its bootloader)\n", when, 16, bl);
	return 0;
}

/* out of the bootloader and working, as Windows does it (0xedcfa89c) */
static int cy_start(struct cy8c *c)
{
	static const u8 leave[] = { 0x00, 0xff, 0xa5, 0, 1, 2, 3, 4, 5, 6, 7 };
	struct device *dev = &c->client->dev;
	u8 bl[16], mode;
	int r, i;

	r = cy_bl(c, bl, "switched on");
	if (r)
		return r;
	for (i = 0; i < 3 && (bl[1] & CY_BL_RUNNING); i++) {
		r = cy_write(c, 0, leave, sizeof(leave));
		if (r)
			dev_err(dev, "touch: the bootloader's exit command was refused (%d)\n", r);
		msleep(500);
		r = cy_bl(c, bl, "after the exit command");
		if (r)
			return r;
	}
	if (bl[1] & CY_BL_RUNNING)
		dev_err(dev, "touch: the chip stays in its bootloader; carrying on as Windows would\n");

	r = cy_read(c, 0, &mode, 1);
	if (r)
		return r;
	r = cy_write1(c, 0, mode & ~CY_HST_MODE);
	msleep(20);
	r = r ?: cy_write1(c, 0, CY_HST_LOWPOWER);
	if (r) {
		dev_err(dev, "touch: the chip would not be set working (%d)\n", r);
		return r;
	}
	msleep(20);
	r = cy_read(c, 0, bl, 3);
	if (!r)
		dev_info(dev, "touch: working: host mode %02x, mode %02x, fingers %d\n", bl[0], bl[1], bl[2] & 0x0f);
	return 0;
}

static unsigned int cy_key(int x)
{
	if (x >= 15 && x <= 159)
		return KEY_BACK;
	if (x >= 160 && x <= 319)
		return KEY_HOMEPAGE;
	if (x >= 320 && x <= 473)
		return KEY_SEARCH;
	return 0;
}

static const char *cy_key_name(unsigned int k)
{
	return k == KEY_BACK ? "BACK" : k == KEY_HOMEPAGE ? "START" : k == KEY_SEARCH ? "SEARCH" : "none";
}

static void cy_lift(struct cy8c *c)
{
	if (c->on == CY_KEY) {
		input_report_key(c->input, c->key, 0);
		input_sync(c->input);
	} else if (c->on == CY_KEYWAIT && c->key) {	/* lifted before key_wait_ms, never left the keys: a press */
		c->key_taps++;
		input_report_key(c->input, c->key, 1);
		input_sync(c->input);
		input_report_key(c->input, c->key, 0);
		input_sync(c->input);
	} else if (c->on == CY_SCREEN) {
		input_report_abs(c->input, ABS_PRESSURE, 0);
		input_report_key(c->input, BTN_TOUCH, 0);
		input_sync(c->input);
	}
	c->on = CY_NONE;
	c->key = 0;
	c->id = -1;
}

/* one frame read and told; under c->lock. polled: not brought by the interrupt. False: it could not be read */
static bool cy_frame(struct cy8c *c, bool polled)
{
	static const u8 at[4] = { 3, 9, 16, 22 };
	struct device *dev = &c->client->dev;
	u8 f[CY_FRAME], ids[4];
	int n, i, idx = -1, rx, ry, x, y, z;

	c->last_read = jiffies;
	if (cy_read(c, 0, f, sizeof(f))) {
		if (!(c->errors++ % 100))
			dev_err(dev, "touch: a frame could not be read (%u so far)\n", c->errors);
		if (++c->fails == CY_FAILS)
			dev_err(dev, "touch: %d reads failed in a row: looking once a second, to spare the bus\n", CY_FAILS);
		return false;
	}
	if (c->fails >= CY_FAILS)
		dev_info(dev, "touch: the chip answers again after %u failed reads\n", c->fails);
	c->fails = 0;
	c->frames++;
	if (f[1] & CY_BAD_FRAME)
		return true;
	n = f[2] & 0x0f;
	if (n > 4)
		n = 4;
	ids[0] = f[8] >> 4;
	ids[1] = f[8] & 0x0f;
	ids[2] = f[21] >> 4;
	ids[3] = f[21] & 0x0f;

	/* the handshake, as Windows: only a frame with no finger, and polled only the first after a lift */
	/* 9 Dec: a handshake lost to a bus error left the chip waiting for it for good: no finger was ever sent again
	 * (seen on the phone while the tilt sensor shared the bus), so a failed one is tried again until it goes */
	/* 9 Dec: and one read by looking gets it anyway after CY_HS_MS with none, for a chip still waiting for one lost */
	if (!n && (!polled || c->last_n || c->hs_retry || time_after(jiffies, c->hs_at + msecs_to_jiffies(CY_HS_MS)))) {
		c->hs_retry = cy_write1(c, 0, f[0] ^ CY_HST_HANDSHAKE) != 0;
		c->hs_at = jiffies;
		if (!c->hs_retry)
			c->handshakes++;
	}
	c->last_n = n;

	/* the finger followed: by its id while the chip gives ids, else the first */
	if (c->id >= 0) {
		for (i = 0; i < n && idx < 0; i++)
			if (!c->id || ids[i] == c->id)
				idx = i;
		if (idx < 0) {
			cy_lift(c);
			c->wait_up = n > 0;
			return true;
		}
	} else {
		if (!n)
			c->wait_up = false;
		if (!n || c->wait_up)
			return true;
		idx = 0;
		c->id = ids[0];
	}

	rx = f[at[idx]] << 8 | f[at[idx] + 1];
	ry = f[at[idx] + 2] << 8 | f[at[idx] + 3];
	z = f[at[idx] + 4];
	x = clamp((rx - 15) * (CY_W - 1) / 994, 0, CY_W - 1);
	y = (ry - 6) * (CY_H - 1) / 894;
	if (trace)
		dev_printk(KERN_DEBUG, dev, "touch: f %d %d %d %d\n", rx, ry, z, n);

	if (c->on == CY_NONE) {
		c->touches++;
		if (y > CY_KEYS_Y) {
			c->key = cy_key(x);
			c->on = CY_KEYWAIT;	/* nothing sent yet: a press, the key held, or a swipe up onto the screen */
			c->key_at = jiffies;
			c->key_x = x;
			c->key_y = y;
			dev_info(dev, "touch: down on the keys, raw %d,%d, x %d: %s%s\n", rx, ry, x, cy_key_name(c->key),
				 c->touches == 1 ? (polled ? " (the first, read by looking)" : " (the first, by its interrupt)") : "");
			return true;
		}
		dev_info(dev, "touch: down, raw %d,%d, on the screen %d,%d%s\n", rx, ry, x, clamp(y, 0, CY_H - 1),
			 c->touches == 1 ? (polled ? " (the first, read by looking)" : " (the first, by its interrupt)") : "");
		c->on = CY_SCREEN;
	}
	if (c->on == CY_KEYWAIT) {
		if (y <= CY_KEYS_Y - (int)key_out) {	/* up onto the screen: a touch that came in at its bottom edge */
			c->on = CY_SCREEN;
			c->swipes_in++;
			dev_info(dev, "touch: from %s onto the screen at %d,%d after %u ms: in from the edge\n",
				 c->key ? cy_key_name(c->key) : "the keys", x, clamp(y, 0, CY_H - 1),
				 jiffies_to_msecs(jiffies - c->key_at));
			input_report_abs(c->input, ABS_X, x);	/* down at the edge, then on to here below */
			input_report_abs(c->input, ABS_Y, CY_H - 1);
			input_report_abs(c->input, ABS_PRESSURE, z ?: 1);
			input_report_key(c->input, BTN_TOUCH, 1);
			input_sync(c->input);
		} else if (c->key && c->key_y - y < (int)key_still &&
			   time_after_eq(jiffies, c->key_at + msecs_to_jiffies(key_wait_ms))) {
			c->on = CY_KEY;	/* held still there: the key, and it stays the key */
			input_report_key(c->input, c->key, 1);
			input_sync(c->input);
			return true;
		} else {
			return true;
		}
	}
	if (c->on != CY_SCREEN)
		return true;
	input_report_abs(c->input, ABS_X, x);
	input_report_abs(c->input, ABS_Y, clamp(y, 0, CY_H - 1));
	input_report_abs(c->input, ABS_PRESSURE, z ?: 1);
	input_report_key(c->input, BTN_TOUCH, 1);
	input_sync(c->input);
	return true;
}

static irqreturn_t cy_irq(int irq, void *data)
{
	struct cy8c *c = data;
	bool storm = false, read;
	int n;

	mutex_lock(&c->lock);
	c->irqs++;
	read = cy_frame(c, false);
	n = c->last_n;
	/* 9 Dec: only a frame read with no finger counts; a read the bus refused is not the pin's fault */
	if (read && !n) {
		if (time_after(jiffies, c->storm_at + HZ)) {
			c->storm_at = jiffies;
			c->storm_n = 0;
		}
		storm = ++c->storm_n > CY_STORM;
	}
	mutex_unlock(&c->lock);
	if (storm) {
		dev_err(&c->client->dev, "touch: its interrupt fires on and on with no finger: switched off, reading every %d ms\n",
			CY_POLL_MS);
		disable_irq_nosync(irq);
		c->polling = true;
		return IRQ_HANDLED;
	}
	/* a level interrupt comes back at once while the pin is low: at most about 120 frames a second, and after a
	 * read that failed 20 ms, to leave the shared bus be */
	if (read)
		usleep_range(8000, 9000);
	else
		usleep_range(20000, 21000);
	return IRQ_HANDLED;
}

static void cy_watch(struct work_struct *w)
{
	struct cy8c *c = container_of(to_delayed_work(w), struct cy8c, watch);
	bool look;

	mutex_lock(&c->lock);
	if (c->polling)
		look = true;
	else if (!c->irqs)
		look = true;			/* no interrupt yet: it may never come */
	else if (c->on != CY_NONE && time_after(jiffies, c->last_read + msecs_to_jiffies(250)))
		look = true;			/* a finger down and nothing heard for a while: its lift may have been missed */
	else if (c->on == CY_NONE && time_after(jiffies, c->last_read + msecs_to_jiffies(CY_IDLE_MS)))
		look = true;			/* 9 Dec: nothing for a second: the chip may wait for a handshake, its pin high */
	else
		look = c->pin && gpiod_get_value_cansleep(c->pin) > 0 &&
		       time_after(jiffies, c->last_read + msecs_to_jiffies(CY_WATCH_MS));
	if (look)
		cy_frame(c, true);
	mutex_unlock(&c->lock);
	schedule_delayed_work(&c->watch, msecs_to_jiffies(c->fails >= CY_FAILS ? 1000 : c->polling ? CY_POLL_MS : CY_WATCH_MS));
}

static void cy_stop(void *data)
{
	struct cy8c *c = data;

	cancel_delayed_work_sync(&c->watch);
}

static ssize_t state_show(struct device *dev, struct device_attribute *a, char *buf)
{
	struct cy8c *c = dev_get_drvdata(dev);

	return sysfs_emit(buf, "interrupts %u frames %u touches %u errors %u handshakes %u %s swipes in %u key presses %u\n",
			  c->irqs, c->frames,
			  c->touches, c->errors, c->handshakes, c->polling ? "polling" : c->irq > 0 ? "interrupt" : "none",
			  c->swipes_in, c->key_taps);
}
static DEVICE_ATTR_RO(state);

static struct attribute *cy_attrs[] = {
	&dev_attr_state.attr,
	NULL
};
ATTRIBUTE_GROUPS(cy);

static int cy_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct cy8c *c;
	unsigned long flags = IRQF_ONESHOT;
	int r, tries;

	c = devm_kzalloc(dev, sizeof(*c), GFP_KERNEL);
	if (!c)
		return -ENOMEM;
	c->client = client;
	c->id = -1;
	/* 9 Dec: from now, not 0. jiffies starts five minutes short of wrapping (INITIAL_JIFFIES), so against 0 no time
	 * was "after" for the first five minutes: the storm count never began a new second, and 80 lifts in all (not in a
	 * second) switched the interrupt off. Likely how SOS 3 went over to reading every 20 ms on the phone */
	c->storm_at = c->hs_at = c->last_read = jiffies;
	mutex_init(&c->lock);
	i2c_set_clientdata(client, c);

	/* both outputs and low, as Windows sets them up (0xedcfd2c4): reset held, power off */
	c->reset = devm_gpiod_get_optional(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(c->reset))
		return dev_err_probe(dev, PTR_ERR(c->reset), "touch: its reset pin\n");
	c->power = devm_gpiod_get_optional(dev, "power", GPIOD_OUT_LOW);
	if (IS_ERR(c->power))
		return dev_err_probe(dev, PTR_ERR(c->power), "touch: its power pin\n");
	c->pin = devm_gpiod_get_optional(dev, "irq", GPIOD_IN);
	if (IS_ERR(c->pin))
		return dev_err_probe(dev, PTR_ERR(c->pin), "touch: its interrupt pin\n");
	dev_info(dev, "touch: Cypress TrueTouch at 0x%02x: reset pin %s, power pin %s, interrupt pin %s\n", client->addr,
		 c->reset ? "yes" : "none", c->power ? "yes" : "none", c->pin ? "yes" : "none");

	for (tries = 0; tries < 3; tries++) {
		cy_power_up(c);
		r = cy_start(c);
		if (!r)
			break;
	}
	if (r)
		return dev_err_probe(dev, r, "touch: no touch chip working after three tries\n");

	c->input = devm_input_allocate_device(dev);
	if (!c->input)
		return -ENOMEM;
	c->input->name = "Cypress TrueTouch (Mozart)";
	c->input->phys = "starnet-cy8c/input0";
	c->input->id.bustype = BUS_I2C;
	input_set_abs_params(c->input, ABS_X, 0, CY_W - 1, 0, 0);
	input_set_abs_params(c->input, ABS_Y, 0, CY_H - 1, 0, 0);
	input_set_abs_params(c->input, ABS_PRESSURE, 0, 255, 0, 0);
	input_set_capability(c->input, EV_KEY, BTN_TOUCH);
	input_set_capability(c->input, EV_KEY, KEY_BACK);
	input_set_capability(c->input, EV_KEY, KEY_HOMEPAGE);
	input_set_capability(c->input, EV_KEY, KEY_SEARCH);
	__set_bit(INPUT_PROP_DIRECT, c->input->propbit);
	r = input_register_device(c->input);
	if (r)
		return dev_err_probe(dev, r, "touch: the input device\n");

	/* the tree's interrupt with its own trigger, else the pin's, low while it has news */
	c->irq = client->irq;
	if (c->irq <= 0 && c->pin) {
		c->irq = gpiod_to_irq(c->pin);
		flags |= IRQF_TRIGGER_LOW;
	}
	if (c->irq > 0) {
		r = devm_request_threaded_irq(dev, c->irq, NULL, cy_irq, flags, "cy8c-touch", c);
		if (r) {
			dev_err(dev, "touch: its interrupt %d refused (%d): reading every %d ms\n", c->irq, r, CY_POLL_MS);
			c->irq = 0;
		}
	} else {
		dev_err(dev, "touch: no interrupt given: reading every %d ms\n", CY_POLL_MS);
	}
	c->polling = c->irq <= 0;

	INIT_DELAYED_WORK(&c->watch, cy_watch);
	r = devm_add_action_or_reset(dev, cy_stop, c);
	if (r)
		return r;
	schedule_delayed_work(&c->watch, msecs_to_jiffies(CY_WATCH_MS));
	dev_info(dev, "touch: ready, %s\n", c->polling ? "reading by looking" : "by its interrupt, looked at every 50 ms too");
	return 0;
}

static const struct of_device_id cy_of_match[] = {
	{ .compatible = "starnet,cy8ctma300" },
	{ }
};
MODULE_DEVICE_TABLE(of, cy_of_match);

static struct i2c_driver cy_driver = {
	.driver = {
		.name = "starnet-cy8c",
		.of_match_table = cy_of_match,
		.dev_groups = cy_groups,
	},
	.probe = cy_probe,
};
module_i2c_driver(cy_driver);

MODULE_DESCRIPTION("Cypress TrueTouch touch screen on the HTC 7 Mozart");
MODULE_LICENSE("GPL");
