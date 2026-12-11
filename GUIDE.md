# Guide: unlocking the HTC 7 Mozart, then building and installing the kernel and Starnet OS

This guide follows the order of work on one test phone: an Orange UK HTC 7 Mozart (T8698, board PD67100), unlocked in December 2026. Steps 1 to 5 were carried out on that phone and worked. Step 6 runs on a PC. **Step 7, putting Starnet OS on the phone, has been carried out** (5 to 11 December 2026): the bootloader took the file from the SD card each time and Starnet OS started, and since 9 December new kernels go into the phone's flash over USB or WiFi with no card. What worked and what did not is in [AGENTS.md](AGENTS.md), from "The first start on the phone" on.

> **This can brick your phone.** A flash interrupted by power loss, or RSPL or HSPL run on the wrong bootloader, can leave it unusable. Three separate sources warn that RSPL or HSPL on a 4.x or 5.x bootloader bricks the phone. Read each step in full before starting it. Results from one phone are not a guarantee for another.

## Requirements

- The phone, with a **healthy battery charged well over half**. The test phone's battery was 16 years old and was checked first. Flashing on a weak battery risks killing the phone.
- A Windows PC. The unlock tool dates from 2011 and asks for Windows 7, Vista or XP; it worked on Windows 11.
- For the downgrade (step 2 only): a **powered USB OTG Y cable**, a **USB card reader** and an **SD card** (2 GB was used). Step 2 explains why not a USB stick.
- 7-Zip, to unpack the ROM.

## Step 1: read the bootloader version (changes nothing)

1. Switch the phone off.
2. Hold **VOLUME DOWN** only, then press and hold **POWER**, until a screen of red, green and blue bands appears.
3. Photograph it. Two lines matter: the board (`PD67100`) and the bootloader, the line starting `SPL-`.
4. Remove the battery to leave this screen.

> **Never hold both volume keys while powering on.** VOLUME UP + VOLUME DOWN + POWER is the hard reset on HTC phones of this family: it erases everything.

![The bootloader before the downgrade: SPL-4.6.2250.0 MNG, locked, the bar showing Serial](docs/images/phone-0-spl-4.6-locked.webp)

What the test phone showed, and what each line means:

| Line | Meaning |
|---|---|
| `PD67100 SS-BC (4K)` | The Mozart board, 4K flash pages |
| `SPL-4.6.2250.0(129193) MNG` | HTC's Mango bootloader, **locked**. A 4.x (or 5.x) bootloader must be downgraded to 1.x before RSPL or HSPL, never unlocked directly |
| `MicroP(LED) 0x07` | The helper chip that drives the notification light and some sensors, version 7, the same type as the HD2's |
| `TOUCH C1(v69)` | The touch controller and its firmware |
| `SD SANDISK 7580MB` | The internal SD card, which Windows Phone locks to the phone |

If the phone already shows `SPL-1.x`, skip step 2.

## Step 2: downgrade the bootloader, SPL 4.x to 1.x

The locked bootloader still accepts an **older ROM signed by HTC for the same phone and operator**. That ROM carries an older bootloader, which can then be unlocked.

### The ROM

The test phone's operator code is ORG-GB, Orange UK. It was flashed with Orange UK's own ROM **1.30.061.01**, from the archive.org item `htc-mozart-stock-ruu` (which also holds Orange 1.20, 1.22 and 1.24, other operators' ROMs, and HTC Europe's `401` ROMs). The download is about 205 MB:

- `HTC_Mozart_T8698_OrangeUK_ROM_1.30.061.01...exe`, sha1 `558b2050b915ef862121d22976ffe97e5612c3db`, matching archive.org's listing.
- Unpack it with 7-Zip. It contains `RUU_signed.nbh` (242 MB) and `SPL_signed.nbh` (27 MB). Use `RUU_signed.nbh`.

Choose the ROM for **your phone's own operator** (its code is on the phone, and in the ROM's name). Old guides suggest an operator phone needs its operator's ROM, and that a Europe `401` ROM fits only an HTC Europe phone. That has not been tested here.

### The cable

The bootloader can read a ROM from a USB drive, provided the drive is powered separately. A powered OTG Y cable does this: two USB sockets wired straight through, plus a plug that supplies power only. The drive goes in one socket, the phone's cable in the other, and the power plug into a PC or charger. The PC only supplies power; the phone reads the drive directly.

### Use an SD card in a card reader, not a USB stick

- **Failed**: a 30 GB USB stick, FAT32, with the ROM copied and verified byte for byte. The phone showed "Enter USB Host Mode", then **"Loading" all night**, and by morning had returned to Windows Phone with nothing written. An old guide says a hang at that point means the phone cannot read the drive, and that most flash drives do not work.
- **Too small**: a 128 MB drive (119 MB usable). The ROM file is 242 MB.
- **Worked**: a **2 GB SD card** formatted FAT32, in a basic USB card reader, on the same Y cable. Larger SD cards have not been tested.

![A 128 MB drive: too small for the 242 MB ROM](docs/images/drive-too-small-119mb.png)

### Procedure

1. Format the card FAT32. Copy `RUU_signed.nbh` onto it and rename it **`MOZAIMG.nbh`**. Verify the copy (compare the two sha1 hashes).
2. Put the card in the reader and the reader in the Y cable. Connect the power plug.
3. With the phone off, hold **VOLUME DOWN** and **CAMERA**, then press **POWER**. A white screen shows **"Enter USB Host Mode.."**.
4. Connect the phone to the Y cable. The reader's light may stay off for a while before the phone starts reading.
5. The phone checks and writes each part: `RADIO - OK`, `BOOTLOADER - OK`, then `OS` and `RCUST`, "Update In Progress...". It restarts once part way. **Do not touch it** until it shows **"UPDATE SUCCESS"**.

This **erases the phone**. Back up anything you want first.

Afterwards the bootloader shows **`SPL-1.30.2250.1(117854)`**, without `MNG`: a version that can be unlocked. **No goldcard was needed.** Old guides describe a goldcard (an SD card patched with GoldCardTool) and disagree on whether it is required.

![Enter USB Host Mode, with the card reader on the Y cable](docs/images/phone-1-usb-host-mode.webp)
![RADIO - OK, BOOTLOADER - OK, Update In Progress](docs/images/phone-2-downgrade-flashing.webp)

## Step 3: install the HTC USB Sync driver (if the bootloader shows "Serial")

Connect the phone to the PC while it shows the bootloader screen (VOLUME DOWN + POWER). If the bar at the bottom says **Serial**, Windows has no driver for it: Device Manager shows USB `0BB4:00CE`, "Qualcomm CDMA Technologies MSM", problem code 28. The unlock tool cannot reach the phone in this state.

Windows Update provides the driver: **"Microsoft Corporation - Other hardware - HTC USB Sync"**. Windows Settings may not list it under optional updates, but Windows Update offers it when queried directly. `tools/windows/Setup-Handset-Driver.ps1` requests exactly that driver (and the two Windows Phone drivers used when the phone runs normally, USB `045E:04EC`) and installs nothing else. Run it from a PowerShell window opened as Administrator, with the phone connected:

```
powershell -NoProfile -ExecutionPolicy Bypass -File Setup-Handset-Driver.ps1
```

`-CheckOnly` reports without installing. Once installed, the device appears as **HTC USB Sync** (class WCEUSBS) and **the phone's bar shows USB**.

![The bootloader screen showing Serial, before the driver](docs/images/phone-3-spl-1.30-serial.webp)

Run with the phone switched on normally, the same script installs the two Windows Phone drivers (the phone's USB serial number is masked here). These are not needed for flashing:

![The script installing the two Windows Phone drivers](docs/images/driver-1-windows-phone-drivers.png)

## Step 4: RSPL, the safe test

RSPL is an unlocked bootloader that lives **in RAM only**: the next restart restores the original. If RSPL fails, nothing is lost; if it works, HSPL should too.

**The tool**: the Dark Forces Team's RSPL and HSPL tool for first-generation HTC Windows Phones, `DFT_XSPL_WP7FG2.rar` (3.6 MB), attached to Cotulla's post on XDA Developers, "[DFT][UPDATED #3] HSPL/RSPL for HTC WP7 first generation". XDA blocks automated downloads; open the thread in a browser. The copy used here has sha1 `e700e7f8dbf9a8a2c941ca97f62bf2a47db06ee2`; its readme says revision 2 (18 Aug 2011), though the post refers to revision 3. No second copy was found to compare against. Windows Defender reported nothing. Its two programs, `DFT_RSPL_WP7FG2_LAUNCH.exe` and `DFT_HSPL_WP7FG2_INSTALL.exe`, are the same file: the file name selects the mode.

1. Put the phone on its bootloader screen, connected, with the bar showing **USB**.
2. Run `DFT_RSPL_WP7FG2_LAUNCH.exe` **as Administrator**. Its pages: Readme (listing "HTC Mozart (HD3, T8697, T8698, T8699)"), Requirements, Connect, Select, Installation, Result.
3. Requirements asks for Windows Mobile Device Center on Windows 7. It was already running on the Windows 11 PC used (`wmdc.exe`), so whether it is required is unknown.
4. Select shows "Detected: HTC Mozart". Choose the SPL version the phone shows: **1.30** here.
5. The phone restarts into RSPL. The screen then shows **`RSPL1.32.2250.1(119496)`** and **`CotullaRSPL 0x07`** in place of the MicroP line.

**The first attempt halted on a black screen**, with the cable still connected. The tool's Select page warns of this: "Sometimes device halts on SPL screen or on black screen, in this case reset it and try again." Remove the battery, refit it, return to the bootloader screen and run the tool again. **The second attempt worked.**

![The tool's list of supported phones](docs/images/dft-02-rspl-supported-phones.png)
![Requirements](docs/images/dft-03-rspl-requirements.png)
![Select: Detected HTC Mozart, version 1.30](docs/images/dft-04-rspl-select-1.30.png)
![Launch successfully completed](docs/images/dft-05-rspl-done.png)
![RSPL1.32 and CotullaRSPL on the phone](docs/images/phone-4-rspl-1.32.webp)

## Step 5: HSPL, the permanent unlock

1. Charge the battery. (On the test phone it ran flat after RSPL.)
2. Run RSPL again first (step 4).
3. Run `DFT_HSPL_WP7FG2_INSTALL.exe` **as Administrator**. Its Select page offers `1.32 - HSPL` and `1.32 - OSPL`. **OSPL is HTC's original locked bootloader**, provided for undoing HSPL. Choose **`1.32 - HSPL`**. (In the screenshot the pointer happens to rest on OSPL; HSPL was selected.)
4. The bootloader screen shows **`HSPL1.32.2250.1(119496)`** and **`CotullaHSPL 0x07`**.
5. Confirm it persists: remove and refit the battery, then VOLUME DOWN + POWER. It should still show HSPL.

![The HSPL tool's options](docs/images/dft-07-hspl-select.png)
![HSPL1.32 and CotullaHSPL on the phone](docs/images/phone-5-hspl-1.32.webp)

With HSPL installed, the bootloader accepts an unsigned OS image, and VOLUME DOWN + POWER always reaches it, whatever the OS partition contains.

## Step 6: build the kernel and Starnet OS (PC only)

Everything runs on one Windows PC with Node 24 and no npm packages. The scripts expect their tools in `C:\StarnetOS-tools` (set `STARNET_OS_TOOLS` for another folder).

### Tools and locations

| Tool | Version used | Expected location |
|---|---|---|
| Node.js | 24 | on the PATH |
| Zig (the C compiler for Starnet OS) | 0.17.1 | `zig\<its folder>\zig.exe` |
| QEMU for Windows | 11.1 | `qemu\qemu-system-arm.exe`, `qemu-system-x86_64.exe`, `qemu-img.exe` |
| Alpine Linux `linux-virt` kernel, ARM (sandbox) | 6.18.66 | `alpine-kernel\boot\vmlinuz-virt` and its `lib\modules` |
| Alpine Linux `linux-lts` kernel, ARM (sandbox with emulated WiFi) | | `alpine-lts\boot\vmlinuz-lts` and its `lib\modules` |
| Alpine Linux `hostapd` for ARM and its libraries (an access point inside the sandbox) | | `alpine-ap\usr\sbin\hostapd` and the libraries `sandbox/build.mjs` lists |
| Alpine Linux `linux-virt` kernel, x86 (build machine) | 6.18.66 | `kbuild\vmkernel\boot\vmlinuz-virt` and its `lib\modules` |
| Alpine mini root filesystem, x86_64 | 3.24.4 | `kbuild\dl\alpine\alpine-minirootfs-3.24.4-x86_64.tar.gz` |
| HTC-Leo-Revival-Project/linux, branch stable, commit `17e4827` (Linux 7.1.6) | GitHub archive of that commit | `kbuild\dl\leo-linux\leo-linux-17e4827.tar.gz` |
| HTC-Leo-Revival-Project/qemu-hd2, commit `bb53b5b` | GitHub archive of that commit | `kbuild\dl\qemu-hd2\qemu-hd2-bb53b5b.tar.gz` |
| QEMU keycodemapdb, commit `f5772a6` (required by qemu-hd2's configure; missing from GitHub's archive) | | `kbuild\dl\keycodemapdb\keycodemapdb-f5772a6.tar.gz` |

The build machine also needs the **Windows Hypervisor Platform** (QEMU's `-accel whpx`) and internet access once: `kbuild.mjs setup` installs about 126 Alpine packages (182 MB: the ARM cross compiler, make, dtc and others) on its own disk.

### Starnet OS in its sandbox

```
node sandbox/build.mjs                     build Starnet OS (one static ARM program, about 270 KB) and the boot images
node sandbox/sandbox.mjs --open            run the phone in a browser at http://localhost:8961, with the stand-in server
node sandbox/sandbox.mjs --wifi --open     the same with emulated WiFi radios and a real access point
node sandbox/test.mjs                      screens, keys and touch
node sandbox/wifi-test.mjs                 WiFi
node sandbox/keys-test.mjs                 button assignments and vibration
node sandbox/turn-test.mjs                 the screen turned upside down
node sandbox/land-test.mjs                 the screen on its side, controls on the face-button side
node sandbox/train-test.mjs                the touch training page
node sandbox/cable-test.mjs                the cable, over its USB and WiFi stand-ins
node sandbox/sound-test.mjs                sound and the light, about six minutes
```

The eight test files held 226 checks on 11 December 2026, and all passed. The sandbox is QEMU's generic ARM board (Cortex-A7), not the Mozart: it tests the OS, not the phone's drivers or performance, and a pass there was never taken to mean anything worked on the phone. In the emulated WiFi, the network "Starnet Test" has the password `starnet123`.

![Starnet OS in the sandbox: the home screen before joining WiFi](docs/images/sandbox-2-widget-home.png)

### The WiFi firmware, from your own ROM

The kernel includes the WiFi chip's firmware and board settings from the phone's own ROM. These belong to Broadcom and HTC and are not in this repository. Extract them from the ROM used in step 2:

```
node kernel/nbh.mjs extract RUU_signed.nbh parts            the ROM's sections: parts\os.bin, spl.bin, radio.bin ...
node kernel/imgfs.mjs extract parts/os.bin imgfs rtecdc     from Windows Phone's file system: rtecdc1.bin, the firmware
node kernel/imgfs.mjs extract parts/os.bin imgfs nvram      nvram.txt, the radio settings for this board
```

Copy `rtecdc1.bin` to `C:\StarnetOS-tools\kbuild\rom\brcmfmac4329-sdio.bin`, and `nvram.txt` to `kbuild\rom\brcmfmac4329-sdio.txt` **with carriage returns removed** (Linux parses it line by line). Expected: `rtecdc1.bin` 257,486 bytes, version 4.218.234.4 of 28 June 2010; `nvram.txt` 787 bytes, boardtype 0x4b9.

### The kernel

```
node kernel/kbuild.mjs setup      once: formats the build machine's disk, installs Alpine and the tools
node kernel/kbuild.mjs kernel     about 7 minutes from clean, 30 s after a small change
node kernel/kbuild.mjs hd2        builds qemu-hd2 once, then boots the kernel in it two ways
node kernel/kbuild.mjs moz        boots it with stand-ins for the Mozart's charger, battery and WiFi pins: 37 checks
node kernel/kbuild.mjs touch      boots it with a stand-in Cypress touch chip: 39 checks
node kernel/kbuild.mjs tilt       boots it with a stand-in tilt sensor: 16 checks
node kernel/kbuild.mjs dark       boot diagnostics, a silent radio side, a built-in WiFi network
node kernel/kbuild.mjs refuse     a radio side that says no to every clock and pin, as the Mozart's does
```

Output goes to `C:\StarnetOS-tools\kbuild\out`: `starnet-mozart.bin` (for the phone), `starnet-hd2.bin` (for the emulator), the device trees, the config, `System.map`, the build log, and screenshots from the emulator. The build machine runs at below-normal priority in 2 GB, so the PC stays usable.

Screenshots from the `moz` test: Starnet OS in qemu-hd2 with the Mozart charger and battery stand-ins, charging, then full. The three lines at the bottom report what the charger, battery and radio side returned (`starnet.report=1`):

![Charging 74%, in the emulator](docs/images/emu-1-mozart-charging.png)
![Battery full, in the emulator](docs/images/emu-2-mozart-full.png)

Before building, set your server's address in `kernel/src/arch/arm/boot/dts/qcom/qcom-qsd8250-htc-mozart.dts` (`starnet.station=`), or leave it: Starnet OS runs without a server and shows that it is not connected.

## Step 7: put Starnet OS on the phone (done on a T8698, 5 to 11 December 2026)

> **Flashed from the SD card until 9 December, then never again.** HSPL took the unsigned file from the card each time and Starnet OS started. The last of those files, on 9 December, ended its partition table at the kernel's partition, which lets Linux write that partition. Since then every new kernel has gone into the phone's flash over USB or WiFi, from Linux, and stayed there after a switch off and on (seen with SOS 8.0 over USB, and 9.0, 10.0 and 14.0 after it). So the card is needed once. See [AGENTS.md](AGENTS.md), "New kernels kept in flash, from Linux".

![MOZAIMG.nbh OK, OS OK, UPDATE SUCCESS](docs/images/phone-6-starnet-os-flashed.webp)
![The first start: Starnet OS's lock screen on the Mozart](docs/images/phone-7-starnet-os-first-start.webp)

**A WiFi network for the first start.** Touch works on the phone, so a WiFi password can be typed on Starnet OS's keyboard. A network can also be built into the image, so the phone joins it from its first start: `node kernel/wifi-block.mjs make` reads the network name and password as two lines of input and writes a 512-byte block to `C:\StarnetOS-tools\kbuild\secret\wifi.blk`, holding the name and the WPA2 key derived from the password (never the password itself). The next `kbuild.mjs kernel` includes it in the image. The phone's WiFi is 2.4 GHz only and joins WPA2 (AES) or open networks: a router in WPA2+WPA3 mixed mode may not let it in, so give it a WPA2-only network (many routers have a compatibility switch for older devices). **That key lets anyone join the network: never share a kernel or NBH built with it.**

**The flashable file.** `kernel/nbh.mjs pack` takes the stock ROM, keeps every partition before the kernel (the boot and update loaders), places `starnet-mozart.bin` where Windows' kernel (NK) was, and **ends the partition table at NK**: the records for the Windows file system and the user store are left out, so NK is the last partition. It packs this as an unsigned NBH containing only the OS section: no radio, no bootloader. HSPL does not check signatures. (`--stock-table` keeps the ROM's own table, as the first five flashes had; Linux cannot then write NK.)

```
node kernel/nbh.mjs pack RUU_signed.nbh starnet-mozart.bin starnet-mozart.nbh
```

It reads the new file back, verifies every block and says `THE TABLE ENDS AT NK`. NK has 27 blocks of 256 KB; kernel 14's image is 5,003,440 bytes, 20 of them.

**Flashing from the card, once.** As in step 2: the file named `MOZAIMG.nbh` on the 2 GB card, the reader on the Y cable, VOLUME DOWN + CAMERA + POWER. The hardware path is proven by the downgrade, and **HSPL accepted the unsigned file this way** on 5 December 2026 ("MOZAIMG.nbh - OK", "OS - OK", "UPDATE SUCCESS"). The bootloader checks each section before writing, so a rejected file should leave Windows intact (inferred, not tested). `node kernel/sdcard.mjs put` copies the newest NBH to a card in the PC's reader as `MOZAIMG.nbh` and checks its sha256 there; `stock` puts the stock ROM back and `wipe` clears it. **The file on the card holds whatever keys were built into the image: wipe the card, or put the stock ROM back, after a test.** Flashing from the PC over USB with `ROMUpdateUtility.exe` was never tried and never needed.

**After a flash, plug the phone into the PC** with a cable known to carry data (one the PC has seen another phone through: two that charged it carried no data). `node cable/phone.mjs find` names what is on USB (two COM ports: the kernel's console and the cable), then `node cable/phone.mjs report` reads the phone into a folder. `node cable/phone.mjs ports` says what each of the PC's own USB ports feels, for when nothing shows. Once the phone has joined a WiFi network, add `--wifi auto` to any `phone.mjs` command to reach it over WiFi instead; the PC must hold the cable key built into the image.

**Every later kernel, over USB or WiFi, no card.**

```
node cable/phone.mjs boot <image>      start the new kernel on the phone, nothing written: it is gone at the next start
node cable/phone.mjs flash <image>     once it has come up, write the kernel the phone is running into NK
```

`boot` hands over from the running kernel to the new one (`cable/kload.c`). `flash` pushes `cable/nandio.c` and the image, checks that NK is the last partition, writes and reads back every block, and sums the whole image read back. It refuses an image the phone is not running, unless told `untried`. **Then switch the phone off and on: never restart it.** A warm restart through the bootloader can hang at the loader's two marks; a battery pull ends the hang. `phone.mjs update` runs a new Starnet OS alone, with no flash, until the next start.

**Restoring Windows.** The file never touches the bootloader, so VOLUME DOWN + POWER always reaches it. Flash the stock ROM again from the card as in step 2; that should also put the ROM's own partition table back (not tried). If HSPL rejects a stock file (one old guide reports a hardware ID mismatch), first restore HTC's bootloader with the DFT tool's `1.32 - OSPL`, then flash the stock ROM. HSPL can be installed again afterwards.

**If the screen stays dark**, count the white strips across the top: the loader and kernel paint one at each boot stage, before any text appears. Two strips after a restart is the warm restart hang above: pull the battery. What each count means is in [AGENTS.md](AGENTS.md), "If the screen stays dark". If Starnet OS starts, the bottom of its lock screen reports what the charger, battery and radio side returned: photograph it.

**Never flash a package containing a bootloader over HSPL** (`SPL_signed.nbh`, for example): old guides say it removes HSPL or worse.

## Sources

- XDA Developers: Cotulla's DFT thread for HSPL and RSPL on first-generation HTC Windows Phones; the Mozart bootloader mode thread; the SPL downgrade after Mango thread. Open them in a browser.
- Habr, "Mozart 7.8" (December 2012): the goldcard method and the Mango brick warning.
- A Polish Mozart unlock guide (gsmx.pl, 2012), and Kr3i0s's XDA tutorial (on an HTC 7 Pro).
- archive.org: `htc-mozart-stock-ruu` (37 stock ROMs), `dynamics-2.2-mozart-western` (a custom ROM with `MozartAdvancedRUU-1.0.3.exe`).
- Texas Instruments, TPS65200 datasheet (SLVSA48A), for the charger.
