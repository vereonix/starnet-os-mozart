# The guide: unlocking the HTC 7 Mozart, then building our kernel and OS

What we did on one phone, an Orange UK HTC 7 Mozart (T8698, board PD67100), in December 2026, in the order we did it. Steps 1 to 5 were done on that phone and worked. Step 6 runs on a PC. **Step 7, flashing our own system, has not been done yet**: it is written as planned, and marked so.

> **This can brick your phone.** A flash that loses power part way, or RSPL or HSPL run on the wrong bootloader, can leave it dead. Three old sources warn that RSPL or HSPL on a 4.x or 5.x bootloader bricks it. Read the whole of a step before you start it. One phone's record is not a promise for yours.

## What you need

- The phone, with a **good battery charged well over half**. Ours is 16 years old; we tested it first. Flashing on a weak battery is a way to kill the phone.
- A Windows PC. Ours runs Windows 11. The unlock tool is from 2011 and asks for Windows 7, Vista or XP, but ran on Windows 11 for us.
- For the downgrade (step 2 only): a **powered USB OTG Y cable**, a **USB card reader** and an **SD card** for it (ours was 2 GB). See step 2 for why not a USB stick.
- 7-Zip, to unpack the ROM.

## Step 1: read the bootloader (changes nothing)

1. Switch the phone off.
2. Hold **VOLUME DOWN** only, then press and hold **POWER**, until a screen of red, green and blue bands comes up.
3. Photograph it. You need two lines: the board (`PD67100` on ours) and the bootloader, the line starting `SPL-`.
4. Take the battery out to leave.

> **Never hold both volume keys while you power on.** VOLUME UP + VOLUME DOWN + POWER is the hard reset on HTC phones of this family: it erases everything.

![Our bootloader before anything: SPL-4.6.2250.0 MNG, locked, and the bar saying Serial](docs/images/phone-0-spl-4.6-locked.webp)

What ours said, and what it means:

| Line | Means |
|---|---|
| `PD67100 SS-BC (4K)` | The Mozart's board, 4K flash pages |
| `SPL-4.6.2250.0(129193) MNG` | HTC's Mango bootloader, **locked**. A 4.x (or 5.x) must go down to a 1.x before RSPL or HSPL, never be unlocked as it is |
| `MicroP(LED) 0x07` | The small helper chip that drives the light and some sensors, version 7, the same kind as the HD2's |
| `TOUCH C1(v69)` | The touch controller and its firmware |
| `SD SANDISK 7580MB` | The hidden SD card inside the phone, which Windows Phone locks to itself |

If yours already says `SPL-1.x`, skip step 2.

## Step 2: the downgrade, SPL 4.x to 1.x

The idea: the locked bootloader still accepts an **older ROM signed by HTC for the same phone and operator**. That ROM carries an old bootloader, which can then be unlocked.

### The ROM

Our phone's code says ORG-GB, Orange UK. We used Orange UK's own ROM **1.30.061.01**, from the archive.org item `htc-mozart-stock-ruu` (it also has Orange 1.20, 1.22 and 1.24, other operators', and HTC Europe's `401` ROMs). The file is about 205 MB:

- `HTC_Mozart_T8698_OrangeUK_ROM_1.30.061.01...exe`, sha1 `558b2050b915ef862121d22976ffe97e5612c3db`, the same as archive.org lists.
- Unpack it with 7-Zip. Inside are `RUU_signed.nbh` (242 MB) and `SPL_signed.nbh` (27 MB). We used `RUU_signed.nbh`.

Pick the ROM for **your phone's own operator** (read its code off the phone, or off the ROM's name). An operator phone probably needs its operator's ROM, and a Europe `401` ROM probably fits only an HTC Europe phone: that is our reading of the old guides, not something we tested.

### The cable

The phone's bootloader can read a ROM from a USB drive, if the drive is powered from somewhere else. A powered OTG Y cable does this: two USB sockets joined wire for wire, and a plug that gives them power only. The drive goes in one socket, the phone's own cable in the other, and the power plug in a PC or a charger. The PC only gives power here: the phone talks to the drive.

### An SD card in a card reader, not a USB stick

- **What failed**: a 30 GB USB stick, FAT32, with the ROM on it and checked byte for byte. The phone said "Enter USB Host Mode", then **"Loading" all night**, and by morning was back in Windows Phone with nothing written. An old guide says a hang there means the phone cannot read the drive, and that most flash drives do not work.
- **Too small**: an old 128 MB drive (119 MB usable). The ROM file is 242 MB.
- **What worked**: an **SD card through a USB card reader** (an adaptor), on the same Y cable. Ours was a **2 GB** SD card, formatted FAT32, in a plain Fujifilm reader. An SD card through a reader was fine where the big USB stick was not. We tried only that 2 GB card this way, so we cannot say whether a bigger SD card works too.

![The 128 MB drive: too small for the 242 MB ROM](docs/images/drive-too-small-119mb.png)

### Doing it

1. Format the card FAT32. Copy `RUU_signed.nbh` onto it and rename it **`MOZAIMG.nbh`**. Check the copy (compare the sha1 of the two).
2. Put the card in the reader, and the reader in the Y cable. Plug the power end in.
3. Phone off. Hold **VOLUME DOWN** and **CAMERA**, then press **POWER**. A white screen says **"Enter USB Host Mode.."**.
4. Plug the phone into the Y cable. Ours sat on that screen with the reader's light dark for a while; then the light came on and the phone began by itself.
5. It checks and writes each part: `RADIO - OK`, `BOOTLOADER - OK`, then `OS` and `RCUST`, "Update In Progress...". It restarts once in the middle. **Touch nothing** until it says **"UPDATE SUCCESS"**.

This **wipes the phone**. Save what you want first.

After it, our bootloader screen said **`SPL-1.30.2250.1(117854)`**, with no `MNG`: the kind that can be unlocked. **No goldcard was needed** on ours. Old guides describe a goldcard (a card patched with GoldCardTool); some say a stick needs it and some say not. We did not use one.

![Enter USB Host Mode, the card reader on the Y cable](docs/images/phone-1-usb-host-mode.webp)
![RADIO - OK, BOOTLOADER - OK, Update In Progress](docs/images/phone-2-downgrade-flashing.webp)

## Step 3: the HTC USB Sync driver (the bootloader says "Serial")

Plug the phone into the PC while it is on its bootloader screen (VOLUME DOWN + POWER). The bar at the bottom of ours said **Serial**, and Windows had no driver for it: Device Manager showed USB `0BB4:00CE`, "Qualcomm CDMA Technologies MSM", problem code 28. The unlock tool cannot reach the phone like that.

Windows Update has the driver: **"Microsoft Corporation - Other hardware - HTC USB Sync"**. Windows Settings did not list it among the optional updates on our PC, but Windows Update offers it when asked directly. `tools/windows/Setup-Handset-Driver.ps1` asks for exactly that driver (and the two Windows Phone drivers for the phone when it is running normally, USB `045E:04EC`) and installs nothing else. Run it in a PowerShell window opened as Administrator, with the phone plugged in:

```
powershell -NoProfile -ExecutionPolicy Bypass -File Setup-Handset-Driver.ps1
```

`-CheckOnly` looks and installs nothing. After the install the device shows **HTC USB Sync** (class WCEUSBS) with no problem, and **the bar on the phone says USB**.

The same script, run with the phone on and working normally, put on the two Windows Phone drivers (its USB serial number is covered here). These are not needed for flashing:

![The script installing the two Windows Phone drivers](docs/images/driver-1-windows-phone-drivers.png)

![The bootloader screen saying Serial, before the driver](docs/images/phone-3-spl-1.30-serial.webp)

## Step 4: RSPL, the safe test

RSPL is the unlocked bootloader **in RAM only**: the next restart brings the old one back. If RSPL fails, nothing is lost. If it works, HSPL should too.

**The tool**: the Dark Forces Team's RSPL and HSPL tool for first-generation HTC Windows Phones, `DFT_XSPL_WP7FG2.rar` (3.6 MB), attached to Cotulla's post on XDA Developers, "[DFT][UPDATED #3] HSPL/RSPL for HTC WP7 first generation". XDA would not let us fetch it automatically; open the thread in a browser. Our copy's sha1 is `e700e7f8dbf9a8a2c941ca97f62bf2a47db06ee2`, and its readme says revision 2 (18 Aug 2011), though the post speaks of revision 3. We found no second copy to compare it with. Windows Defender found nothing in it. Its two programs, `DFT_RSPL_WP7FG2_LAUNCH.exe` and `DFT_HSPL_WP7FG2_INSTALL.exe`, are one and the same file: its name decides what it does.

1. Phone on its bootloader screen, plugged in, the bar saying **USB**.
2. Run `DFT_RSPL_WP7FG2_LAUNCH.exe` **as Administrator**. Its pages: Readme (it lists "HTC Mozart (HD3, T8697, T8698, T8699)"), Requirements, Connect, Select, Installation, Result.
3. Requirements asks for Windows Mobile Device Center on Windows 7. It was already running on our Windows 11 PC (`wmdc.exe`); we cannot say whether it is needed.
4. Select: it said "Detected: HTC Mozart". Pick **your** SPL version as the screen shows it: **1.30** for us.
5. The phone should restart into RSPL. Its screen then says **`RSPL1.32.2250.1(119496)`** and **`CotullaRSPL 0x07`** where the MicroP line was.

**Our first try halted on a black screen**, the cable still in. The tool's own Select page says this happens: "Sometimes device halts on SPL screen or on black screen, in this case reset it and try again." We took the battery out, put it back, went to the bootloader screen again and ran it again. **The second try worked.**

![The tool's list of phones](docs/images/dft-02-rspl-supported-phones.png)
![Its requirements](docs/images/dft-03-rspl-requirements.png)
![Select: Detected HTC Mozart, version 1.30](docs/images/dft-04-rspl-select-1.30.png)
![Launch successfully completed](docs/images/dft-05-rspl-done.png)
![RSPL1.32 and CotullaRSPL on the phone](docs/images/phone-4-rspl-1.32.webp)

## Step 5: HSPL, the unlock for good

1. Charge the battery. Ours had gone flat after RSPL.
2. Run RSPL again first (step 4). We did.
3. Run `DFT_HSPL_WP7FG2_INSTALL.exe` **as Administrator**. Its Select page offers `1.32 - HSPL` and `1.32 - OSPL`. **OSPL is HTC's own locked bootloader**, there for undoing HSPL. Pick **`1.32 - HSPL`**. (In our screenshot the mouse happens to be over OSPL; HSPL is what we chose.)
4. The bootloader screen should say **`HSPL1.32.2250.1(119496)`** and **`CotullaHSPL 0x07`**.
5. Check it stays: battery out, battery in, VOLUME DOWN + POWER. Ours still said HSPL.

![The HSPL tool's choices](docs/images/dft-07-hspl-select.png)
![HSPL1.32 and CotullaHSPL on the phone](docs/images/phone-5-hspl-1.32.webp)

With HSPL on, the bootloader will flash an unsigned OS image, and VOLUME DOWN + POWER always reaches it, whatever the OS part holds.

## Step 6: building the kernel and Starnet OS (a PC, no phone)

Everything here runs on one Windows PC, with Node 24 and no npm packages. The scripts expect their tools in `C:\StarnetOS-tools` (set `STARNET_OS_TOOLS` for another folder).

### The tools, and where each goes

| What | Version we used | Where the scripts look |
|---|---|---|
| Node.js | 24 | on the PATH |
| Zig (the C compiler for Starnet OS) | 0.17.1 | `zig\<its folder>\zig.exe` |
| QEMU for Windows | 11.1 | `qemu\qemu-system-arm.exe`, `qemu-system-x86_64.exe`, `qemu-img.exe` |
| Alpine Linux's `linux-virt` kernel for ARM (the sandbox's) | 6.18.66 | `alpine-kernel\boot\vmlinuz-virt` and its `lib\modules` |
| Alpine's `linux-lts` kernel for ARM (the sandbox with pretend WiFi) | | `alpine-lts\boot\vmlinuz-lts` and its `lib\modules` |
| Alpine's `hostapd` for ARM and its libraries (a real access point inside the sandbox) | | `alpine-ap\usr\sbin\hostapd` and the libraries `sandbox/build.mjs` names |
| Alpine's `linux-virt` kernel for x86 (the build machine's) | 6.18.66 | `kbuild\vmkernel\boot\vmlinuz-virt` and its `lib\modules` |
| Alpine mini root filesystem, x86_64 | 3.24.4 | `kbuild\dl\alpine\alpine-minirootfs-3.24.4-x86_64.tar.gz` |
| HTC-Leo-Revival-Project/linux, branch stable, commit `17e4827` (Linux 7.1.6) | GitHub's archive of that commit | `kbuild\dl\leo-linux\leo-linux-17e4827.tar.gz` |
| HTC-Leo-Revival-Project/qemu-hd2, commit `bb53b5b` | GitHub's archive of that commit | `kbuild\dl\qemu-hd2\qemu-hd2-bb53b5b.tar.gz` |
| QEMU's keycodemapdb, commit `f5772a6` (qemu-hd2's configure wants it and GitHub's archive leaves it out) | | `kbuild\dl\keycodemapdb\keycodemapdb-f5772a6.tar.gz` |

The build machine also needs the **Windows Hypervisor Platform** (QEMU's `-accel whpx`), and the internet once: `kbuild.mjs setup` installs about 126 Alpine packages (182 MB: the ARM cross compiler, make, dtc and the rest) on its own disk.

### Starnet OS in its sandbox

```
node sandbox/build.mjs                     Starnet OS (one static ARM program, about 126 KB) and the boot images
node sandbox/sandbox.mjs --open            the phone on a web page at http://localhost:8961, against the stand-in station
node sandbox/sandbox.mjs --wifi --open     with pretend WiFi radios and a real access point inside
node sandbox/test.mjs                      the screen and keys, 45 checks
node sandbox/wifi-test.mjs                 joining WiFi, 21 checks
node sandbox/keys-test.mjs                 every button's job and the motor, 27 checks
node sandbox/turn-test.mjs                 the screen turned round, 22 checks
node sandbox/sound-test.mjs                sound and the light, 58 checks, about six minutes
```

The sandbox is QEMU's generic ARM board (a Cortex-A7), not the Mozart. It proves the OS, not the phone's drivers or speed. In the pretend WiFi, the network "Starnet Test" has the password `starnet123`.

![Starnet OS in the sandbox, its widget home with no WiFi yet](docs/images/sandbox-2-widget-home.png)

### The Mozart's WiFi firmware, from your own ROM

The kernel carries the WiFi chip's firmware and settings from the phone's own ROM. They are Broadcom's and HTC's, so they are not in this repo. Take them from the same ROM you used in step 2:

```
node kernel/nbh.mjs extract RUU_signed.nbh parts            the ROM's parts: parts\os.bin, spl.bin, radio.bin ...
node kernel/imgfs.mjs extract parts/os.bin imgfs rtecdc     Windows Phone's file system: rtecdc1.bin, the firmware
node kernel/imgfs.mjs extract parts/os.bin imgfs nvram      nvram.txt, the radio settings for this board
```

Then copy `rtecdc1.bin` to `C:\StarnetOS-tools\kbuild\rom\brcmfmac4329-sdio.bin`, and `nvram.txt` to `kbuild\rom\brcmfmac4329-sdio.txt` **with its carriage returns taken out** (Linux reads it line by line). Ours: `rtecdc1.bin` 257,486 bytes, version 4.218.234.4 of 28 June 2010; `nvram.txt` 787 bytes, boardtype 0x4b9.

### The kernel

```
node kernel/kbuild.mjs setup      once: formats the build machine's disk, installs Alpine and the tools
node kernel/kbuild.mjs kernel     about 7 minutes from clean, 30 s after a small change
node kernel/kbuild.mjs hd2        builds qemu-hd2 once, then boots our kernel in it two ways
node kernel/kbuild.mjs moz        boots it with stand-ins for the Mozart's charger, battery and WiFi pins: 29 checks
node kernel/kbuild.mjs tilt       boots it with a stand-in tilt sensor: 16 checks
node kernel/kbuild.mjs dark       the marks on a dark screen, a radio side that does not answer, a built-in network: 17 checks
```

What comes back is in `C:\StarnetOS-tools\kbuild\out`: `starnet-mozart.bin` (for the phone), `starnet-hd2.bin` (for the emulator), the device trees, the config, `System.map` and the build's log, and the emulator's screen as pictures. The build machine runs at below normal priority and in 2 GB, so the PC stays usable.

The `moz` job's own pictures: Starnet OS in qemu-hd2 with the Mozart's charger and battery stand-ins, charging, then full. The three small lines at the foot are what the charger, the battery and the radio side answered (`starnet.report=1`):

![Charging 74%, in the emulator](docs/images/emu-1-mozart-charging.png)
![Battery full, in the emulator](docs/images/emu-2-mozart-full.png)

Before building the kernel, set the station's address in `kernel/src/arch/arm/boot/dts/qcom/qcom-qsd8250-htc-mozart.dts` (`starnet.station=`), or leave it: Starnet OS runs without a station and says it is not linked.

## Step 7: our system on the phone (planned, NOT done)

> **Nobody has done this step yet.** It is how we mean to do it. What only the phone can show is listed in [AGENTS.md](AGENTS.md), "What only the phone can prove".

**WiFi with no touch screen.** There is no touch driver yet, so nobody can type a WiFi password on the phone. A network can be built into the image instead: `node kernel/wifi-block.mjs make` takes the network's name and password on two lines of its input and writes a 512-byte block to `C:\StarnetOS-tools\kbuild\secret\wifi.blk`, holding the name and the key WPA2 makes from the password (never the password itself). The next `kbuild.mjs kernel` lays it into the image. The phone's WiFi is 2.4 GHz only and joins WPA2 (AES) or open networks. **That key lets anyone join your network: never share a kernel or NBH built with it.**

**The file.** `kernel/nbh.mjs pack` takes the stock ROM, keeps its partition table and every partition before the kernel (the boot and update loaders), puts `starnet-mozart.bin` where Windows' kernel (NK) was, leaves the Windows file system and user store erased, and packs it as an unsigned NBH with only the OS part: no radio, no bootloader. HSPL does not check the signatures.

```
node kernel/nbh.mjs pack RUU_signed.nbh starnet-mozart.bin starnet-mozart.nbh
```

It reads the new file back and checks every block. Ours is 19,477,232 bytes; the image takes 19 of NK's 27 blocks.

**The way on, first try.** The same as step 2: the file named `MOZAIMG.nbh` on the 2 GB card, the reader on the Y cable, VOLUME DOWN + CAMERA + POWER. The hardware path is proved by the downgrade; whether HSPL takes an unsigned file this way is not. The bootloader checks each part before it writes, so a refusal should leave Windows as it was (our inference). **Second try**: from the PC over USB, with `ROMUpdateUtility.exe` from the stock ROM's folder, or the Mozart Advanced RUU.

**The way back to Windows.** Our file never touches the bootloader, so VOLUME DOWN + POWER always reaches it. Flash the stock ROM again from the card as in step 2. If HSPL refuses a stock file (one old guide says a stock flash over HSPL can stop on a hardware ID mismatch), first put HTC's bootloader back with the DFT tool's `1.32 - OSPL`, then the stock ROM. HSPL can go on again afterwards.

**If the screen stays dark**, count the white strips across its top: our loader and kernel paint one at each stage before there is any text. What each count means is in [AGENTS.md](AGENTS.md), "If the screen stays dark". If it starts, the foot of the lock screen says what the charger, the battery and the radio side answered: photograph it.

**Never flash a package with a bootloader inside it over HSPL** (`SPL_signed.nbh`, for example): old guides say it loses HSPL or worse.

## Sources

- XDA Developers: Cotulla's DFT thread for HSPL and RSPL on first-generation HTC Windows Phones; the Mozart bootloader mode thread; the SPL downgrade after Mango thread. Open them in a browser.
- Habr, "Mozart 7.8" (Dec 2012): the goldcard way and the Mango brick warning.
- A Polish Mozart unlock guide (gsmx.pl, 2012), and Kr3i0s's XDA tutorial (done on an HTC 7 Pro).
- archive.org: `htc-mozart-stock-ruu` (37 stock ROMs), `dynamics-2.2-mozart-western` (a custom ROM with `MozartAdvancedRUU-1.0.3.exe`).
- TI's datasheet for the TPS65200 (SLVSA48A), for the charger.
