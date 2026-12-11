# AGENTS.md: technical reference for AI agents and contributors

Everything known about running Linux on the HTC 7 Mozart, laid out so another agent or contributor can continue the work. Every fact states its source and how certain it is. Keep it that way when you change anything here.

## Ground rules

- **The kernel and Starnet OS run on a real Mozart**, first on 5 December 2026, and since 9 December from the phone's own flash, where each later kernel is written from Linux over USB or WiFi, with no SD card ("New kernels kept in flash, from Linux", below). At the first start nothing that needs a clock worked, because the Mozart's radio side refuses every clock the kernel asks for; the kernel now sets them itself ("The first start on the phone" and the sections after it tell the way). **Seen working on the phone by 11 December**: the screen, touch and the three touch keys, the keys, the battery and charging, USB, WiFi (WPA2), the notification light, the tilt sensor, the backlight off when locked, the power key's switch off, and short sounds from the sound chip. **Not working yet**: playing audio files, the internal card, the SIM and modem, Bluetooth and sleep; the motor is built and not yet felt. Everything not marked Seen is proven, at most, in an emulator of the HD2, the Mozart's sister phone.
- **Before trying anything, read "Not to try again"** (below). Each item there cost time once.
- **Never write "works on the Mozart"** unless it was seen on a Mozart. Say "works in qemu-hd2" or "read from the ROM".
- **Never commit ROM files or anything cut from them**: HTC's NBH files, `rtecdc1.bin`, `nvram.txt`, HTC's DLLs, disassembly of them. Short findings (a pin, a register, an address, a constant) are fine.
- **Never commit a built kernel or NBH.** The build can lay a WiFi network's key (`kernel/wifi-block.mjs`) and the cable's key (below, "The cable") into the image. The same goes for the SD card the image was flashed from: wipe it, or put the stock ROM back on it, after a test.
- **A flash can brick the phone.** Whoever owns the phone says yes to each flash, and writing the kernel's partition from Linux is a flash.

### How sure each fact is

| Word | Means |
|---|---|
| **Seen** | Observed on the test phone (an Orange UK T8698) |
| **ROM** | Read from the Mozart's own Windows Phone ROM (Orange UK 1.30.061.01): its drivers' code, its registry or its data files |
| **ROM, two** | Two places agree: two ROM modules, or the ROM and a datasheet |
| **Datasheet** | A chip maker's datasheet says so |
| **Source** | An outside page or project says so (named) |
| **Inferred** | Likely, from a sister phone or from how these phones work |
| **Guessed** | A number taken from the HD2 or HD7 and not checked for the Mozart |
| **Unknown** | Not found |

## The phone

HTC 7 Mozart, model T8698 (also T8697, T8699, "HD3"); ids `MOZA1000` and `PD67****`; the test phone shows board `PD67100`. Released 2010 with Windows Phone 7.

| Part | What | How sure |
|---|---|---|
| System chip | Qualcomm QSD8250: one 1 GHz Scorpion core (ARMv7) and an ARM9 "radio side" running Qualcomm's and HTC's own firmware; Adreno 200 | Source. The same chip as the HTC HD2, Desire, Nexus One and HD7 |
| Memory | 576 MB RAM, 512 MB flash | Source |
| Storage | An 8 GB microSD card **inside the case**, reached only by prising the board out, locked to the phone with the SD standard's password by Windows Phone. Bootloader: `SD SANDISK 7580MB` | Source (teardowns); the bootloader line Seen |
| Screen | 3.7 inch, 480 x 800. Its backlight is the panel's own, set over a three-wire bus on pins 17 (clock), 18 (data) and 21 (select): `0x51` then 0 to 255 the brightness, `0x53 0x00` off, the panel's display commands. Neither the MicroP nor a processor pin dims it | Source for the size; the backlight read from the display driver in the ROM, then **Seen** (10 December) |
| WiFi and Bluetooth | Broadcom BCM4329 revision B1, one chip | ROM |
| Bluetooth | 2.1, classic only, no LE | Source |
| Touch | **A Cypress TrueTouch** (CY8CTMA300, its third-generation protocol), firmware 0x69, at I2C 0x67 on the first bus. The bootloader's `TOUCH C1(v69)`: its own strings name A1 Atmel, C1 Cypress, S1 Synaptics. The ROM carries drivers for more than one maker; the Mozart's is `8K_touchpdd_res.dll` | Bootloader Seen; the rest ROM; **Seen** working under our driver since 9 December |
| Sound | A Texas Instruments TLV320AIC3254, set up over **SPI**, not I2C: pins 17 to 20 are in SPI function at start, pin 20 selects the chip (pin 21 is the panel's). A speaker amplifier on GPIO 33 and a headset one on GPIO 157. The chip makes its own master clock from the clock it is given, which already runs at start. Recorded sound needs the QDSP6 sound processor | ROM; the chip, its SPI and its tone generator **Seen** (10 December) |
| Light and proximity sensor | Intersil ISL29028 | ROM |
| Compass | AKM AK8975B | ROM |
| Tilt sensor | Behind the MicroP chip, not on the I2C bus itself: a Bosch BMA150 (chip id 0x02). It answers only once the MicroP has been sent command 0x21 | ROM; **Seen** (9 December) |
| Charger | TI TPS65200 at I2C 0x6A | ROM, two |
| Battery gauge | **None.** The radio side measures voltage, current and temperature and hands them over on request | ROM |
| Battery | 1300 mAh, removable | Source |
| The helper chip | HTC's MicroP, `MicroP(LED) 0x07` on the bootloader screen: drives the light, reads the tilt sensor | Seen (the line); the rest ROM and Source |
| Light | One, front upper left: green and red (the MicroP calls red amber), both together yellow, each steady or flashing, through the MicroP's command 0x53 | **Seen** (10 and 11 December) |
| Keys | Power (top), volume up and down (left), camera with a half and a full press (right); Back, Start and Search are touch keys on the touch chip | Source; the touch keys' chip ROM |
| Vibration motor | **GPIO 112**: `AllLEDMgr.dll` sets pin 0x70 through the GPIO driver, 1 on, 0 off. Not the HD2's GPIO 100, and not DEX command 0x17 (sent once, it restarted the phone) | ROM; not yet felt |
| Mobile | 2G and 3G, no 4G. In the UK every network has switched 3G off, so only 2G is left (EE and O2 plan to switch it off from 2029); Three has no 2G at all | Source (Ofcom and press, Dec 2026) |

## Memory and addresses

Physical addresses unless said.

| What | Where | How sure |
|---|---|---|
| RAM, as Windows maps it | 0x20000000 to 0x27A00000 (122 MB) and 0x28000000 to 0x2E800000 (104 MB). Windows' RAM table in `nk.exe` (at 0x80522f24): virtual 0x80000000 is 0x20000000, virtual 0x88000000 is 0x28000000 | ROM |
| HTC's shared blocks, kept out of RAM by Windows | 0x27A00000 (5 MB) and 0x27F00000 (1 MB), mapped by Windows at virtual 0xAE100000 and 0xAE000000. Who reads them is unknown, so the Mozart device tree reserves 0x27A00000 to 0x28000000 | ROM |
| RAM the device tree gives Linux | 0x20000000 to 0x2E700000, less the reserve above. Linux runs from 0x20008000 | Project choice; 0x20000000 as RAM is Source for the HD7 (HtcLeoPkg), ROM for the Mozart |
| Kernel log kept over a restart (ramoops) | 0x2E6C0000, 256 KB, the top of the RAM given to Linux. The HD2's place, 0x2FFC0000, is above Windows' RAM on the Mozart and not known to be free | Project choice |
| Memory shared with the radio side | 0x00100000, 1 MB (Windows: virtual 0x8E900000) | ROM |
| The register block with the rings to the radio side | 0xAC100000 (Windows: 0xB1B57000) | ROM |
| SD controllers 1 to 4 | 0xA0300000, 0xA0400000, 0xA0500000, 0xA0600000 | ROM; the same as the HD2 |
| I2C controller | 0xA9900000 (the chip's one I2C controller; the MicroP and the charger are on it) | ROM for the address; the charger on it Inferred |
| GPIO blocks | 0xA9000000 and 0xA9100000; pin setup blocks 0xA8E00000 and 0xA8F00000 | ROM |
| Display engine (MDP) | 0xAA200000; the `qsd8250-bootfb` driver reads its DMA_P registers (config +0x90000, size +0x90004, buffer +0x90008, stride +0x9000C) to find the screen the bootloader left lit | Source (the HD2); the Mozart Inferred |
| The screen the bootloader leaves lit | 0x2E744000, RGB565, 960 bytes a line (480 x 800). The HD7's under Windows Phone is at the same place | **Seen** (read from the MDP at boot on the Mozart); the HD7's Source (HTC-HD7-Internals) |
| The clock controller | 0xA8600000 (below, "Clocks and pins set by the kernel") | ROM, and Seen working |

Windows' device table in `nk.exe` (at 0x80506e20, 67 rows of virtual, physical / 256, size, flags) is how every address above was turned from a virtual one in a driver into a physical one.

## Pins (GPIO)

| Pin | What | How sure |
|---|---|---|
| 42 | Power key, low when pressed | ROM (the key driver's direct keys); "low when pressed" Source (the HD7) |
| 94 | Volume up | ROM |
| 41 | Volume down | ROM |
| 151, 152 | The camera key's two levels. Which is the half press is **Guessed** (the device tree has 151 half, 152 full) | ROM for the pair |
| 40 | The touch chip's interrupt, low while it has news, a level | ROM (`8K_touchpdd_res.dll`) |
| 154, 34 | The touch chip's power (high for on) and reset (low to hold it) | ROM |
| 127 | WiFi power (WIFI_EN), high for on; the ROM waits 200 ms before and 120 ms after | ROM: `msm7x00_sdhc.dll` says "WIFI_EN output high" beside setting pin 127 to 1 |
| 37 | WiFi interrupt, high while the chip has something to be read | ROM, two: `bcmsddhd.dll` sets it as its interrupt; the SD driver parks it with a pull-down when WiFi is off; `nvram.txt` says the chip drives its line high |
| 51 to 56 | WiFi's SD bus (first controller): 56 the clock, no pull; 51 to 55 pulled up; function 1 | ROM; the same as the HD2 |
| 62 to 67 | The hidden card's SD bus | ROM |
| 128, 146, 27, 92 | Bluetooth enable, reset, wake, host wake | ROM (`BT_Power.dll`, "GetBtGpioPins(): MOZART"). The HD2's are 128, 146, 57, 37: the Mozart is wired partly as the HD2, not wholly |
| 39 | An interrupt `battery.dll` sets up (input, low, level); what drives it: Unknown | ROM |
| 100 | The vibration motor on the HD7 and the HD2, **not** on the Mozart (its motor is 112). The Mozart's radio side refuses to set it as an output at every start | ROM; the refusal Seen |
| 112 | The vibration motor, 1 on and 0 off (`AllLEDMgr.dll`, its tick 120 ms) | ROM; not yet felt |
| 95, 96 | The I2C bus (the charger, the MicroP). The radio side **says yes** to setting these two | **Seen** |
| 17, 18, 19, 20 | SPI, already in that function at start: 17 the clock, 18 data; 20 selects the sound chip | **Seen** (10 December) |
| 21 | Selects the screen panel on the same clock and data, for its backlight commands (bit-banged) | **Seen** (10 December) |
| 33, 157 | The speaker's amplifier and the headset's, high for on (`CAD.dll`, 50 ms after the codec) | ROM |
| 142, 143, 145 | The sound chip's bit and word clocks come out on 142 and 143 when it is clock master: **never drive them from the processor's side**. 145 is likely the data to the chip (from how Windows sets the pins) | Seen for 142 and 143; 145 Inferred |

How the ROM's GPIO driver (`gpio.dll`) is called, for anyone reading more drivers: it hands out a table of functions (+12 set an output, +20 set a pin up, +28 enable its interrupt). Set-up flags: 0x1000 direction given, with 0x8000 an output; 0x2000 polarity given, with 0x10000 positive; 0x4000 kind given, with 0x20000 an edge. Pin groups: 0-15, 16-42, 43-67, 68-94, 95-103, 104-121, 122-152, 153-164.

## The charger: TI TPS65200 at I2C 0x6A

Read from the ROM's `battery.dll` (all 33 of its I2C calls go to device byte 0xD4, which is 0x6A) and checked against TI's datasheet SLVSA48A. **ROM, two** unless said.

| Register | What is known |
|---|---|
| 0x00 CONTROL | Bits 1 and 0 (CH_EN): 00 off, 10 charge (what Windows writes), 11 charge and restart by itself (what this driver writes), **01 is boost mode, which puts 5 V out on the cable: never write it**. Bit 5: the current monitor, on |
| 0x01 CONFIG_A | 0x29 at start: 1050 mA charge, 100 mA to finish. Bit 7 (LMTSEL) set only for the 100 mA ways |
| 0x02 CONFIG_B | Bits 7 and 6, the input limit: 00 100 mA, 01 **500 mA (a USB port)**, 10 **975 mA (a wall charger)**. Bits 5 to 0, the voltage to fill to: 3.50 V and 20 mV a step; 0x23 is 4.20 V, 0x1C is 4.06 V. Windows fills to 4.20 V up to 48.0 C and 4.06 V above |
| 0x03 CONFIG_C | Windows writes 0x83 (0x8B during a CDMA call). This driver writes 0x93: TERM_EN (bit 4) on, so the chip ends the charge itself at the termination current. A project choice, from the datasheet |
| 0x04 CONFIG_D | 0x50: the most ever allowed, 1050 mA and 4.20 V. **The chip takes it only as the first write after power-up** |
| 0x06 STATUS_A | CHSTAT: 1 or 4 charging, 2 done, 0 no cable |
| 0x08 to 0x0A INT1 to INT3 | Cleared by reading. INT2 bit 6 is "bad adaptor", which is what the chip says when asked to charge with no cable: not a fault |
| 0x0B to 0x0D | Interrupt masks: BF FF FF (BF 7E FF when the board revision word at 0xAE001104 is 2 or less) |
| 0x0F | 0x01 at start. Not in the datasheet: ROM only |
| Start order (`InitBatteryHWInterface`) | CONFIG_D 0x50 first, 0x0F 0x01, CONTROL bit 5 on, CONFIG_A 0x29, the masks |
| Watchdog | The chip stops charging 32 minutes after the last I2C word to it. **Datasheet** only. So a hung kernel stops charging by itself |

**On the phone it charges** (Seen, since the second start): `CHARGER CHARGING, 500 MA` from a PC's USB port, the battery gaining. At the first start it did not, as the I2C bus had no clock.

The driver (`kernel/src/drivers/starnet/tps65200-charger.c`) looks for a cable every 500 ms (11 December: it looked only every 30 s, and with Starnet OS reading every 5 s the lock screen took 30 to 40 s to change; Starnet OS now reads each supply's `status` every 250 ms; confirmed working on the phone in SOS 14, the full battery case not reported on its own), takes its full look every 30 s, asks for a charge at 500 mA to 4.20 V, reads back what the chip did, stops above 55.0 C or below 0 C (project limits; Windows' own were not read), fills only to 4.06 V when it has no temperature, and rests 30 minutes after 8 hours of charging. Nothing tells a wall charger from a PC port, so 975 mA is set by hand: write 975000 to `/sys/class/power_supply/tps65200/input_current_limit`.

## The battery: HTC's DEX link to the radio side

Read from the ROM's `OEM_Misc.dll` (the DEX driver) and `battery.dll`. **ROM.** This is the link HTC's Windows Mobile phones used; Linux for those phones spoke it as "proc_comm_wince" (from memory, not re-read).

| What | Where and how |
|---|---|
| The block | 0x001EFE00 in the shared memory: +0x00 command (bit 8 set: data goes with it), +0x04 status (0x200 failed, 0x100 data came back), +0x08 a serial number the host increments, +0x0C the radio side's copy when it has answered, +0x10 the battery readings, +0x20 data, +0x24 data back, +0x28 what the radio side says unasked |
| Ringing it | Write 1 to 0xAC100410 (the radio side's interrupt 4) |
| Battery command | 0x8A. Five 16-bit ADC values come back at 0x001EFE10: battery id, temperature, voltage, current, one more |
| Other commands seen | 0x15 and 0x16, PMIC regulators on and off with a bit mask; 0x8E, restart the ARM9; **0x14, power off**: sent by hand over the cable on 8 December it switched the phone off at once (with the USB cable in, it came straight back on) |
| ADC reference | The word at 0x001EF2E0 (1250) |
| Voltage | mV = raw x 1340 / reference |
| Current | mA = (raw - 2816) x 1.0254. Which sign is charging is **Inferred** |
| Temperature | A thermistor, B = 4360: raw / (4096 - raw) is its resistance over its resistance at 25 C |
| Sanity | Windows asks again when the voltage's raw value is outside 2554 to 4012, or the temperature's or current's is over 4096 |
| Percent | Windows' own table, mV for 100 % down to 0 % in tenths (the first of four battery kinds): 4055 3974 3907 3845 3795 3764 3743 3719 3675 3581 3581. Windows also counts charge in and out, which this driver does not, so **the percentage is an estimate** (straight lines between those points, 3400 mV as empty, 0.15 ohm for the current: both project choices, to tune on the phone) |

Driver: `kernel/src/drivers/starnet/dex-battery.c`. If the radio side does not answer, there is no percentage and the charger still charges. `/sys/devices/platform/battery@1efe00/raw` shows exactly what came back.

## The MicroP (I2C 0x66, device byte 0xCC)

`MicroP.dll` holds a table of every command the Mozart's MicroP takes. **ROM.**

| Command | Direction, bytes | What |
|---|---|---|
| 0x73 | write 2 | Tilt sensor: set a register (register, value) |
| 0x74 then 0x75 | write 1, read 2 | Tilt sensor: read a register |
| 0x76 then 0x7A | write 1, read 6 | Tilt sensor: one reading. X, Y, Z, each high byte first, 10 bits: `(byte0 << 2) | (byte1 >> 6)` |
| **0x21** | write, then 1 on or 0 off | **Switches the tilt sensor on** (and off). Windows' `GSNRDisable` puts the chip to sleep and then sends 0x21 with 0. Without it the sensor reads chip id 0x00; with it, 0x02 and real readings. What it does inside the MicroP is inferred | ROM; **Seen** (9 December) |
| **0x53** | write 7 | **The light**: a 3, then a setting for green and one for red, each followed by a two-byte timer. The two can be set apart, so one can stay lit while the other flashes. The chip has no fast blink | ROM; **Seen** (10 December) |
| 0x56 | read 4 | Unknown |
| 0x25 | write 4 | A second light command, with a level in it. Accepted on the phone; what it lights was not seen. It may be the touch keys' backlight | ROM; accepted, Seen |
| **0x51** | **not in the table** | The HD2's light command (LED_CTRL). **Refused on the phone** at every try (an I2C error, status 0x43c8, -5). The Mozart's light is 0x53 (above) | Seen |

The tilt sensor's axes: `accpdd_htc.dll` hands Windows Phone X/1000, **-Y/1000**, Z/1000, and Windows Phone reports gravity's way round. So for Linux (Android's convention) X is the chip's -X, Y the chip's Y, Z the chip's -Z: the chip sits turned half round about the long axis. The device tree sets `starnet,axes = <(-1) 2 (-3)>`. **ROM**; the screen turning the right way with it **Seen** (9 December). Register 0x14 bits 4 and 3 are the range, register 0x0A bit 0 sleep, register 0x00 the chip id (0x02 is a BMA150).

## WiFi

| What | Value | How sure |
|---|---|---|
| Chip | BCM4329 revision B1 (Bluetooth firmware `BCM4329B1_002.002.023.0436.0438.hcd`; `nvram.txt` devid 0x432f) | ROM |
| Firmware | **Inside Windows' WiFi driver `bcmsddhd.dll`**: 4.218.234.15, 259,940 bytes from offset 0x5ea74, an "ndis-vista" build for Windows' Native 802.11. `kernel/wifi-firmware.mjs` cuts it out of your own ROM. **Not** the ROM's `rtecdc1.bin` (4.218.234.4, 257,486 bytes, 28 June 2010): that is a factory test build (MFGTEST), which loads, scans and answers and never joins | ROM; Seen (8 Dec) |
| NVRAM | `nvram.txt`, 787 bytes: boardtype 0x4b9, 37.4 MHz crystal, `sd_oobonly=1` (interrupt on its own pin), `sd_gpout=0`, `sd_gpval=1` | ROM |
| Bus | First SD controller (0xA0300000), GPIO 51 to 56 | ROM |
| Power, interrupt | GPIO 127 high for on; GPIO 37 high while there is something to read | ROM (two for 37) |
| Supply | None switched for this slot (the SD driver switches PMIC regulator 23 for the card slots only) | ROM |
| Sleep clock | Not switched by any driver read: always on | Inferred |

Linux's `brcmfmac` loads that 2010 firmware with `kernel/patches/brcmfmac-2010-firmware.patch`. Three things differ from the firmware brcmfmac was written for: data and event packets use BDC header version 1 (no data offset; the last byte is the signal), events are version 1 (46 bytes, no interface numbers), and scan results are `wl_bss_info` version 108. Each change is taken only on those old version numbers. The interrupt must be a **level**, not an edge: the chip holds its pin while it has more to be read.

If the Mozart's own firmware will not talk on the phone, the fallback is `brcmfmac4329-sdio.bin` from linux-firmware, with the Mozart's own NVRAM kept.

**On the phone** (Seen, 6 to 8 December):

- **The chip comes up**: found on the first SD controller once the kernel set its clock, the Mozart's own 2010 firmware loaded and answering. So the pins (127, 37), the bus and the firmware are right.
- **One refused question stopped the whole driver** (third start): brcmfmac asks the firmware `per_chan_info` (each channel's radar and passive flags); the 2010 firmware refuses it (-52, -EBADE) and `brcmf_construct_chaninfo` returned that error, so `Setting wiphy bands failed` and then `dongle is not responding`. `patches/brcmfmac-per-chan-info.patch`: a refusal is asked once more with the bare channel number, and if refused again the channel is taken as plain (2.4 GHz channels 1 to 13 are). With it the driver comes up on the phone.
- **Joining a WPA2 network failed** (fourth and fifth starts): Starnet OS's "Could not find it" is its word for a join the driver says failed before any WPA2 message. brcmfmac gives the same status (16) for every failed join, and each try also logs `join_pref error (-52)` (a refused setting, taken as a warning; not a cause). **Found on 8 December over the cable, four causes**, each proved on the live phone:
  1. **The firmware was a factory test build.** The ROM's `rtecdc1.bin` (4.218.234.4) is MFGTEST. The firmware Windows Phone loads is inside `bcmsddhd.dll`, 4.218.234.15 (above).
  2. **That firmware hands data up as 802.11 frames, not Ethernet.** On SDPCM channel 2, BDC flags 0x10: frame control `08 42` (data from the access point, the Protected bit still set though the chip has decrypted it, no IV), address 1 the destination, 2 the access point, 3 the source, the SNAP header `AA AA 03 00 00 00` and the ethertype, the body, then **45 bytes of the firmware's own receive status** (`06 00 00 00 0a <signal> ff ff ff 01 00 00 00 10 00`, a 24-byte copy of the 802.11 header, `03 00 e5 d2 00 00`). Windows' driver strips the 45 from any data frame of 59 bytes or more. brcmfmac read each as Ethernet, so every DHCP answer was nonsense. Events still come on channel 1 as Ethernet 0x886c. `patches/brcmfmac-native-80211.patch` turns such frames back into Ethernet and leaves anything else alone.
  3. **It must be told which frames may go unencrypted**, in BDC flags bits 0 and 1 (DOT11_EXEMPT: 0 never, 1 always, 2 only while there is no key). Windows sends EAPOL with 1 until its pairwise key is in, then 2, and everything else with 0. brcmfmac sent 0, so the chip dropped message 2 of the handshake. The same patch marks EAPOL that way.
  4. **The keys went in too early.** brcmfmac reports the join only after some slow questions to the chip, about 30 ms after the whole handshake; cfg80211 refuses a key before that report, so the keys from message 3 were thrown away. Starnet OS's `os/wifi.c` now holds them until the join is reported.
- **How it was proved without a flash**: the phone's kernel lets `/dev/mem` write its own code (STRICT_DEVMEM off, `rodata=off`, KALLSYMS to find a function; virtual 0xc0000000 is physical 0x20000000). One instruction in `brcmf_proto_bcdc_txdata` (the BDC flags, `movne r2,#16`, 0x13a02010) was set to give 0x12, 0x11 and 0x10 by turns over the cable, and put back after. With the handshake frames marked, the router sent message 3 with its MIC good (so the key built into the image is right); with the data frames turned back into Ethernet, it offered the phone an address. **The built patch itself is proved only in the emulator** (its chip taught to hand up 802.11 frames as the phone's does: the old kernel then got no address there either, and the new one does). **Since 9 December the built kernel joins on the phone by itself**, gets an address, and carries the cable and kernel updates over WiFi. Seen.
- The phone's MAC is `00:11:22:33:44:55`, the NVRAM's placeholder; Windows takes the real one from elsewhere, still to find.
- **Reading the driver**: `CONFIG_BRCMDBG=y` is built in, silent until `/sys/module/brcmfmac/parameters/debug` is written (0600, at run time, over the cable); 0x88 gives the transmitted and received frame dumps; its `FWCON` bit also brings the chip's own console into the kernel log.
- The firmware's strings include `chanspecs`, `chanspec`, `per_chan_info`, `join_pref`, `rxchain`, `roam_off` and `country`: the settings it knows by name. Knowing a name is not saying yes (`per_chan_info` is there and was refused). brcmfmac's chanspec for a 2.4 GHz channel at 20 MHz is 0x2B00 plus the channel.
- Starnet OS's WiFi sleeps with the screen: with the screen off it makes no new tries and prints no new lines. Wake the screen before reading anything about WiFi.

## How it starts

- **HTC's bootloader** (SPL), after HSPL, loads whatever is in the OS partition into RAM and jumps to it, if it looks like a Windows CE kernel: `ECEC` at offset 0x40 and a ROMHDR. **Source** (HtcLeoPkg starts UEFI on the HD2 and HD7 this way; qemu-hd2 copies the HD2's SPL doing it). For the Mozart's SPL: **Seen**, since 5 December.
- **The loader** (`kernel/shim.S`, exactly 8192 bytes): `ECEC` at 0x40, a ROMHDR at 0x900 with physfirst 0x80000000. It switches to SVC mode, turns the MMU and caches off, clears the Scorpion's auxiliary control bits as HtcLeoPkg's BootShim does, copies the kernel that follows it (from offset 0x2000) to 0x21000000 (backwards when the two overlap), and starts it with r0 = 0, r1 = ~0, r2 = 0. The device tree is appended to zImage. Linux then decompresses to 0x20008000.
- **Linux**: HTC-Leo-Revival-Project/linux, branch stable, commit `17e4827` (Linux 7.1.6), with `kernel/src/` laid over it and the patches in `kernel/patches/` applied, everything built in (no modules), XZ compressed. Starnet OS is the initramfs's `/init`, with the WiFi firmware beside it at `/lib/firmware/brcm/`.
- **The kernel line** (Mozart tree): `console=ttyGS0 console=tty0 rodata=off g_serial.n_ports=2 g_serial.iSerialNumber=STARNETMOZART starnet.cable=/dev/ttyGS1 starnet.station=<host:port> starnet.store=/dev/mmcblk0:-1048576 starnet.report=1`. The first USB serial port is the kernel's console, the second the cable.
- **Seen on the phone**: `/init` runs 1.436 s after the kernel starts; Starnet OS is ready about 3.5 s after that. (The emulator: `Run /init` at 0.9 to 1.1 s with the XZ kernel, 1.9 s with gzip.)

### The NBH file and the OS flash

Worked out from the Orange UK 1.30 ROM; `kernel/nbh.mjs` reads and writes it. **ROM.**

- Signed form: `R000FF\n`, 16 zero bytes, then records: block length (u32), signature length (u32), flag (u8: 1 more, 2 last), the block (64 KB but the last), its 128-byte signature. The last record has no block. Joined, the blocks are the inner image.
- Inner image: `HTCIMAGE` (one character a u32), device at 0x20 (`PD6710000`), section types at 0x40, offsets at 0xC0, lengths at 0x140, version at 0x1E0, language at 0x1F0, CID at 0x200 (`ORANG001`), sections from 0x2200. Types: 0x300 radio (25.6 MB), 0x200 bootloader (1 MB), 0x400 OS (214.8 MB), 0x380 a 71-byte radio note.
- The OS section (`D000FF`) is a sparse copy of the whole 512 MB OS flash: 818 of 2,048 blocks of 64 pages, each page 4,096 bytes plus 6 spare. Block 0 (and its copy) is the partition table, `FLPART10` records.
- Partitions, by first block: LOGO 2, BLDR 7, BSP 13, DPP 16, USP 19, SLDR1 52, SLDR2 78, **NK 104**, IMGFS 131, User 1624. Windows' kernel starts at block 104 with `ECEC` at 0x40 and runs from 0x80500000; the loader BLDR from 0x21000000.
- The generated NBH: since 9 December the ROM's table cut to end at NK (below), every partition before NK unchanged, the Starnet image in NK (20 of its 27 blocks for kernel 14; 26 are sure to be good, so it leaves room for bad ones), IMGFS and User erased, one OS section, the ROM's own device, CID and version, signatures blank (HSPL does not check them: **Source**, the HD7 project's unsigned NBHs).

### New kernels kept in flash, from Linux (9 and 10 December)

Since 10 December a new kernel goes into the phone's flash over USB or WiFi, and stays after a restart. The SD card is needed once, for one flash (below), and not again. **Seen**: SOS 8.0 written over USB on 9 December and still there after the phone was switched off and on; SOS 9.0 written over WiFi in 2.9 s on 10 December, the same.

| What | Found | How sure |
|---|---|---|
| The flash | Samsung NAND, 16 bit, 4096 byte pages, 64 a block, 2048 blocks. The partition table (FLPART10, one record a page) is at block 256, its copy at 257; the partitions follow from 258 in the table's order. With the ROM's table: LOGO 258, BLDR 263, BSP 269, DPP 272, USP 275, SLDR1 308, SLDR2 334, **NK 360 to 386**, IMGFS 387 to 1879, User 1880 to 1947. `nbh.mjs` counts from 256, so it calls NK block 104 | Seen (read over the cable) |
| The controller | At 0xA0A00000, driven only through the data mover (DMOV, 0xA9700000), channel 7, security domain 3, as the bootloader drives it. Every setting and command list is in `cable/nandio.c`'s head | ROM, then Seen: NK read from Linux matched the flashed file byte for byte |
| Why Linux could not write NK | A write to NK comes back at once with the MPU error bit (status 0x1a0). The radio side's MPU guards the flash. At every start the bootloader sends the radio side, through a mailbox in shared memory, `mpu_nand_acpu_rw <first block, hex> 800`, where the first block is that of the table's **last** partition: with the ROM's table that is User (0x758, block 1880), so Linux may write User and nothing before it | Seen (the mailbox read over the cable), and the bootloader's code |
| The mailbox | Commands to the radio side at 0x1F0200 (512 bytes; write index 0x1F3FCC, the radio side's read index 0x1F3FCE), answers at 0x1F0000 (indexes 0x1F3FC8, 0x1F3FCA), the doorbell a 1 written to 0xAC10040C. The radio side stops reading it once Linux runs: a ring from Linux moved nothing. So the window cannot be moved from Linux | Seen |
| The way round | Make NK the last partition. `kernel/nbh.mjs pack` ends the table at NK (the IMGFS and User records erased in both copies: each record is a page with its own sum, and the table ends at the first page that is not FLPART10). After one SD flash of such a file, the bootloader opens NK and on (`mpu_nand_acpu_rw 168 800`, block 360) at every start, and the phone still starts | Seen (9 December, the one SD flash) |
| Writing it | `cable/nandio.c`, a small static program the PC builds and pushes over the cable: it erases, programs and reads back each block (one retry), erases the rest of NK, then sums the whole image read back. It refuses to write outside NK | Seen |

The order, every time: `node cable/phone.mjs boot <image>` starts a new kernel on the phone with nothing written (`cable/kload.c` hands over to it from the running one; it is gone at the next start). If it comes up, `node cable/phone.mjs flash <image>` writes the kernel that is running now into NK. `flash` refuses an image the phone is not running unless told `untried`. Add `--wifi auto` to either to do it over WiFi.

**Then switch off and on, never restart.** A warm restart through the bootloader can hang at the loader's two marks (see "Not to try again"). A battery pull ends the hang.

### Windows Phone's file system (IMGFS)

`kernel/imgfs.mjs` reads it, all 4,669 files of the Orange UK 1.30 ROM. Directory blocks start with 0x2F5314CE; 52-byte entries (0xFFFFFEFE a module, 0xFFFFF6FE a file, 0xFFFFF6FD a module's section, 0xFFFFFEFB a long name); files in 4 KB chunks, stored or compressed with LZ77+Huffman ([MS-XCA] 2.2, "XPH"). A block the OS section leaves out (774 on that ROM) is skipped, as the flash's bad-block skipping does. The file has the full layout.

## Clocks and pins set by the kernel

The Leo kernel asks the radio side (the ARM9) for every clock, regulator and pin, by proc_comm. **The Mozart's radio side answers every request and refuses every clock** (Seen at every start). Windows on the Mozart never uses proc_comm for clocks: its clock driver (`clkregim.dll`) writes the clock registers itself for about eight display clocks and asks the radio side for the rest over a different link, ONCRPC, which the Leo kernel does not have (ROM). So `drivers/starnet/qsd8250-direct-clk.c` asks the radio side first and, on a no, writes the registers itself. On the HD2, whose radio side says yes, nothing changes. It never switches off a clock that was running before Linux started.

| Register (from 0xA8600000) | What | Value |
|---|---|---|
| 0x000 GLBL_CLK_ENA | enable bits: SDC1 7, SDC2 8, UART1DM 17, UART2DM 26, SDC3 27, SDC4 28 | the bit |
| 0x220 GLBL_CLK_ENA_2 | USB_HS, bit 7 | the bit |
| 0x064 I2C_NS | the I2C clock: the 19.2 MHz crystal straight through | 0xa00 |
| 0x0a0/0x0a4, 0x0a8/0x0ac, 0x3d4/0x3d8, 0x3dc/0x3e0 | SDC1 to SDC4, MD then NS | by rate: 144 and 400 kHz from the crystal, 12 to 50 MHz from PLL1 |
| 0x3e8 USB_HS_NS | the USB core clock, 60 MHz | 0xb41 |
| 0x320 to 0x32c PLL1 | read only, to check it runs at 768 MHz | |
| NS bits 11 and 9 | root and branch enable, which the bootloader sets to start a clock | |

The values come from the HD2's own Android kernel (`clock-wince.c`, the same chip), checked against the Mozart's bootloader, which uses the same addresses for its SD controllers and sets them the same way. **Not known, so not written**: the SD interface clocks, USB's interface clock and the USB PHY's reference clock (52). They are taken as on, as the bootloader leaves them. No register for clock 52 was found anywhere in the ROM, and USB's divider word is already set (0x00c40141) when Linux starts: leave both alone. Seen on the phone: the first SD controller's clock was off when Linux started and only this driver switched it on, and the WiFi chip answered on it.

**Pins**: the bootloader sets its own pins straight in the pin setup blocks and marks each as this side's; `patches/pinctrl-qsd8250-direct.patch` does the same when the radio side says no.

| Pin setup | First block 0xA8E00000 | Second 0xA8F00000 (pins 16 to 42) |
|---|---|---|
| PAGE, CONFIG | 0x40, 0x44 | 0x410, 0x414 |
| Owner words (a set bit is this side's) | 0x110 to 0x128, one a bank | 0x504 |
| Config word | pull bits 1:0, function 5:2, drive strength 8:6 (the numbers proc_comm's word carries) | |

**What the radio side says yes and no to** (Seen, the fourth and fifth starts, decoded with the Leo kernel's `msm-proc_comm.h` and `pcom_clocks.h`; the kernel lists each request with its answer in `/sys/module/msm_proc_comm/parameters/asked`):

- **Yes**: both USB resets, assert and release (proc_comm 0x2f and 0x30) on the USB host (37) and the USB PHY (34); and the I2C pins 95 and 96 (0x25, `TLMM_CONFIG_EX`).
- **No**: GPIO 100 as an output; and every clock asked (0x14, `CLKCTL_RPC_ENABLE`): 36, 37, 52, 9, 20, 19, 22, and later 21.

## USB and the cable

**USB works on the phone** (Seen, fourth and fifth starts): the PHY powers, the controller reaches device mode, a PC enumerates the phone at high speed as `0525:A4A7` (Linux's serial gadget), and the PC reads the phone over the cable. What it took, and what it did not:

| What | Found | How sure |
|---|---|---|
| How the phone knows a cable is in | **The radio side senses it**, not the USB block: Windows' USB driver hears "cable connect" from the radio side over ONCRPC, and the DEX driver has DEX_VBUS. Under Linux nothing told the controller, which waits to be told before it powers its PHY and switches the line on. `patches/ci-hdrc-msm-vbus-always.patch`: with `starnet,vbus-always` in the tree, `ci_hdrc_msm` takes the cable as always in | ROM, and Seen (the second start: the serial gadget ready, then nothing) |
| The PHY | Windows asks the radio side to power its PHY, over ONCRPC. **Not needed**: the PHY works under this kernel with no ONCRPC and its reference clock (52) refused. The ULPI window read `28106c04`, whose bit 27 (SYNC) is set: the bootloader leaves the PHY awake, and Linux's `ci_ulpi_resume` skips the wake when SYNC is set | ROM, then Seen |
| The PHY's start sequence | Register 0x32 set to 0x30, as the Mozart's bootloader and the HD2's Android board file write it; the Leo tree had 0x31. Pairs are address then value (`qcom,init-seq`) | ROM |
| Windows' ULPI write | Through the ULPI window at USB + 0x170: `((0x60 + port) << 24) + (address << 16) + data`, the same map chipidea uses | ROM |
| "Session valid" bits | The patch also sets GENCONFIG_2 bit 7 and USBCMD bit 25; on the phone neither showed (GC2 0, USBCMD 00010001), so they may not exist on this controller. OTGSC's session valid (bit 11) came with the cable by itself (003d3120 to 003d2d20): once the PHY is awake the controller may sense the cable on its own | Seen, inferred |
| What proves USB is up | Device mode (USBMODE 0x1a), the line at J or K, and the PC listing the phone. **Not** the controller saying "powered" (it says so whether or not the PHY powered on) and **not** "host seen" (PORTSC bit 0 showed with a cable that carried no data) | Seen |
| Two cables with no data | Both charged the phone. The first gave line state SE1 (both data lines high: a PC's port holds D- low, so the lines never met the PC's); the second gave J (the phone's pull-up, and no port of the PC felt it). The phone was blamed for an evening. **Try another cable first**, on a port of the PC itself | Seen |
| One COM port, not two | g_serial with two ports says device class 02/00/00 with two interface associations; Windows binds its serial driver (usbser) to the whole device, which serves only the first port. `patches/g-serial-composite.patch`: with more than one port it says class EF/02/01 (a device of several functions), so Windows gives each its own COM port (MI_00 the console, MI_02 the cable); and `g_serial.iSerialNumber=STARNETMOZART`, so Windows meets it as a new device and does not reuse the one-port setup it remembers | Seen |
| What a PC port feels | `cable/usb-ports.ps1` (`phone.mjs ports`) asks each hub of the PC with its own query codes, no administrator needed: 0x220408 node information (port count at byte 6), 0x220448 connection information (status at 31, speed at 23, VID at 12, PID at 14, class at 8 to 10), 0x220410 a descriptor (the configuration at byte 12); a hub's path is its id with `#{f18a0e88-c30c-11d0-8815-00a0c906bed8}` | Seen |
| The USB Ethernet gadget | The Leo defconfig has it as a module; built in (this kernel has no modules) it takes the controller before the serial gadget. Switched off | Source |

**The cable** (`os/cable.c` on the phone, `cable/phone.mjs` on the PC, Node core only): a line protocol on the second USB serial port. `find` (what of the phone is on USB: Starnet OS's cable or console, the bootloader `0BB4:00CE`, or Windows Phone `045E:04EC`), `report` (everything at once into a folder: the kernel's log, Starnet OS's, every pin, every clock, the drivers, each I2C bus scanned, the battery and charger, the radio side's answers, the log kept from the start before, a picture of the screen), `state`, `log`, `screen`, `peek` and `poke` (a register by its address), `i2c`, `key`, `tap`, `swipe`, `push` and `pull` (checked by their sums), `run`, and `update` (a new Starnet OS run in place of the old one with no flash, until the next restart), `console` (the kernel's console port). Proved on the phone at the fifth start: `report` read 21 parts in one go. **The cable over WiFi**: the same commands on the phone's TCP 8795, only for a computer that proves it holds a key built into the image (a fresh challenge each time, answered with HMAC-SHA1; the key never crosses the air), only from the phone's own network, one at a time. Proved on the phone since 9 December: kernels have been written into flash this way.

## Kernel files

| File | What |
|---|---|
| `src/arch/arm/boot/dts/qcom/qcom-qsd8250-htc-mozart.dts` | The Mozart. Every number from its ROM is marked so; the rest are the HD2's or HD7's |
| `src/arch/arm/boot/dts/qcom/qcom-qsd8250-starnet.dtsi` | What UEFI would have given: memory, ramoops, the screen reader, the MicroP's light and tilt sensor, the HD2's DS2746 gauge |
| `src/arch/arm/boot/dts/qcom/qcom-qsd8250-starnet-hd2.dts` | The HD2, for the emulator, its key matrix given Starnet OS's meanings |
| `src/arch/arm/boot/dts/qcom/qcom-qsd8250-starnet-hd2m.dts` | The HD2 tree with the Mozart's WiFi pins, charger and battery, for the `moz` test |
| `src/arch/arm/configs/starnet.config` | Merged over `qsd8250_defconfig`; the build checks every line came through |
| `src/drivers/starnet/qsd8250-bootfb.c` | Finds the screen the bootloader left lit, from the display engine, and hands it to simplefb |
| `src/drivers/starnet/microp-led-ctrl.c` | The light: `microp:green` and `microp:amber`, through the Mozart's command 0x53, each steady or flashing by the chip's own timers. A dropped I2C transfer is tried again: the shared bus drops some, more while the light flickers |
| `src/drivers/starnet/microp-gsensor.c` | The tilt sensor behind the MicroP, as an accelerometer input device, read only while something has it open. It sends MicroP command 0x21 before it first looks for the chip, again whenever the sensor is opened, and 0x21 with 0 when it is closed |
| `src/drivers/starnet/ds2746-battery.c` | The HD2's battery gauge at I2C 0x26, for the emulator |
| `src/drivers/starnet/tps65200-charger.c` | The Mozart's charger |
| `src/drivers/starnet/dex-battery.c` | The Mozart's battery readings over DEX |
| `src/drivers/starnet/qsd8250-direct-clk.c` | The clocks set in the clock controller when the radio side says no ("Clocks and pins set by the kernel"); what it found at start and what it set in `/sys/module/qsd8250_direct_clk/parameters/` (`start`, `state`) |
| `patches/pinctrl-qsd8250-bank6.patch` | Bank 6's interrupt status at 0x104, not 0x103 |
| `patches/pinctrl-qsd8250-level.patch` | Level interrupts, and the polarity flip kept to both-edge interrupts |
| `patches/brcmfmac-2010-firmware.patch` | brcmfmac taught the 2010 firmware's dialect |
| `patches/msm-proc_comm-timeout.patch` | A 2 s limit on each wait for the radio side: the unanswered command said loudly, the kernel carrying on. Its state in `/sys/module/msm_proc_comm/parameters/`: silent, answered, unanswered, first_unanswered, and since the first start `said_yes`, `said_no`, `first_no` and `asked` (each request with its word and answer) |
| `patches/pinctrl-qsd8250-direct.patch` | A pin set straight in the pin setup blocks, and marked as this side's, when the radio side says no |
| `patches/reset-qcom-pcom-noradio.patch` | The USB reset's no taken as done. Made for the emulator's stand-in, which refused everything; the Mozart's radio side says yes to it. Harmless, kept |
| `patches/ci-hdrc-msm-vbus-always.patch` | `starnet,vbus-always`: the USB cable taken as always in, as nothing tells the controller on the Mozart |
| `patches/brcmfmac-per-chan-info.patch` | A refused `per_chan_info` asked once more the older way, then the channel taken as plain, so the driver no longer stops on it |
| `patches/g-serial-composite.patch` | g_serial with more than one port says class EF/02/01, so Windows gives each port its own COM port |
| `patches/i2c-qsd8250-pin-mux.patch` | **In every kernel on the phone since 9 December.** The Leo I2C driver switched its two pins the wrong way round: its bus recovery left pins 95 and 96 as plain outputs driven low, so once one recovery had run the bus was dead for good (the charger stopped answering; read over the cable on the phone). Turning that branch round alone was tried in the running kernel and is **not enough**: after a recovery the radio side refuses to set the pins back to I2C, words it said yes to at start. The patch now also writes the pin function back itself |
| `patches/brcmfmac-native-80211.patch` | brcmfmac taught the Mozart's real firmware: data handed up as 802.11 frames with 45 bytes of status after, turned back into Ethernet (anything else left alone); EAPOL marked as allowed unencrypted (1, then 2 once keyed), the rest 0 ("WiFi", above). Passes every emulator job; on the phone proved only by hand, one instruction at a time |
| `src/drivers/starnet/cy8c-touch.c` | **Working on the phone since 9 December.** Changed that day: the handshake sent again when the chip goes quiet, the storm check timed from `jiffies` itself, and `CY_KEYWAIT`, a touch on the keys held back up to 300 ms in case it is a swipe ("Traps and fixes", 65 to 67). The touch screen: the Cypress TrueTouch's third-generation protocol, written from the ROM's `8K_touchpdd_res.dll` alone (no datasheet was read) and checked against Linux's own `cyttsp_core.c`, which speaks the same protocol but was not used: it gives the chip's bootloader 20 ms where Windows waits 500, and has nothing for an interrupt that never comes (`starnet,cy8ctma300`). Switching on as Windows does: both pins low first (GPIO 154 power off, GPIO 34 reset held), 200 ms, power on, 200 ms, reset let go, 200 ms. The bootloader left with `00 FF A5 00 01 02 03 04 05 06 07`, 500 ms, then operating mode 0x04. Each interrupt (GPIO 40, low level) reads a 32-byte frame; the handshake (bit 7 of the host mode turned over and written back) is done only on frames with no finger, as Windows does. The interrupt is backed up by a look every 50 ms until the first interrupt comes; a storm of over 80 interrupts a second with no finger switches to reading every 20 ms; after 20 failed reads in a row it looks once a second, as the bus is the charger's too. Every line it logs starts `touch:`, its errors show on THE KERNEL SAID, and it never stops the boot. Its own numbers turned to the screen's: x = (x - 15) * 479 / 994, y = (y - 6) * 799 / 894. Below y 810 are the three touch keys: Back for x 15 to 159, Start 160 to 319, Search 320 to 473 (KEY_BACK, KEY_HOMEPAGE, KEY_SEARCH) |
| `src/arch/arm/boot/dts/qcom/qcom-qsd8250-starnet-hd2t.dts` | The `hd2m` test tree (the HD2 with the Mozart's WiFi pins, charger and battery) plus the Cypress chip on the first I2C bus, for the `touch` test. Its key matrix is cut to columns 41 and 42, since GPIO 40 is one of the HD2's key matrix lines in qemu-hd2 |
| `touch/qemu-hd2-cypress.patch` | A stand-in CY8CTMA300 in qemu-hd2 that answers as the ROM's driver expects the chip to |
| `touch/watch.mjs`, `bychip.mjs`, `train.mjs` | PC tools for touch on the phone, over the cable: `watch` prints the driver's counters (interrupts, frames, touches, errors, handshakes) every few seconds while someone uses the phone; `bychip` reads the chip itself; `train` collects the logs of Starnet OS's TOUCH TRAINING page, whose figures set the tap and swipe limits |
| `vm/touch.sh`, `touch-in.sh` | `kbuild.mjs touch`: taps and the three keys through the stand-in, read back from Starnet OS; then once more with the interrupt pin dead from boot, the chip read by looking; and the chip losing a handshake, and waiting; 39 checks |
| `src/drivers/starnet/power-key-off.c` | **Built; never seen to fire on the phone**, as Starnet OS's own 10 s hold switches it off first. The power key held 12 s switches the phone off whatever user space is doing (`orderly_poweroff`, which on the Mozart goes through DEX command 0x14), so a hung system does not mean taking the battery out. Starnet OS does the same itself at 10 s, with a count on the screen from 3 s |
| `patches/qemu-hd2-bcm4329.patch` | qemu-hd2's BCM4329 model made to answer brcmfmac as the real chip would |
| `moz/qemu-hd2-mozart.patch` | Test stand-ins in qemu-hd2: the WiFi on pins 127 and 37, a TPS65200, a radio side answering DEX 0x8A (`-M htcleo,mozart=on`) |
| `tilt/qemu-hd2-gsensor.patch` | A BMA150 behind qemu-hd2's MicroP |
| `vm/refuse.sh`, `refuse-in.sh` | `kbuild.mjs refuse`: qemu-hd2 with a radio side that says no to every clock and pin, as the Mozart's did (`-M htcleo,mozart=on,pcom=refuses`), and the kernel setting them itself; 32 checks |
| `sdcard.mjs` | Puts a built NBH on the SD card in the PC's reader as `MOZAIMG.nbh` and checks its sha256 there (`put`), puts the stock ROM back (`stock`), or wipes it (`wipe`). It never flashes |
| `romlook.mjs` | Reads a module cut from the ROM: `imports` (every function it takes from another module, with every place that calls it), `calls`, `words`, `strings` (plain and wide). How the USB driver was found to use ONCRPC |
| `wifi-block.mjs` | Makes the 512-byte WiFi block laid into the image for a first start with no touch: the name and the key made from the password (PBKDF2), never the password |
| `wifi-firmware.mjs` | Cuts the real WiFi firmware (4.218.234.15) out of your own ROM's `bcmsddhd.dll` and checks its sha256. The firmware itself is never in this repo |
| `os/cable.c`; `cable/phone.mjs`, `cable/serial-tcp.ps1`, `cable/usb-ports.ps1` (from the repo's root) | The cable: the phone's side, the PC's side, the bridge from a Windows COM port to the client, and what each PC port feels |
| `cable/kload.c`, `cable/nandio.c` (from the repo's root) | Two small static programs the PC builds with Zig and sends to the phone to run: `kload` starts a new kernel from the running one (`phone.mjs boot`); `nandio` reads and writes the phone's flash (`phone.mjs flash`, "New kernels kept in flash, from Linux") |

## Not to try again

Each of these was tried, ruled out or misread once. "Seen" means on the phone.

1. **Asking the radio side for clocks.** It says no to every one, at every start. The kernel sets them itself. Seen.
2. **Asking the radio side to set GPIO 100 as an output.** Refused at every start; it does set the I2C pins (95, 96). A refused pin is set straight in the pin registers. Seen.
3. **Taking out the USB reset for fear of a no.** The radio side says yes to both USB resets. The no once seen was the emulator's stand-in, taught to refuse everything. Seen.
4. **ONCRPC, or code to wake the USB PHY.** Windows powers its PHY over ONCRPC; Linux does not need to. The PHY works with its clock refused and no ONCRPC, most likely because the bootloader leaves it awake (SYNC set). Seen.
5. **Writing the PHY's clock (52) or guessing USB's clock divider.** No register for 52 exists in the ROM; the divider is already set when Linux starts. Leave both.
6. **Blaming the phone for a silent USB before trying another cable.** Two cables charged it and carried no data. A cable is proved by another phone the PC sees through it.
7. **Reading `irq 58: nobody cared` as a second fault.** It follows from a PHY that never woke: the controller never reaches device mode, its handler answers "not mine", and Linux switches the interrupt off. The emulator always shows it (its PHY model never wakes), with `phy poweron failed --> -110`.
8. **Reading the emulator's serial log stopping at 0.65 s as a hang.** In the `-bios` way it always stops there; the kept log and the pictures say whether the start went on.
9. **Trusting a count of the radio side's answers.** "Answered 61" was 61 no's; "6 yes" did not say which. Read `asked`.
10. **The HD2's numbers for the Mozart**: its charger pin, gauge, WiFi pins (129, 152), card pins (51 to 56 are the Mozart's WiFi bus), light command (0x51) and camera key (90) are all wrong for the Mozart.
11. **The defconfig's USB Ethernet gadget**, built in: it takes the controller first. Off.
12. **A gzip kernel**: too big for the NK partition's sure blocks. XZ.
13. **A WPA2+WPA3 mixed network for the 2010 chip.** Give it a WPA2-only one.
14. **Reading "powered" or "host seen" as USB being up.** Only device mode, the line at J or K and the PC listing the phone prove it. Seen.
15. **Crediting one change for USB coming up.** Which cable was in at the second and third starts was never written, so which change USB needed is not known. If USB goes quiet, try the cable first.
16. **Hunting for a 1.28 bootloader package, a goldcard or a bigger USB stick for the unlock.** None was needed (GUIDE.md). Flashing from the PC over USB was never tried and never needed: every flash goes from the SD card.
17. **Scanning the ROM for pin tables by byte pattern.** It gave false finds. Go from a driver's own strings to the code that uses them.
18. **The ROM's `rtecdc1.bin` as the WiFi firmware.** It is a factory test build: it loads, scans and answers, and never joins. Use the one inside `bcmsddhd.dll` (`kernel/wifi-firmware.mjs`). Seen.
19. **Suspecting the password, the key or the RSN words for the failed join.** The key is right: with the handshake frames marked, the router sent message 3 with its MIC good. The chip itself had dropped message 2, as it sends an unencrypted frame only when told it may. Seen.
20. **Reading the chip's data as Ethernet.** This firmware hands each data frame up as 802.11 with 45 bytes of status after it. Seen.
21. **Putting the keys in as soon as message 3 is checked.** The kernel refuses a key until brcmfmac has reported the join, about 30 ms after the whole handshake. Seen.
22. **Leaving a pin to the radio side once the kernel has set it itself.** The I2C recovery takes pins 95 and 96 as GPIOs; afterwards the radio side refuses to set them back to I2C. Seen.
23. **Sending a command because a string sounds right.** DEX command 0x17 sat beside "Turn on Vibrator Motor" in `OEM_Misc.dll`; sent, the phone restarted a few seconds after Starnet OS started. The motor is GPIO 112. Follow the driver Windows' own layer opens to its end before sending anything with side effects. Seen.
24. **The HD2's light command, 0x51.** Refused at every try. The Mozart's is 0x53. Seen.
25. **Scanning the processor's I2C bus for the tilt sensor.** It is behind the MicroP. 0x38 and 0x39 gave errors, the compass answered at 0x0D, and the scan then jammed the bus. Seen.
26. **`/sys/class/backlight`, or the MicroP, or a processor pin, for the screen's brightness.** There is no backlight driver, so the writes go nowhere (the emulator has one, so its tests passed). The MicroP's two backlight commands carry no level, and no pin dims anything. The panel takes it on its own bus. Seen.
27. **Moving the flash window from Linux.** The radio side stops reading the bootloader's mailbox once Linux runs; a ring from Linux moved nothing. End the partition table at NK instead. Seen.
28. **Restarting the phone to start a kernel just written to NK.** A warm restart through the bootloader can hang at the loader's two marks. Switch off and on. Seen.
29. **Reading a quiet counter as a dead driver.** Zero touches for ten minutes on 9 December was a phone nobody had touched. Ask before calling it a fault.
30. **Driving the sound chip's clock pins (142, 143), or switching on the SDAC clock register (0xA860009C).** The chip is clock master and its master clock already runs. Seen.
31. **Stretching the sound chip's beep generator to play a file.** SPI only sets the chip up; it cannot carry sound. Files need their samples sent over I2S, which on this phone means the QDSP6 sound processor. Inferred from the chip's design.

## Traps and fixes

Problems already found and solved, so they need not be solved again.

### Unlocking

1. **A 30 GB USB stick hung on "Loading"** all night and wrote nothing. A 2 GB SD card in a USB card reader worked. A 128 MB drive was too small for the 242 MB ROM. Whether a bigger SD card works through the reader too is untested.
2. **The card reader's light stayed dark** on "Enter USB Host Mode.." for a while before the flash began. Wait.
3. **No goldcard was needed** to put Orange's older signed ROM on an Orange phone with SPL 4.6.
4. **The bootloader said "Serial"** and the unlock tool could not reach it, until the "HTC USB Sync" driver went on (USB 0BB4:00CE). Windows Settings does not offer it; Windows Update does, when asked directly.
5. **Windows Settings did not list the two Windows Phone drivers** (USB 045E:04EC, MI_00 and MI_01) either, though Windows Update offers both. Same fix.
6. **RSPL halted on a black screen** the first time. Battery out, in, run it again.
7. **The battery went flat** between RSPL and HSPL. Charge before HSPL.
8. **The DFT tool's two programs are the same file**; its name decides RSPL or HSPL. Its readme says revision 2 though the thread says 3.
9. **XDA refuses automated fetching.** A person has to open those pages.

### The kernel

10. **The QSD8250 pin driver read bank 6's interrupt status from 0x103**, a typo for 0x104 (every other bank is 4 apart; HTC's `gpio_hw.h` and qemu-hd2 both say 0x104). No pin from 122 to 152 could interrupt: the HD2's WiFi pin, the Mozart's camera key. Found when the WiFi interrupt came to "nobody cared".
11. **The pin driver refused level interrupts** (`request_irq` -22), though the hardware has them. Added.
12. **Its both-edges trick** (turning a pin's polarity after each interrupt, since the hardware cannot do both edges) **was done to every interrupt**, which turned the WiFi's level round after its first interrupt, and the next never came. Kept to both-edge interrupts.
13. **brcmfmac wants a level interrupt for the out-of-band pin.** A falling edge was tried first and failed.
14. **The 2010 BCM4329 firmware speaks an older dialect** (BDC v1, events v1, scan results v108). Patched, only on those versions.
15. **brcmfmac loads the firmware before the radio appears**, a second or more after start. Starnet OS waits up to a minute for `wlan0`.
16. **A gzip kernel was 6.9 MB, more than NK's 26 sure blocks.** XZ made it 4.77 MB, 19 blocks.
17. **`# CONFIG_DEBUG_INFO is not set` alone does not hold** with this tree. `CONFIG_DEBUG_INFO_NONE=y` does.
18. **In `shim.S`, `adr` cannot reach 0x2000.** Go through a literal.
19. **Starnet OS's own log lines went to tty0, not the serial port**, in the emulator. List the serial console last on the kernel line, so it is `/dev/console`.
20. **The HD2 has no DS2746 on the Mozart, and no charger pin.** The Mozart's charger is an I2C chip that must be told to charge, and its battery is read from the radio side. Without a driver for the charger the phone may not charge at all under Linux.
21. **The TPS65200 takes CONFIG_D only as its first write.** Send it first.
22. **Never write CH_EN = 01**: that is boost mode, 5 V out on the cable.
23. **The charger driver's first check once ran before the battery driver existed**, and filled to 4.06 V (no temperature known) for 30 s without saying so. Fixed: the first look waits a second, and every change of target is logged.
24. **Nothing in the Mozart's Windows speaks proc_comm**, the way the Leo kernel asks the radio side for every clock and regulator, and the Leo kernel waits for ever for an answer. If the Mozart's radio side does not answer, the kernel stopped at its first clock, before the screen had a console. Now each wait ends after 2 s and the kernel carries on (`patches/msm-proc_comm-timeout.patch`); Starnet OS then says THE RADIO SIDE IS SILENT on its lock screen. Proved against a silent stand-in in qemu-hd2 only.
25. **Windows keeps 6 MB at 0x27A00000 out of its RAM.** The Mozart device tree reserves it too, and moved ramoops below 0x2E800000.
26. **The HD2's light command (0x51) is not in the Mozart's MicroP table.** The light may need another.
27. **The DS2746 driver once rounded a full battery to 99 %.** Fixed by rounding the count and the percentage.

### The emulator (qemu-hd2)

28. **Its BCM4329 model was written for the HD2's old Android and Windows Mobile drivers**: the chip's cores at the wrong addresses for brcmfmac, a memory core revision of 3 (brcmfmac sizes the RAM only from revision 4), no band or channel list, no "escan", and it said yes to anything, including `bus:rxglom`, which the 2010 firmware lacks. Fixed in `patches/qemu-hd2-bcm4329.patch`. **Not `bus:txglom`**: the Mozart's firmware has that, and brcmfmac stops without it.
29. **qemu-hd2's configure wants keycodemapdb** (not in GitHub's archive), **pip** from the internet (that step can be turned off) and **berkeley-softfloat-3** (its floating point tests can be left out).
30. **The HD2's charger must be switched on by the system** (GPIO 22 held low, MCHG_EN_N): the emulator's test tree holds it with a gpio-hog.
31. **The emulated USB controller's interrupt 58 never clears** ("nobody cared"), so Linux turns it off. USB as a serial console is unproved for that reason.
32. **busybox `wget` cuts a POSTed file at its first zero byte.** The build machine sends files back as base64.

### Starnet OS

33. **The Leo kernel has no `/sys/class/leds/vibrator/activate`.** The motor is `gpio-vibrator`, a force-feedback (rumble) input device.
34. **A 32-bit `long` cut sound playback short.** Use `long long` for samples times a rate.
35. **Two kernel LED timers fell into step** when asked to flash two lamps in turn. Starnet OS does the taking turns itself.
36. **Alpine's `linux-lts` leaves the screen unlit**, so a test could pass with nothing shown. The tests fail unless the screen is lit.

### The first start on the phone

37. **The Mozart's radio side refuses every clock.** The Leo kernel asks it for each clock and regulator by proc_comm; on the Mozart every request gets an answer, and every answer is no (`qsd8250-pcom-clk a8600000.clk: Failed to enable`). The HD2's radio side says yes, so **the emulator could never show this**. Everything that needs a clock stops with error -5: USB, the I2C bus (the charger chip, the MicroP), both SD controllers (WiFi, the internal card). Windows on the Mozart sets its clocks itself, which the ROM showed the day before (24, above).
38. **Plan the first start to say what failed.** The time limit on proc_comm (24) turned what would have been a dark screen into a phone that started; the report lines on the lock screen and the console text then told the whole story in one photo and one video.
39. **Film the screen as it starts.** The kernel's console stays up about 2 seconds before Starnet OS draws over it. Frames from a phone video, enlarged, are readable (`docs/images/phone-8-console-clocks-refused.png`, `phone-9-console-clocks-off.png`).
40. **Count refusals apart from answers.** `RADIO ANSWERED 61` counted every reply, and every reply was a refusal. It looked healthy. Report yes and no separately.
41. **One status for several causes hides the cause.** `no station` on the lock screen could mean no WiFi radio, no join, or no server. It was the first. Say which.
42. **USB is no way out for the log when clocks are the problem**: it needs them too. The screen is the only channel; ramoops keeps the log for after a restart.
43. **A 2010 WiFi chip and a modern router**: WPA2+WPA3 mixed mode may not admit a WPA2-only chip. Give it a WPA2-only network (many routers have a compatibility switch) rather than weakening the main one.
44. **HSPL took the unsigned image from the SD card** by the same Y cable and key press as the official downgrade ("MOZAIMG.nbh - OK", "OS - OK", "UPDATE SUCCESS"). The bootloader is untouched, so the stock ROM goes back on the same way.

### The second to fifth starts (6 to 8 December)

45. **A part that starts working is not proof of the reason you expected.** Charging worked at the second start and it looked as if the kernel's own clock writes had done it; the clock words read at start showed the I2C clock was already on. What mended it was the driver no longer giving up on the radio side's no. Read what the registers held at start before saying why something works.
46. **"Ready" is not "connected".** "g_serial ready" showed on the phone and the PC still saw nothing: it only says the gadget found its controller, which then waits to be told a cable is in. Ask what the next step waits for.
47. **With no touch, the answer has to be on the first screen.** The WiFi's reason was one tap away on a page that could not be opened. Since the third start, when neither USB nor the station is up, the lock screen says THE KERNEL SAID: USB's state and registers in words, WiFi's state and why, and the kernel's own lines about them, errors in red. It reads again every 3 s: wait about 5 s after plugging in before the photo.
48. **A slow-motion film reads better.** The console holds still about 2 s a screen; in slow motion each screen gives several sharp frames.
49. **The emulator's stand-ins have gaps of their own.** Its USB model never finishes the PHY wake, so there that step always times out. Read the emulator's source before changing the kernel for a failure seen only there.
50. **One refused question can stop a whole driver** (brcmfmac and `per_chan_info`). When a chip answers and its driver still quits, find the first refusal and ask whether it matters.
51. **Make the stand-in fail the way the phone did, before fixing.** The emulator's chip was taught the phone's three refusals and the old kernel stopped on the phone's own lines, word for word; only then does a pass mean something.
52. **A part that never answers should say so once.** The light's refusals, an error at every change, filled the lock screen and pushed USB's lines off it.
53. **A stand-in's "no" is a guess until the phone's own list says.** A change was made for a USB reset refusal the phone never gives.
54. **A fear drawn from Windows' code is not a fact about the phone.** Windows powers its PHY over ONCRPC; days were nearly spent on ONCRPC. The phone's PHY woke without it. Try the cheap thing on the phone first.
55. **Windows decides how many COM ports by the device class.** A two-port serial gadget saying class 02 gets one port, the first. Say EF/02/01.
56. **Make a step that comes again a command.** Reading a driver's import table took an afternoon by hand; `romlook.mjs imports` takes a second. Putting the NBH on the card is `sdcard.mjs put`.
57. **Backslashes do not survive a Bash heredoc or `node -e`.** `\n` became a real newline inside C strings twice (a qemu-hd2 DPRINTF then would not build). Write edit scripts as files, or use `String.raw`.
58. **Line endings**: Windows `.cmd` files must be CRLF; the build machine's `vm/*.sh` must stay LF.
59. **A photo shown in a chat is not a file.** Save every phone photo and film as it arrives; and check you were handed the newest one.
60. **Rerun a failed emulator run once before blaming the code.** `wifi-test.mjs` gave 12 of 21 once and 21 of 21 on the rerun; `refuse` once stalled before READY and passed at once on the rerun.
61. **A factory test firmware looks alive.** It loaded, scanned, named the network and answered every question, and the join still failed every time. When a chip answers and never does its one real job, ask whether its firmware is the one the phone's own system loads.
62. **Try one instruction in the running kernel before building a new one.** `/dev/mem` can write the kernel's own code on this build; one word changed and put back over the cable proved the exemption bits in minutes, with no flash. Write down the word as it was first.
63. **Make the stand-in hand up what the phone hands up.** The emulator's chip gave Linux Ethernet, so every join there worked; taught to give 802.11 frames as the phone's firmware does, the old kernel failed there just as on the phone, and only then was the fix tried.
64. **On the qsd8250 a pin cannot be both in a pin state and claimed as a GPIO.** A device tree node with a `pinctrl-0` state and a GPIO claim on the same pin is refused when the driver asks for the pin; the touch chip's reset and interrupt are claimed as GPIOs alone.
65. **Linux's tick count starts five minutes below zero.** `INITIAL_JIFFIES` is -300*HZ, so that `jiffies` wraps five minutes after boot. The touch driver's storm check took 0 as the start of its first second, so that second lasted five minutes: 80 lifts in all, not in a second, switched its interrupt off. Take the start from `jiffies` itself and compare with `time_after()`. Seen.
66. **One lost handshake stops the touch chip.** After a frame with no finger the host must turn over bit 7 of the host mode; the chip sends nothing more until it does. A bus error lost one, and the chip read `84 80 00` from then on; one handshake written by hand and the next frame had a finger. The driver now sends it again when the chip goes quiet. Seen.
67. **Held upside down, a thumb starts on the touch keys.** The Mozart is easiest to use with the face buttons at the top, and then every swipe from the top edge starts over Back, Start and Search, which the driver sent as keys at once. `CY_KEYWAIT`: a touch on the keys waits up to 300 ms, and becomes a key only if it stays put; if it moves onto the screen, it is a swipe. Seen.
68. **Real taps roll.** The training page's figures: taps moved up to 28 px before lifting, so a 14 px limit made them swipes. Starnet OS now allows 30 px. Seen.
69. **A flag latched at touch down must be cleared at touch up.** `inBand` (a touch in the control band of a sideways screen) stayed set, so every later touch went to the band. Seen.
70. **The tilt sensor needs MicroP 0x21 first.** Without it the chip id reads 0x00 and the driver gives up. Seen.
71. **A flickering light upsets the shared I2C bus.** Flashing patterns gave 16 bus errors in 30 s; now 5, and the driver tries a dropped transfer again. The charger and the touch chip share that bus. Seen.
72. **The kernel's partition must be the last in the flash table for Linux to write it** (the bootloader's mailbox, "New kernels kept in flash, from Linux"). Seen.
73. **The charger driver looked for a cable every 30 s, and Starnet OS read it every 5 s**, so the lock screen took 30 to 40 s to change. Now 500 ms and 250 ms. Seen.

## Starnet OS in brief

One static ARM program (C, musl, Zig's compiler), about 270 KB, that is `/init` and the whole system. Fixed buffers, a 480 x 800 RGB565 screen (24-bit drawn too, in case the bootloader leaves one), one extra thread for the station, one for WiFi, one for sound, one for the tilt sensor.

- `os/os.c`: screens, keys, touch, settings, the light, the motor, the battery, the pull-down bar, the widget home.
- `os/wifi.c`: nl80211 spoken directly, the WPA2 (CCMP, PSK) four-way handshake, SHA1, AES key unwrap and DHCP in about 400 lines, no wpa_supplicant. Never keeps the password, only the key made from it. Refuses to install the same key twice (KRACK).
- `os/sound.c`: ALSA spoken directly; eight sounds worked out as they play.
- `os/light.c`: any LED under `/sys/class/leds` named red or amber, and green.
- `os/backlight.c`: the panel's backlight, off when locked and on at wake, only on a Mozart.
- `os/codec.c`: the sound chip over SPI; Starnet OS's short sounds played as notes from its tone generator.
- `os/cable.c`: the cable, over USB or WiFi.
- `os/reader.c`, `os/readfont.h`: a reader for a Substack's posts, which the station fetches and hands over as lines and raw pictures (Starnet OS has no TLS and no picture decoder); the font is Noto Sans in three sizes.

Kernel line settings it reads: `starnet.station=<host:port>` (its station), `starnet.store=<device>[:<offset>]` (where its settings live; a negative offset counts from the end), `starnet.report=1` (three lines on the lock screen saying what the charger, battery and radio side answered, for a photo on the first start). Its settings: one 512-byte block for WiFi (`STARNET1`, the network name, open or not, the 32-byte key, an FNV-1a sum at byte 76), then 512 bytes for the rest (button jobs from byte 256, `STARKEY1`; screen turning from byte 320, `STARTRN1`). A WiFi block can be laid into the image at build time as `/etc/starnet/wifi` (`kernel/wifi-block.mjs`), for a first start with no touch to type a password.

It logs plain lines on its console that the tests read: `READY`, `PAGE <n>`, `WIFI <state> <ip>`, `LINK up`, `POWER <percent or -> <BATTERY|CHARGING|HELD|FULL>`, `TILT <device>|none`, `MOTOR yes|none`, `KEYMAP ...`, `BUZZ`.

## The station protocol

Starnet OS shows what a "station" sends it over plain HTTP. All text, ASCII, one thing a line, fields split by tabs. `sandbox/standin.mjs` is a complete stand-in.

**`GET /api/handset/face`**: the home.

```
starnet  1
time     <local time as seconds since 1970, so the phone needs no time zones>
odin     working | idle                        (the station's assistant)
awake    <words>                               (how many computers are awake)
working  <words>                               (how many jobs run)
node     <status> <label>                      (a computer)
job      <state> <title> <who>
w        <id> <W|H> <ok|warn|bad> <title> <big words> <small words>     (a widget, wide or half)
need     <page id> <what> <detail>             (something waiting on the owner)
wing     <id> <name> <its one figure>
crew     <id> <name> <wing> <job>
alerts   <n>
alert    <id> <when> <text>
```

**`GET /api/handset/page?id=<id>`**: one page (a widget's id, `wing:<id>` or `crew:<id>`), at most 8 KB.

```
title  <words>
h      <heading>
k      <label> <value>
t      <words, wrapped>
bar    <label> <0 to 100> <words>
g      <label> <numbers 0 to 100, joined by commas>     (a graph)
l      <page id> <name> <summary> <ok|warn|bad|off>      (a row to tap, opening that page)
```

**`GET /api/handset/odin`** and **`POST /api/handset/odin`** `{"text": "..."}`: the chat.

```
state  working | waiting | failed | idle
error  <words>                                  (when the last message failed)
me     <text, a newline written as \n>
odin   <text>
```

## Building and testing

The commands are in [GUIDE.md](GUIDE.md), step 6. Ports the tools use, all on 127.0.0.1: the sandbox's phone page 8961 (its QEMU monitor 8962, stand-in station 8963, pretend-air 8964); `test.mjs` 8981; `wifi-test.mjs` 8971; `keys-test.mjs` 8941; `turn-test.mjs` 8911; `sound-test.mjs` 8951; `land-test.mjs` 8921; the kernel build machine 8931. The newer tests name their port at the top of the file. A test that fails at "it boots" may only mean another program holds its port.

The kernel build machine is Alpine Linux 3.24 for x86 in QEMU with the Windows hypervisor, 2 GB, below normal priority; its disk is `kbuild\disk.qcow2` (40 GB at most). `kbuild.mjs` serves it only what it names: the downloads, `kernel/` files, the `src` overlay as a tar, the ROM files laid in `kbuild\rom`.

## What is proved, and where

| Thing | Sandbox (QEMU virt) | qemu-hd2 | Mozart |
|---|---|---|---|
| Unlock: downgrade, RSPL, HSPL | | | **Seen** |
| The loader starting Linux, both as the SPL's raw hand-off and flashed in a NAND image | | Yes | **Seen** (flashed from the SD card under HSPL) |
| Screen found from the display engine and drawn on | | Yes (480x800, 16-bit) | **Seen** (480x800, 16-bit, at 0x2E744000) |
| Clocks and pins set by the kernel when the radio side says no | | Yes (a radio side that refuses everything) | **Seen** (I2C, SD 1, USB) |
| Keys | Yes | Yes (the HD2's matrix) | **Seen**: power, volume, and the three touch keys |
| The light | Yes (pretend lamps) | Yes (steady green, amber, off; not blinking) | **Seen**: 0x53, green, red and yellow, steady and flashing. 0x51 is refused |
| The motor | Yes (a stand-in) | Yes (found) | Built on GPIO 112; not felt yet |
| Battery and charging | Yes (pretend files) | Yes: the HD2's gauge; and the Mozart's charger and DEX battery against stand-ins | **Seen**: the battery reads (DEX) and it charges at 500 mA from a PC's port |
| USB: enumeration and the cable | Yes (the cable, 42 checks) | No (its PHY model never wakes) | **Seen**: high speed, and `report` read over the cable |
| New kernels written into flash from Linux | | | **Seen**: over USB and over WiFi, kept after a switch off and on |
| WiFi: the chip and its firmware | | Yes | **Seen** |
| WiFi: joining and reaching a station | Yes (WPA2 against real hostapd) | Yes (open network; the Mozart's own firmware; the Mozart's pins against stand-ins; since 8 Dec the chip handing up 802.11 frames as the phone's does) | **Seen** since 9 December: joins a WPA2 network, gets an address, and carries the cable and kernel updates |
| Tilt sensor and auto-rotate | Yes (a stand-in) | Yes (a stand-in behind the MicroP) | **Seen**: the chip answers after MicroP 0x21, and the screen turns with the phone |
| The internal card | | Yes (the emulator's card) | **No**: no card answers on the second SD controller |
| Touch | Yes (QEMU's tablet) | Yes (a stand-in Cypress chip; taps and the three keys, 39 checks) | **Seen** since 9 December, with the three touch keys |
| Backlight off when locked | Yes (a sysfs backlight, which the phone has not) | | **Seen**: the panel's own commands |
| The power key held 10 s | Yes | | **Seen**: the phone switches off |
| Sound | Yes (the PC's speakers, or files in the tests) | No driver | **Short sounds**: the sound chip's tone generator, heard. **Audio files: no**: the sound processor does not answer a request to open a stream |
| The SIM | No | No | No |

The stand-ins in qemu-hd2 were made from the same reading of the ROM (and, for the charger, its datasheet) as the drivers. A pass shows the drivers do what was intended, not that the phone behaves the same.

## The first start on the phone (5 December 2026)

The NBH, with a WPA2-only network built in, copied to the 2 GB card as `MOZAIMG.nbh` and flashed under HSPL with VOLUME DOWN + CAMERA + POWER: "MOZAIMG.nbh - OK", "OS - OK", "UPDATE SUCCESS". Battery out and in, POWER: Starnet OS's lock screen.

| Question | What the phone showed |
|---|---|
| Does it start? | **Yes.** The loader, the kernel and Starnet OS, on the screen the bootloader left lit |
| Does it charge? | **No.** `NO CHARGER FOUND`; the current stayed negative on a wall charger. The I2C bus never started (no clock) |
| Does the battery read? | **Yes**, over DEX: `BATTERY 4005 MV, -216 MA, 30 C`, 98%; at another start `3952 mV, -306 mA, 24.0 C, 93%` |
| Does WiFi come up? | **No.** `no station`; its SD controller never started (no clock) |
| USB | **Nothing** appeared on the PC: USB has no clock either |

The cause, read from the console in a video of the start: **the radio side refuses every clock** (37, above). The radio side does answer, which is why the timeout never fired: `proc_comm: the radio side answered all 28 commands`, each with no. The next step is a clock driver that sets the QSD8250's clocks directly (registers at 0xA8600000) and pins straight in the pin setup registers (0xA8E00000, 0xA8F00000), as Windows does, the values read from Windows' own clock code in the ROM. First the I2C clock (the charger), the two SD controllers' (WiFi, the card) and USB's three.

| The flash | The first start | The console: clocks refused | The console: the last screen |
|---|---|---|---|
| ![MOZAIMG.nbh OK, OS OK, UPDATE SUCCESS](docs/images/phone-6-starnet-os-flashed.webp) | ![Starnet OS lock screen on the Mozart: BATTERY 98%, NO CHARGER FOUND, RADIO ANSWERED 61](docs/images/phone-7-starnet-os-first-start.webp) | ![Failed to enable, then error -5 for USB, I2C and both SD controllers](docs/images/phone-8-console-clocks-refused.png) | ![Failed to disable clock ID for all fourteen clocks, then Run /init](docs/images/phone-9-console-clocks-off.png) |

## The second to fifth starts (6 to 8 December 2026)

Each from the SD card under HSPL, as the first. Every image held a WPA2-only test network, so none is published.

| Start | The image had | What the phone showed |
|---|---|---|
| Second (6 Dec, morning) | The clocks and pins set by the kernel | **Charging works** (500 mA from a PC's port). The battery reads. USB: the serial gadget ready, then nothing on the PC. WiFi: no station. No internal card. Radio side: 6 yes, 9 no |
| Third (6 Dec, afternoon) | The cable taken as always in; THE KERNEL SAID on the lock screen | USB "powered", nothing on the PC. **The WiFi chip up**, its firmware loaded and answering, then brcmfmac stopped on `per_chan_info`. The light refused, its errors filling the screen |
| Fourth (6 Dec, night) | WiFi past `per_chan_info`; USB's registers on the lock screen; the PHY's start sequence; the cable over WiFi | **USB in device mode**, the PHY awake. Two cables gave SE1 and J and the PC saw nothing; **the third cable: the PC enumerated the phone at high speed**, as one COM port. WiFi: the join fails before the handshake |
| Fifth (8 Dec) | Two COM ports (EF/02/01) and a serial number; brcmfmac's debug switch | **The PC reads the phone over the cable**, on its own COM port, all day: `report` (the kernel log, pins, clocks, I2C scans, the battery, the radio side's answers and the screen in one go), `peek`, `poke`, `i2c`, `exec`. Charging, 100 % on the cable. WiFi: the join's four causes found and each fix proved by hand in the running kernel (above). The I2C bus died after its first recovery (the pin bug, above). DEX 0x14 switched the phone off |

The registers from the fourth start's lock screen, for anyone working on chipidea on this chip: no cable, USBCMD 00010001, USBSTS 00000480, PORTSC 8c000004, OTGSC 003d3120, USBMODE 1a, ULPI 28106c04, GENCONFIG_2 0; with a cable, PORTSC 80000c05 and OTGSC 003d2d20.

What the clock driver found at the fifth start, before it wrote anything (`start`): GLBL_CLK_ENA 6379fe23, GLBL_CLK_ENA_2 000040f4, I2C_NS 00000a00 (already on), SDC1 and SDC2 NS 0 (off), USB_HS_NS 00c40141, PLL1 at 768 MHz.

## Since the fifth start (9 to 11 December 2026)

From 9 December the phone was on the cable all day, and new kernels were tried with `phone.mjs boot` before any was kept. One last flash from the SD card made the flash writable from Linux; every kernel after it went in over USB or WiFi.

| When | Version | How it went on | What it brought |
|---|---|---|---|
| 9 Dec, about 19:30 | SOS 6.0 | From the SD card, the partition table ending at NK | Started; the bootloader opened NK to Linux. Touch worked from flash that evening: 87 touches, every frame by its interrupt |
| 9 Dec, 22:35 | SOS 8.0 | Written into NK over USB | Still there after a switch off and on the next morning: the first kernel kept with no card |
| 10 Dec, 09:56 | SOS 9.0 | Over WiFi, in 2.9 s | The swipe from over the touch keys, lists that coast; kept after two switch offs |
| 10 Dec, about 14:20 | SOS 10.0 | Over WiFi | The sideways band fix, and the backlight off when locked |
| 11 Dec, 03:06 | SOS 14.0 | Over USB | The light's colours and patterns and the speaker's short sounds (both seen on test builds before it); the cable noticed within a second (seen); faster screen slides and the post reader (not yet looked at) |

Version numbers: the lock screen's top line says which build runs, `SOS <n>.0` for a kernel numbered by `kbuild.mjs`, and `SOS <n>.<t> TEST` in violet for a Starnet OS put on for a test with `phone.mjs update`, gone at the next start.

What was found on the way is in "Not to try again" (23 on), "Traps and fixes" (65 on), the MicroP table, and the touch, sound and screen rows of "The phone".

## What only the phone can prove

What the first start was planned to answer, in order (answered above for 1 to 4):

1. **Does it start at all?** The Mozart's SPL accepting the image; its radio side answering proc_comm for the clocks. A dark screen points here first.
2. **Does it charge?** `charger chip TPS65200` in the log, then `charger: charging (limit 500 mA ...)` within 30 s of a cable going in, and the battery not falling.
3. **Does the battery read?** `battery over DEX: ... mV`, sane against Windows' own figure just before; the current turning when the cable goes in.
4. **Does WiFi come up?** `mmc1: new SDIO card` (power pin and slot right), brcmfmac's firmware line (the 2010 firmware talks), a scan and a join (interrupt pin right).
5. A night on the cable: the charge ending and starting again; whether 500 mA from a PC gains on a phone with its screen on.

Also: the tilt sensor's chip id line (`tilt sensor behind the MicroP, chip id 0x..`), which SD controller finds the hidden card, whether 0x27A00000 to 0x28000000 is rightly kept out, the light (0x51 or not), which camera pin is the half press, the motor.

Since the fifth start, 1 to 4 are answered yes, and so are the light, the tilt sensor, touch and the power key. Still open: a night on the cable for charging, whether the motor buzzes, which camera pin is the half press, the hidden card (no answer on the second SD controller at 400 or 144 kHz; at the first start its one answer, to the SDIO probe, was "no support for card's volts"; the ROM points at the third controller), the phone's real MAC address, and audio through the sound processor.

The screen shows the kernel log while it boots, so a photo of it tells what came up. `/dev/i2c-*`, `/dev/gpiochip*` and `/sys/kernel/debug/gpio` are built in, to list every chip and pin on the first start.

### If the screen stays dark

Four marks are painted on the screen the bootloader leaves lit: white strips across the top, 12 rows high, one under the other. They need no clock and no console. Marks 0 and 1 are painted by the loader (`shim.S`: caches off; the kernel copied), marks 2 and 3 by the kernel (`qsd8250-bootfb.c`: very early; then just before the screen goes to simplefb). Each reads where the picture is from the display engine (0xAA290004 to 0xAA29000C) and paints nothing if that looks wrong.

| On the screen | Means |
|---|---|
| No strip | The bootloader never started the image, or its screen is not where the display engine says |
| One strip | The loader started and died copying the kernel |
| Two strips | The kernel started and died before it was properly up: memory map or device tree |
| Three strips, no text | The kernel hung before a console: something asked of the hardware never returned |
| Text, then Starnet OS | It started: read the lock screen |

With `starnet.report=1` (on the Mozart's kernel line) the lock screen's foot carries three lines for a photo: the charger (`CHARGER CHARGING, 500 MA` or `NO CHARGER FOUND`), the battery (`BATTERY 3950 MV, 499 MA, 25 C` or `BATTERY: NO READING`) and the radio side (`RADIO ANSWERED 582`, or `RADIO ANSWERED 0, SILENT AT 0X14`). A silent radio side is also a red block: THE RADIO SIDE IS SILENT, NO WIFI, NO CHARGING.

`kernel/kbuild.mjs dark` tests all of it in qemu-hd2: 17 checks, with a radio side that never says it is ready, one that says ready and answers nothing, and one that answers. Whether the Mozart's bootloader leaves a screen the marks can be painted on is not known.

## Open work

In rough order. Each is a port of something that worked under Linux on a sister phone (HD2, Nexus One, Desire), not an invention.

1. ~~**The clocks, set by the kernel itself**~~: done 6 December; charging, USB and the WiFi chip came up on the phone with it.
2. ~~**The WPA2 join**~~: done; it joins on the phone since 9 December. Left: the phone's real MAC address (it uses the NVRAM's placeholder, `00:11:22:33:44:55`).
3. ~~**Touch**~~: done, 9 December.
4. ~~**The light**~~: done, 0x53. Left: what 0x25 lights.
5. ~~**Updates with no card**~~: done; kernels go into NK over USB or WiFi.
6. **Sound files**: the short sounds come from the sound chip's tone generator. Anything recorded needs its samples sent to the chip, which means the QDSP6 sound processor, as Windows and Android did. It answers Starnet OS, but not a request to open a stream, and after that its audio service answers nothing until a restart.
7. **The hidden card**: make it answer (perhaps on the third SD controller, GPIO 62 to 67); then wipe Windows Phone's lock with the SD standard's forced erase (CMD42), so settings and files have somewhere to live.
8. **The warm restart hang** at the loader's two marks.
9. **The motor**: GPIO 112, built, to be felt.
10. **The SIM and modem**: the radio link (SMD and its RPC), which the 2011 Android kernels for these phones had and the Leo kernel has not. qemu-hd2 emulates a GSM modem.
11. **Bluetooth and sleep.** Nobody has deep sleep working on this chip under modern Linux.

**Offered upstream** (not yet sent): the two pin driver fixes, 10 and 12 above, belong in the Leo Revival Project's kernel; so may `brcmfmac-per-chan-info` and `g-serial-composite`, which are not Mozart-only.

## Sources

- HTC-Leo-Revival-Project on GitHub: `linux` (branch stable), `qemu-hd2`, `HtcLeoPkg`, `HTC-HD7-Internals`.
- akprof2000/htc-hd2-postmarketos (the 2011 HD2 kernel; its sound driver), arjan/nerves_system_bravo (the HTC Desire), MakrSas/wp7-happ (native code on an HD7 on 7.8).
- TI's TPS65200 datasheet, SLVSA48A.
- Microsoft's [MS-XCA] specification, for IMGFS's compression.
- XDA Developers, Habr and gsmx.pl threads on the Mozart's unlock (see [GUIDE.md](GUIDE.md)).
