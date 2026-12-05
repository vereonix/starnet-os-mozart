# AGENTS.md: technical reference for AI agents and contributors

Everything known about running Linux on the HTC 7 Mozart, laid out so another agent or contributor can continue the work. Every fact states its source and how certain it is. Keep it that way when you change anything here.

## Ground rules

- **The kernel and Starnet OS have started on a real Mozart once** (5 December 2026): the loader, the kernel and Starnet OS ran, the screen and the battery reading worked, and charging, WiFi, USB and the internal card did not, because the Mozart's radio side refuses every clock the kernel asks it for ("The first start on the phone", below). Everything else is proven, at most, in an emulator of the HD2, the Mozart's sister phone.
- **Never write "works on the Mozart"** unless it was seen on a Mozart. Say "works in qemu-hd2" or "read from the ROM".
- **Never commit ROM files or anything cut from them**: HTC's NBH files, `rtecdc1.bin`, `nvram.txt`, HTC's DLLs, disassembly of them. Short findings (a pin, a register, an address, a constant) are fine.
- **Never commit a built kernel or NBH.** The build can lay a WiFi network's key into the image (`kernel/wifi-block.mjs`).
- **A flash can brick the phone.** Whoever owns the phone says yes to each flash.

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
| Screen | 3.7 inch, 480 x 800 | Source |
| WiFi and Bluetooth | Broadcom BCM4329 revision B1, one chip | ROM |
| Bluetooth | 2.1, classic only, no LE | Source |
| Touch | An Atmel maXTouch at I2C 0x4A **or** a Cypress TrueTouch: the ROM's driver handles both, so two digitisers were made. Bootloader: `TOUCH C1(v69)` | ROM; which one the test phone has: Unknown |
| Sound | A Texas Instruments codec at I2C 0x18 (the TLV320AIC3254 kind), a speaker amplifier and a headset one | ROM |
| Light and proximity sensor | Intersil ISL29028 | ROM |
| Compass | AKM AK8975B | ROM |
| Tilt sensor | Behind the MicroP chip, not on the I2C bus itself; register layout of a Bosch BMA150 (the HD2's chip) | ROM |
| Charger | TI TPS65200 at I2C 0x6A | ROM, two |
| Battery gauge | **None.** The radio side measures voltage, current and temperature and hands them over on request | ROM |
| Battery | 1300 mAh, removable | Source |
| The helper chip | HTC's MicroP, `MicroP(LED) 0x07` on the bootloader screen: drives the light, reads the tilt sensor | Seen (the line); the rest ROM and Source |
| Light | One, front upper left; the HD2's MicroP gives it amber and green | Inferred from the HD2 |
| Keys | Power (top), volume up and down (left), camera with a half and a full press (right); Back, Start and Search are touch keys on the touch chip | Source; the touch keys' chip ROM |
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
| The HD7's screen under Windows Phone | 0x2E744000 | Source (HTC-HD7-Internals); the Mozart's: Unknown, read from the MDP at boot |

Windows' device table in `nk.exe` (at 0x80506e20, 67 rows of virtual, physical / 256, size, flags) is how every address above was turned from a virtual one in a driver into a physical one.

## Pins (GPIO)

| Pin | What | How sure |
|---|---|---|
| 42 | Power key, low when pressed | ROM (the key driver's direct keys); "low when pressed" Source (the HD7) |
| 94 | Volume up | ROM |
| 41 | Volume down | ROM |
| 151, 152 | The camera key's two levels. Which is the half press is **Guessed** (the device tree has 151 half, 152 full) | ROM for the pair |
| 40 | Near the headphone socket's code in the key driver's table; what it is: Unknown | ROM |
| 127 | WiFi power (WIFI_EN), high for on; the ROM waits 200 ms before and 120 ms after | ROM: `msm7x00_sdhc.dll` says "WIFI_EN output high" beside setting pin 127 to 1 |
| 37 | WiFi interrupt, high while the chip has something to be read | ROM, two: `bcmsddhd.dll` sets it as its interrupt; the SD driver parks it with a pull-down when WiFi is off; `nvram.txt` says the chip drives its line high |
| 51 to 56 | WiFi's SD bus (first controller): 56 the clock, no pull; 51 to 55 pulled up; function 1 | ROM; the same as the HD2 |
| 62 to 67 | The hidden card's SD bus | ROM |
| 128, 146, 27, 92 | Bluetooth enable, reset, wake, host wake | ROM (`BT_Power.dll`, "GetBtGpioPins(): MOZART"). The HD2's are 128, 146, 57, 37: the Mozart is wired partly as the HD2, not wholly |
| 39 | An interrupt `battery.dll` sets up (input, low, level); what drives it: Unknown | ROM |
| 100 | The vibration motor on the HD7 and the HD2. On the Mozart probably **not**: the ROM's DEX driver has "Turn on Vibrator Motor", so the motor may be the radio side's | Guessed (100); the doubt ROM |
| Touch chip's interrupt and reset | Unknown | |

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

The driver (`kernel/src/drivers/starnet/tps65200-charger.c`) checks every 30 s, asks for a charge at 500 mA to 4.20 V, reads back what the chip did, stops above 55.0 C or below 0 C (project limits; Windows' own were not read), fills only to 4.06 V when it has no temperature, and rests 30 minutes after 8 hours of charging. Nothing tells a wall charger from a PC port, so 975 mA is set by hand: write 975000 to `/sys/class/power_supply/tps65200/input_current_limit`.

## The battery: HTC's DEX link to the radio side

Read from the ROM's `OEM_Misc.dll` (the DEX driver) and `battery.dll`. **ROM.** This is the link HTC's Windows Mobile phones used; Linux for those phones spoke it as "proc_comm_wince" (from memory, not re-read).

| What | Where and how |
|---|---|
| The block | 0x001EFE00 in the shared memory: +0x00 command (bit 8 set: data goes with it), +0x04 status (0x200 failed, 0x100 data came back), +0x08 a serial number the host increments, +0x0C the radio side's copy when it has answered, +0x10 the battery readings, +0x20 data, +0x24 data back, +0x28 what the radio side says unasked |
| Ringing it | Write 1 to 0xAC100410 (the radio side's interrupt 4) |
| Battery command | 0x8A. Five 16-bit ADC values come back at 0x001EFE10: battery id, temperature, voltage, current, one more |
| Other commands seen | 0x15 and 0x16, PMIC regulators on and off with a bit mask; 0x8E, restart the ARM9 |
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
| 0x53 | write 7 | Unknown. The Nexus One's top light is 0x53 in Linux |
| 0x56 | read 4 | Unknown |
| 0x25 | write 4 | Unknown |
| **0x51** | **not in the table** | The HD2's light command (LED_CTRL), which this project's light driver sends. **So the Mozart's light may need another command: Unknown until tried** |

The tilt sensor's axes: `accpdd_htc.dll` hands Windows Phone X/1000, **-Y/1000**, Z/1000, and Windows Phone reports gravity's way round. So for Linux (Android's convention) X is the chip's -X, Y the chip's Y, Z the chip's -Z: the chip sits turned half round about the long axis. The device tree sets `starnet,axes = <(-1) 2 (-3)>`. **ROM**, not seen. Register 0x14 bits 4 and 3 are the range, register 0x0A bit 0 sleep, register 0x00 the chip id (0x02 is a BMA150).

## WiFi

| What | Value | How sure |
|---|---|---|
| Chip | BCM4329 revision B1 (Bluetooth firmware `BCM4329B1_002.002.023.0436.0438.hcd`; `nvram.txt` devid 0x432f) | ROM |
| Firmware | `rtecdc1.bin`, 257,486 bytes, version 4.218.234.4 of 28 June 2010 | ROM |
| NVRAM | `nvram.txt`, 787 bytes: boardtype 0x4b9, 37.4 MHz crystal, `sd_oobonly=1` (interrupt on its own pin), `sd_gpout=0`, `sd_gpval=1` | ROM |
| Bus | First SD controller (0xA0300000), GPIO 51 to 56 | ROM |
| Power, interrupt | GPIO 127 high for on; GPIO 37 high while there is something to read | ROM (two for 37) |
| Supply | None switched for this slot (the SD driver switches PMIC regulator 23 for the card slots only) | ROM |
| Sleep clock | Not switched by any driver read: always on | Inferred |

Linux's `brcmfmac` loads that 2010 firmware with `kernel/patches/brcmfmac-2010-firmware.patch`. Three things differ from the firmware brcmfmac was written for: data and event packets use BDC header version 1 (no data offset; the last byte is the signal), events are version 1 (46 bytes, no interface numbers), and scan results are `wl_bss_info` version 108. Each change is taken only on those old version numbers. The interrupt must be a **level**, not an edge: the chip holds its pin while it has more to be read.

If the Mozart's own firmware will not talk on the phone, the fallback is `brcmfmac4329-sdio.bin` from linux-firmware, with the Mozart's own NVRAM kept.

## How it starts

- **HTC's bootloader** (SPL), after HSPL, loads whatever is in the OS partition into RAM and jumps to it, if it looks like a Windows CE kernel: `ECEC` at offset 0x40 and a ROMHDR. **Source** (HtcLeoPkg starts UEFI on the HD2 and HD7 this way; qemu-hd2 copies the HD2's SPL doing it). For the Mozart's SPL: **Unknown** until tried.
- **The loader** (`kernel/shim.S`, exactly 8192 bytes): `ECEC` at 0x40, a ROMHDR at 0x900 with physfirst 0x80000000. It switches to SVC mode, turns the MMU and caches off, clears the Scorpion's auxiliary control bits as HtcLeoPkg's BootShim does, copies the kernel that follows it (from offset 0x2000) to 0x21000000 (backwards when the two overlap), and starts it with r0 = 0, r1 = ~0, r2 = 0. The device tree is appended to zImage. Linux then decompresses to 0x20008000.
- **Linux**: HTC-Leo-Revival-Project/linux, branch stable, commit `17e4827` (Linux 7.1.6), with `kernel/src/` laid over it and the patches in `kernel/patches/` applied, everything built in (no modules), XZ compressed. Starnet OS is the initramfs's `/init`, with the WiFi firmware beside it at `/lib/firmware/brcm/`.
- **The kernel line** (Mozart tree): `console=ttyGS0 console=tty0 rodata=off starnet.station=<host:port> starnet.store=/dev/mmcblk0:-1048576 starnet.report=1`.

### The NBH file and the OS flash

Worked out from the Orange UK 1.30 ROM; `kernel/nbh.mjs` reads and writes it. **ROM.**

- Signed form: `R000FF\n`, 16 zero bytes, then records: block length (u32), signature length (u32), flag (u8: 1 more, 2 last), the block (64 KB but the last), its 128-byte signature. The last record has no block. Joined, the blocks are the inner image.
- Inner image: `HTCIMAGE` (one character a u32), device at 0x20 (`PD6710000`), section types at 0x40, offsets at 0xC0, lengths at 0x140, version at 0x1E0, language at 0x1F0, CID at 0x200 (`ORANG001`), sections from 0x2200. Types: 0x300 radio (25.6 MB), 0x200 bootloader (1 MB), 0x400 OS (214.8 MB), 0x380 a 71-byte radio note.
- The OS section (`D000FF`) is a sparse copy of the whole 512 MB OS flash: 818 of 2,048 blocks of 64 pages, each page 4,096 bytes plus 6 spare. Block 0 (and its copy) is the partition table, `FLPART10` records.
- Partitions, by first block: LOGO 2, BLDR 7, BSP 13, DPP 16, USP 19, SLDR1 52, SLDR2 78, **NK 104**, IMGFS 131, User 1624. Windows' kernel starts at block 104 with `ECEC` at 0x40 and runs from 0x80500000; the loader BLDR from 0x21000000.
- The generated NBH: the ROM's table and every partition before NK unchanged, the Starnet image in NK (19 of its 27 blocks; 26 are sure to be good, so it leaves room for bad ones), IMGFS and User erased, one OS section, the ROM's own device, CID and version, signatures blank (HSPL does not check them: **Source**, the HD7 project's unsigned NBHs).

### Windows Phone's file system (IMGFS)

`kernel/imgfs.mjs` reads it, all 4,669 files of the Orange UK 1.30 ROM. Directory blocks start with 0x2F5314CE; 52-byte entries (0xFFFFFEFE a module, 0xFFFFF6FE a file, 0xFFFFF6FD a module's section, 0xFFFFFEFB a long name); files in 4 KB chunks, stored or compressed with LZ77+Huffman ([MS-XCA] 2.2, "XPH"). A block the OS section leaves out (774 on that ROM) is skipped, as the flash's bad-block skipping does. The file has the full layout.

## Kernel files

| File | What |
|---|---|
| `src/arch/arm/boot/dts/qcom/qcom-qsd8250-htc-mozart.dts` | The Mozart. Every number from its ROM is marked so; the rest are the HD2's or HD7's |
| `src/arch/arm/boot/dts/qcom/qcom-qsd8250-starnet.dtsi` | What UEFI would have given: memory, ramoops, the screen reader, the MicroP's light and tilt sensor, the HD2's DS2746 gauge |
| `src/arch/arm/boot/dts/qcom/qcom-qsd8250-starnet-hd2.dts` | The HD2, for the emulator, its key matrix given Starnet OS's meanings |
| `src/arch/arm/boot/dts/qcom/qcom-qsd8250-starnet-hd2m.dts` | The HD2 tree with the Mozart's WiFi pins, charger and battery, for the `moz` test |
| `src/arch/arm/configs/starnet.config` | Merged over `qsd8250_defconfig`; the build checks every line came through |
| `src/drivers/starnet/qsd8250-bootfb.c` | Finds the screen the bootloader left lit, from the display engine, and hands it to simplefb |
| `src/drivers/starnet/microp-led-ctrl.c` | The light: `microp:green` and `microp:amber`, the HD2's command 0x51, blinking done by the chip |
| `src/drivers/starnet/microp-gsensor.c` | The tilt sensor behind the MicroP, as an accelerometer input device, read only while something has it open |
| `src/drivers/starnet/ds2746-battery.c` | The HD2's battery gauge at I2C 0x26, for the emulator |
| `src/drivers/starnet/tps65200-charger.c` | The Mozart's charger |
| `src/drivers/starnet/dex-battery.c` | The Mozart's battery readings over DEX |
| `patches/pinctrl-qsd8250-bank6.patch` | Bank 6's interrupt status at 0x104, not 0x103 |
| `patches/pinctrl-qsd8250-level.patch` | Level interrupts, and the polarity flip kept to both-edge interrupts |
| `patches/brcmfmac-2010-firmware.patch` | brcmfmac taught the 2010 firmware's dialect |
| `patches/msm-proc_comm-timeout.patch` | A 2 s limit on each wait for the radio side: the unanswered command said loudly, the kernel carrying on, its state in `/sys/module/msm_proc_comm/parameters/` (silent, answered, unanswered, first_unanswered) |
| `patches/qemu-hd2-bcm4329.patch` | qemu-hd2's BCM4329 model made to answer brcmfmac as the real chip would |
| `moz/qemu-hd2-mozart.patch` | Test stand-ins in qemu-hd2: the WiFi on pins 127 and 37, a TPS65200, a radio side answering DEX 0x8A (`-M htcleo,mozart=on`) |
| `tilt/qemu-hd2-gsensor.patch` | A BMA150 behind qemu-hd2's MicroP |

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

## Starnet OS in brief

One static ARM program (C, musl, Zig's compiler), about 126 KB, that is `/init` and the whole system. Fixed buffers, a 480 x 800 RGB565 screen (24-bit drawn too, in case the bootloader leaves one), one extra thread for the station, one for WiFi, one for sound, one for the tilt sensor.

- `os/os.c`: screens, keys, touch, settings, the light, the motor, the battery, the pull-down bar, the widget home.
- `os/wifi.c`: nl80211 spoken directly, the WPA2 (CCMP, PSK) four-way handshake, SHA1, AES key unwrap and DHCP in about 400 lines, no wpa_supplicant. Never keeps the password, only the key made from it. Refuses to install the same key twice (KRACK).
- `os/sound.c`: ALSA spoken directly; eight sounds worked out as they play.
- `os/light.c`: any LED under `/sys/class/leds` named red or amber, and green.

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

The commands are in [GUIDE.md](GUIDE.md), step 6. Ports the tools use, all on 127.0.0.1: the sandbox's phone page 8961 (its QEMU monitor 8962, stand-in station 8963, pretend-air 8964); `test.mjs` 8981; `wifi-test.mjs` 8971; `keys-test.mjs` 8941; `turn-test.mjs` 8911; `sound-test.mjs` 8951; the kernel build machine 8931. A test that fails at "it boots" may only mean another program holds its port.

The kernel build machine is Alpine Linux 3.24 for x86 in QEMU with the Windows hypervisor, 2 GB, below normal priority; its disk is `kbuild\disk.qcow2` (40 GB at most). `kbuild.mjs` serves it only what it names: the downloads, `kernel/` files, the `src` overlay as a tar, the ROM files laid in `kbuild\rom`.

## What is proved, and where

| Thing | Sandbox (QEMU virt) | qemu-hd2 | Mozart |
|---|---|---|---|
| Unlock: downgrade, RSPL, HSPL | | | **Seen** |
| The loader starting Linux, both as the SPL's raw hand-off and flashed in a NAND image | | Yes | **Seen** (flashed from the SD card under HSPL) |
| Screen found from the display engine and drawn on | | Yes (480x800, 16-bit) | **Seen** (480x800, 16-bit, at 0x2E744000) |
| Keys | Yes | Yes (the HD2's matrix) | No |
| The light | Yes (pretend lamps) | Yes (steady green, amber, off; not blinking) | No |
| The motor | Yes (a stand-in) | Yes (found) | No |
| Battery and charging | Yes (pretend files) | Yes: the HD2's gauge; and the Mozart's charger and DEX battery against stand-ins | Battery reading **Seen** (DEX). Charging **No**: no I2C clock |
| WiFi, joining and reaching a station | Yes (WPA2 against real hostapd) | Yes (open network; the Mozart's own firmware; the Mozart's pins against stand-ins) | **No**: its SD controller has no clock |
| Tilt sensor and auto-rotate | Yes (a stand-in) | Yes (a stand-in behind the MicroP) | No |
| Touch | Yes (QEMU's tablet) | No driver | No driver |
| Sound | Yes (the PC's speakers, or files in the tests) | No driver | No driver |
| The SIM | No | No | No |

The stand-ins in qemu-hd2 were made from the same reading of the ROM and the datasheet as the drivers. A pass shows the drivers do what was intended, not that the phone behaves the same.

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

## What only the phone can prove

What the first start was planned to answer, in order (answered above for 1 to 4):

1. **Does it start at all?** The Mozart's SPL accepting the image; its radio side answering proc_comm for the clocks. A dark screen points here first.
2. **Does it charge?** `charger chip TPS65200` in the log, then `charger: charging (limit 500 mA ...)` within 30 s of a cable going in, and the battery not falling.
3. **Does the battery read?** `battery over DEX: ... mV`, sane against Windows' own figure just before; the current turning when the cable goes in.
4. **Does WiFi come up?** `mmc1: new SDIO card` (power pin and slot right), brcmfmac's firmware line (the 2010 firmware talks), a scan and a join (interrupt pin right).
5. A night on the cable: the charge ending and starting again; whether 500 mA from a PC gains on a phone with its screen on.

Also: the tilt sensor's chip id line (`tilt sensor behind the MicroP, chip id 0x..`), which SD controller finds the hidden card, whether 0x27A00000 to 0x28000000 is rightly kept out, the light (0x51 or not), which camera pin is the half press, the motor.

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

1. **The clocks, set by the kernel itself** (above, "The first start on the phone"): the Mozart's radio side refuses them. Read Windows' clock code in the ROM for the registers at 0xA8600000; first I2C, the two SD controllers and USB. Then a second start: charging, WiFi, USB and the card should come up. Also: report the radio side's yes and no separately, and name which of radio, join or server is missing.
2. **Touch**: the touch chip's interrupt and reset pins, from the ROM's `8K_touchpdd_res.dll`; then Linux's `atmel_mxt_ts` or `cyttsp`.
3. **A first-start page in Starnet OS** listing the chips on each I2C bus and which pin changes as each key is pressed, so the phone itself tells the rest.
4. **The hidden card**: wipe Windows Phone's lock with the SD standard's forced erase (CMD42), so settings and updates have somewhere to live.
5. **Updates over WiFi**: Starnet OS fetched from the station; a newer kernel started by kexec.
6. **Sound and the SIM**: the radio link (SMD and its RPC) and the DSP, which the 2011 Android kernels for these phones had and the Leo kernel has not. Try in qemu-hd2 first: it emulates the HD2's DSP and a GSM modem.
7. **Bluetooth and sleep.** Nobody has deep sleep working on this chip under modern Linux.

**Offered upstream** (not yet sent): the two pin driver fixes, 10 and 12 above, belong in the Leo Revival Project's kernel.

## Sources

- HTC-Leo-Revival-Project on GitHub: `linux` (branch stable), `qemu-hd2`, `HtcLeoPkg`, `HTC-HD7-Internals`.
- akprof2000/htc-hd2-postmarketos (the 2011 HD2 kernel; its sound driver), arjan/nerves_system_bravo (the HTC Desire), MakrSas/wp7-happ (native code on an HD7 on 7.8).
- TI's TPS65200 datasheet, SLVSA48A.
- Microsoft's [MS-XCA] specification, for IMGFS's compression.
- XDA Developers, Habr and gsmx.pl threads on the Mozart's unlock (see [GUIDE.md](GUIDE.md)).
