# SPDX-License-Identifier: GPL-2.0
# Starnet's drivers for the HTC 7 Mozart (2 Dec 2026), joined to drivers/Makefile by vm/kernel-in.sh
obj-$(CONFIG_FB_SIMPLE)		+= qsd8250-bootfb.o
obj-$(CONFIG_LEDS_CLASS)	+= microp-led-ctrl.o
obj-$(CONFIG_POWER_SUPPLY)	+= ds2746-battery.o
# the Mozart's own charger chip and its battery, read from the radio side (4 Dec), from its ROM's battery driver
obj-$(CONFIG_POWER_SUPPLY)	+= tps65200-charger.o dex-battery.o
# the clocks set in the clock controller when the radio side says no (5 Dec), as the Mozart's does
obj-$(CONFIG_COMMON_CLK)	+= qsd8250-direct-clk.o
# the tilt sensor behind the MicroP (3 Dec), for Starnet OS's AUTO-ROTATE
obj-$(CONFIG_I2C_HTC_MICROP)	+= microp-gsensor.o
# the power key held 12 s switches the phone off, whatever user space is doing (8 Dec)
obj-$(CONFIG_INPUT)		+= power-key-off.o
# the touch screen and its three touch keys, a Cypress TrueTouch at 0x67 (8 Dec), as the Mozart's ROM drives it
obj-$(CONFIG_I2C)		+= cy8c-touch.o
