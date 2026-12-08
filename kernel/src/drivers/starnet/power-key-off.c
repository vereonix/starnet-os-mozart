// SPDX-License-Identifier: GPL-2.0-only
/*
 * The power key held 12 s switches the phone off, whatever user space is doing (8 Dec 2026).
 *
 * Vereonix, 8 Dec: "holding the power (screen lock button) for 10 seconds should turn the device off completely, as
 * currently I keep having to remove the battery every time". Starnet OS does that itself at 10 s, with a count on the
 * screen (os/os.c, powerHold). This is the second way, for when Starnet OS cannot: hung, busy, or replaced for
 * a test by `exec` or `update`. Like the hard switch off a phone's power chip has, it is on the power key alone and
 * no setting moves it. If Starnet OS has already begun its own switch off, the system is no longer running and this
 * does nothing.
 *
 * An input handler, so it hears every device with KEY_POWER (on the Mozart, gpio-keys, pin 42) beside evdev, which
 * Starnet OS reads; it takes nothing from it. The switch off itself is orderly_poweroff(true): with no
 * /sbin/poweroff to run, the file systems are synced and kernel_power_off() follows, so the same switch off as
 * Starnet OS's (on the Mozart, dex-battery.c's DEX 0x14 first).
 */
#include <linux/input.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/reboot.h>
#include <linux/slab.h>
#include <linux/workqueue.h>

#define PKO_HOLD_MS	12000

static void pko_fire(struct work_struct *w)
{
	if (system_state != SYSTEM_RUNNING)
		return;
	pr_emerg("power-key-off: the power key held %d s and the phone still on: the kernel switches it off\n",
		 PKO_HOLD_MS / 1000);
	orderly_poweroff(true);
}
static DECLARE_DELAYED_WORK(pko_work, pko_fire);

static void pko_event(struct input_handle *h, unsigned int type, unsigned int code, int value)
{
	if (type != EV_KEY || code != KEY_POWER || value == 2)		/* 2 is a repeat */
		return;
	if (value)
		mod_delayed_work(system_wq, &pko_work, msecs_to_jiffies(PKO_HOLD_MS));
	else
		cancel_delayed_work(&pko_work);
}

static int pko_connect(struct input_handler *handler, struct input_dev *dev, const struct input_device_id *id)
{
	struct input_handle *h;
	int r;

	h = kzalloc(sizeof(*h), GFP_KERNEL);
	if (!h)
		return -ENOMEM;
	h->dev = dev;
	h->handler = handler;
	h->name = "power-key-off";
	r = input_register_handle(h);
	if (r)
		goto free;
	r = input_open_device(h);
	if (r)
		goto unregister;
	pr_info("power-key-off: holding %s's power key %d s switches the phone off\n", dev->name, PKO_HOLD_MS / 1000);
	return 0;
unregister:
	input_unregister_handle(h);
free:
	kfree(h);
	return r;
}

static void pko_disconnect(struct input_handle *h)
{
	input_close_device(h);
	input_unregister_handle(h);
	kfree(h);
}

static const struct input_device_id pko_ids[] = {
	{
		.flags = INPUT_DEVICE_ID_MATCH_EVBIT | INPUT_DEVICE_ID_MATCH_KEYBIT,
		.evbit = { BIT_MASK(EV_KEY) },
		.keybit = { [BIT_WORD(KEY_POWER)] = BIT_MASK(KEY_POWER) },
	},
	{ }
};

static struct input_handler pko_handler = {
	.event		= pko_event,
	.connect	= pko_connect,
	.disconnect	= pko_disconnect,
	.name		= "power-key-off",
	.id_table	= pko_ids,
};

static int __init pko_init(void)
{
	return input_register_handler(&pko_handler);
}
module_init(pko_init);

MODULE_DESCRIPTION("The power key held 12 s switches the phone off, whatever user space is doing");
MODULE_LICENSE("GPL");
