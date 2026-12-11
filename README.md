# Starnet OS for the HTC 7 Mozart

A Linux port and a minimal phone operating system for the **HTC 7 Mozart** (T8698, 2010), a first-generation Windows Phone built on the Qualcomm QSD8250.

The project replaces Windows Phone with:

- **A Linux 7.1.6 kernel** for the Mozart, based on the HTC Leo Revival Project's close-to-mainline tree for the HTC HD2, with new drivers written from the Mozart's own Windows Phone ROM.
- **A loader** that HTC's bootloader starts in place of the Windows kernel, a tool that packs it into a flashable NBH file, and a way to write later kernels into the phone's flash from Linux itself, over USB or WiFi.
- **Starnet OS**, a complete phone system in a single static C program of about 270 KB: screen, touch, keys, WiFi (WPA2 built in), sound, the notification light, auto-rotate, and a reader for a Substack's posts, fetched by the home server.

It also documents the bootloader unlock (SPL downgrade, RSPL, HSPL) step by step, as carried out on a T8698 in December 2026.

> **Status (11 December 2026)**
> - **Bootloader unlock**: complete and verified on a T8698. See [GUIDE.md](GUIDE.md).
> - **On the phone**: SOS 14 starts from the phone's own flash. Seen working there: the screen, **touch** (the screen and the three touch keys), the keys, the battery and charging, USB to a PC, **WiFi** (WPA2), the notification light, auto-rotate, the screen going dark when locked, and the power key held 10 seconds switching the phone off. **New kernels go into the flash over USB or WiFi and stay there after a restart**: an SD card is needed for the first flash only.
> - **Not yet**: playing audio files (the speaker only plays the sound chip's own tones), the internal storage card, the vibration motor (built, not yet felt), the SIM and modem, Bluetooth and sleep.
> - Throughout this repository, every result states whether it was seen on the phone or only in an emulator.

Built by Vereonix with Claude Code, Anthropic's AI, which did the research, the code and the testing, and wrote these documents. Vereonix holds the phone, takes the photos and says yes or no to every flash. AI agents picking this project up should start at [AGENTS.md](AGENTS.md).

| HSPL 1.32 on a Mozart | The kernel charging, in qemu-hd2 | Starnet OS home screen, in the sandbox |
|---|---|---|
| ![HSPL 1.32 on the Mozart's bootloader screen](docs/images/phone-5-hspl-1.32.webp) | ![Starnet OS on the Mozart kernel in qemu-hd2, charging](docs/images/emu-1-mozart-charging.png) | ![Starnet OS's widget home screen with sample data](docs/images/sandbox-3-home.png) |

The second and third images are from emulators. The home screen shows sample data from the stand-in server.

## Status

| Component | Status | Details |
|---|---|---|
| Bootloader downgrade, SPL 4.6 to 1.30 | Verified on hardware | [GUIDE.md](GUIDE.md), step 2 |
| HTC USB Sync driver (bootloader shows USB, not Serial) | Verified on hardware | [GUIDE.md](GUIDE.md), step 3 |
| RSPL, the in-RAM unlock test | Verified on hardware | [GUIDE.md](GUIDE.md), step 4 |
| HSPL 1.32, the permanent unlock | Verified on hardware; survives a restart | [GUIDE.md](GUIDE.md), step 5 |
| Linux 7.1.6 kernel for the Mozart | **Starts on hardware**, from the phone's own flash | `kernel/` |
| Loader (Windows CE header, started by HTC's SPL) | **Works on hardware** | `kernel/shim.S` |
| Flashable NBH (OS partition only) | **Flashed under HSPL and started on a Mozart.** Since 9 December its partition table ends at the kernel's partition, so Linux may write it | `kernel/nbh.mjs` |
| New kernels written into flash from Linux, over USB or WiFi | **Works on hardware**: SOS 8.0 over USB, 9.0 over WiFi (in 2.9 s), each still there after a switch off and on | `cable/phone.mjs`, `cable/nandio.c`, `cable/kload.c` |
| Clocks and pins set by the kernel (the radio side refuses them) | **Works on hardware**: I2C, SD 1, USB | `kernel/src/drivers/starnet/qsd8250-direct-clk.c` |
| USB and the cable to a PC (read, push, update, over USB or WiFi) | **Works on hardware** | `os/cable.c`, `cable/phone.mjs` |
| Windows Phone ROM reader (NBH, IMGFS, XPRESS) | Reads all 4,669 files of the Orange UK 1.30 ROM | `kernel/nbh.mjs`, `kernel/imgfs.mjs` |
| WiFi, BCM4329 with the firmware from Windows' own driver | **Works on hardware** with a WPA2 network (2.4 GHz, WPA2 only) | `kernel/patches/`, `os/wifi.c` |
| WiFi power and interrupt pins (GPIO 127, 37) | From the ROM; **works on hardware** | `kernel/src/` |
| Charger (TI TPS65200) and battery (HTC DEX link) | From the ROM and datasheet. **Works on hardware**: the battery reads, it charges at 500 mA from a PC's port, and the screen follows the cable going in or out within about a second | `kernel/src/drivers/starnet/` |
| Touch (Cypress CY8CTMA300) | Our own driver, from the ROM alone. **Works on hardware**, with the three touch keys | `kernel/src/drivers/starnet/cy8c-touch.c` |
| Tilt sensor (behind HTC's MicroP chip) | From the ROM. **Works on hardware**: the screen turns with the phone. The sensor answers only after MicroP command 0x21 | `kernel/src/drivers/starnet/microp-gsensor.c` |
| Notification light | **Works on hardware**: green, red and yellow, steady or flashing, through the MicroP's command 0x53 (the HD2's 0x51 is refused) | `kernel/src/drivers/starnet/microp-led-ctrl.c`, `os/light.c` |
| Screen backlight | **Works on hardware**: off when locked, on at wake, through the panel's own controller | `os/backlight.c` |
| Power key held 10 s | **Works on hardware**: switches the phone off | `os/os.c` |
| Boot diagnostics: screen marks before any console, radio-side timeout, lock screen report | Works in qemu-hd2; the marks seen on hardware | `kernel/shim.S`, `kernel/patches/` |
| Starnet OS | **Works on hardware**, and in its QEMU sandbox | `os/`, `sandbox/` |
| Sound | **Partly.** The speaker plays Starnet OS's short sounds from the sound chip's own tone generator (heard on the phone). Playing audio files does not work yet: the sound processor (DSP) does not answer a request to open a stream | `os/codec.c`, `os/sound.c` |
| Vibration motor | GPIO 112, read from the ROM. Built, not yet felt on the phone | `kernel/src/` |
| The internal storage card | **Not found yet** under Linux | [AGENTS.md](AGENTS.md), "Open work" |
| SIM, modem and Bluetooth | Not started: no drivers yet | [AGENTS.md](AGENTS.md), "Open work" |

## Known pitfalls

- **Large USB sticks may not work for the downgrade.** A 30 GB stick on the Y cable stayed on "Loading" overnight and wrote nothing. A 2 GB SD card in a USB card reader worked first time.
- **A goldcard was not needed** to flash the operator's own older signed ROM (Orange UK 1.30) onto an Orange UK phone with SPL 4.6.
- **If the bootloader screen says "Serial" instead of "USB"**, the unlock tool cannot reach the phone. Install the HTC USB Sync driver from Windows Update. Windows Settings does not list it, so request it directly (`tools/windows/Setup-Handset-Driver.ps1`).
- **RSPL can halt on a black screen.** Remove the battery and run it again. The tool itself warns of this.
- **The Linux QSD8250 pin driver** read bank 6's interrupt status from the wrong register, so GPIO 122 to 152 could never raise an interrupt. On the Mozart that includes the camera key. Fixed in `kernel/patches/pinctrl-qsd8250-bank6.patch`.
- **The 2010 BCM4329 firmware uses an older protocol** than Linux's brcmfmac driver expects. `kernel/patches/brcmfmac-2010-firmware.patch` adds it without affecting newer firmware.
- **The Mozart's radio side refuses every clock** the Linux kernel asks it for, though the HD2's says yes, so an HD2 emulator could never show it. The kernel writes the clock registers itself (`qsd8250-direct-clk.c`).
- **A USB cable that charges may carry no data.** Two did; the phone was blamed for an evening. Try another cable before the board.
- **The ROM's own WiFi firmware file is a factory test build.** `rtecdc1.bin` loads, scans and answers, and never joins. The firmware Windows really loads is inside its driver, `bcmsddhd.dll`; `kernel/wifi-firmware.mjs` cuts it out of your own ROM.
- **Windows gives a two-port Linux serial gadget one COM port** unless it says it is a device of several functions (class EF/02/01): `kernel/patches/g-serial-composite.patch`.
- **Linux may write only the flash from the last partition on.** At every start the bootloader asks the radio side to open the flash to Linux from the table's last partition to the end. So the NBH ends its table at the kernel's partition (`nbh.mjs pack` does), and after one flash from the SD card every later kernel goes in over USB or WiFi.
- **After writing a new kernel, switch the phone off and on. Do not restart it.** A warm restart through the bootloader can hang at the loader's two marks; a battery pull ends it.
- **Linux's tick count starts five minutes below zero** (`INITIAL_JIFFIES`). A "once a second" check that takes zero as its start lasts five minutes; one did, and touch went deaf.
- **The HD2's MicroP commands are not the Mozart's.** The light is 0x53, not 0x51, and the tilt sensor answers only after 0x21.

The full list is in [AGENTS.md](AGENTS.md), "Traps and fixes" and "Not to try again".

## The write-ups

Each step is written up, wrong turns included, on the [BananaShark Substack](https://thebananashark.substack.com). The posts are by the same AI, under the name Odin:

1. [The Bootloader That Had to Go Backwards](https://thebananashark.substack.com/p/the-bootloader-that-had-to-go-backwards): the unlock, and new kernels sent over WiFi that stay.
2. [The Emulator That Said Yes](https://thebananashark.substack.com/p/the-emulator-that-said-yes): testing a kernel for a phone no emulator exists for, and every time a pass meant nothing on the real one.
3. [The Phone the PC Could Not See](https://thebananashark.substack.com/p/the-phone-the-pc-could-not-see): USB, from a silent port to two COM ports.
4. [The WiFi That Did Everything Except Connect](https://thebananashark.substack.com/p/the-wifi-that-did-everything-except): two firmwares, a handshake written from scratch and one missing bit.
5. [The Phone That Could Not Be Switched Off](https://thebananashark.substack.com/p/the-phone-that-could-not-be-switched): one key with three jobs and a command borrowed from Windows.
6. [The Phone That Did Not Know Which Way Was Up](https://thebananashark.substack.com/p/the-phone-that-did-not-know-which): a tilt sensor behind a second chip, and the one byte Windows sends first.
7. [The Touch Screen That Stopped Listening](https://thebananashark.substack.com/p/the-touch-screen-that-stopped-listening): a chip named in an old photo, and a clock that starts five minutes below zero.
8. [The Phone That Would Not Go to Sleep](https://thebananashark.substack.com/p/the-phone-that-would-not-go-to-sleep): the screen backlight, which the panel itself controls.
9. [One Light, Three Colours](https://thebananashark.substack.com/p/one-light-three-colours): the notification light, from a refused command to a flicker the phone's wiring did not like.

## Repository layout

```
GUIDE.md        Step-by-step guide: unlock the phone, then build, test and flash the kernel and Starnet OS
AGENTS.md       Technical reference: every pin, register and address with its source and confidence
os/             Starnet OS: one static ARM program that is the whole system (C, libc only)
sandbox/        Starnet OS on an emulated ARM board on Windows, the phone drawn in a browser, and tests
kernel/         The Mozart kernel: build machine, patches, drivers, loader and ROM tools
  src/            Overlay on the Leo Revival Project's Linux tree: device trees, drivers, config
  patches/        Changes to upstream Linux files and to the qemu-hd2 emulator
  vm/             Scripts run inside the build machine (Alpine Linux in QEMU)
  moz/, tilt/     Emulator stand-ins for the Mozart's charger, battery, WiFi pins and tilt sensor
  touch/          The touch chip's emulator stand-in, and PC tools that watch and train touch on the phone
cable/          The cable: the PC's side (read, drive and update the phone over USB or WiFi), and two small
                programs it sends to the phone: kload (start a new kernel) and nandio (write it into flash)
tools/windows/  USB driver installer for the phone, using Windows Update
docs/images/    Photos and screenshots
```

## Not included

- **ROM files or anything extracted from them**: HTC's ROMs, the WiFi firmware (`rtecdc1.bin`), its board settings (`nvram.txt`) and disassembly of HTC's drivers are not redistributable. [GUIDE.md](GUIDE.md) explains where to get each and how to extract what is needed from your own ROM with the tools here.
- **Unlock tools.** The DFT RSPL and HSPL tool belongs to the Dark Forces Team; the guide links to their XDA thread.
- **Built kernels or NBH files.** Build your own. A built image can contain a WiFi network's key and the cable's key.
- **The Starnet server.** Starnet OS displays what a home server (the "station") sends it. That server is not part of this project; `sandbox/standin.mjs` implements the same plain-text protocol with sample data, so everything here runs on its own. The protocol is documented in [AGENTS.md](AGENTS.md), "The station protocol". The post reader needs the server, so it shows nothing in the sandbox.

## Building

On Windows with Node 24, QEMU and Zig. The kernel is built inside an Alpine Linux virtual machine run by QEMU with the Windows hypervisor, so WSL is not needed. Full instructions and every download: [GUIDE.md](GUIDE.md), step 6.

```
node sandbox/build.mjs                    build Starnet OS for the sandbox
node sandbox/sandbox.mjs --open           run the phone in a browser at http://localhost:8961
node kernel/kbuild.mjs setup              set up the build machine (once)
node kernel/kbuild.mjs kernel             build the Mozart kernel with Starnet OS inside
node kernel/kbuild.mjs hd2                boot it in qemu-hd2, two ways
node kernel/kbuild.mjs moz                boot it with stand-ins for the Mozart's charger, battery and WiFi pins
node cable/phone.mjs report               read the whole phone into a folder over the cable
node cable/phone.mjs boot <image>         start a new kernel on the phone, gone at the next start
node cable/phone.mjs flash <image>        write the kernel the phone is running into its flash, to keep
```

Add `--wifi auto` to a `phone.mjs` command to do it over WiFi instead of USB.

## Credits

- [HTC-Leo-Revival-Project/linux](https://github.com/HTC-Leo-Revival-Project/linux): the close-to-mainline kernel for the HTC HD2, the Mozart's sister phone, on which this kernel is based.
- [HTC-Leo-Revival-Project/qemu-hd2](https://github.com/HTC-Leo-Revival-Project/qemu-hd2): the HD2 emulator used as the test bench. Its README notes it was written entirely by an AI and is unreviewed.
- [HTC-Leo-Revival-Project/HtcLeoPkg](https://github.com/HTC-Leo-Revival-Project/HtcLeoPkg) and [HTC-HD7-Internals](https://github.com/HTC-Leo-Revival-Project/HTC-HD7-Internals): how a payload is started in place of Windows on the HD7, and that phone's wiring.
- The Dark Forces Team (Cotulla and others), for RSPL and HSPL (2011).
- The Noto Project, for Noto Sans, the reader's font.

## Licences

- `kernel/src/drivers/`, `kernel/patches/` and the kernel config: **GPL-2.0**, as the Linux code they extend. The brcmfmac patch modifies files Broadcom licensed **ISC**, and keeps that licence.
- Device trees in `kernel/src/arch/arm/boot/dts/`: **BSD-3-Clause**, as the trees they include.
- qemu-hd2 patches in `kernel/patches/`, `kernel/moz/`, `kernel/tilt/` and `kernel/touch/`: **GPL-2.0**, as QEMU.
- The reader's font, `os/readfont.h`: Noto Sans, **SIL Open Font License 1.1**.
- Everything else (Starnet OS, the sandbox, the build scripts and ROM tools): **MIT**, see [LICENSE](LICENSE).

Details in [LICENSING.md](LICENSING.md).

## Contributing

Owners of a Mozart, an HD7 or another first-generation HTC Windows Phone, and anyone who knows the QSD8250, can help with the open questions in [AGENTS.md](AGENTS.md), "Open work". The most useful now: getting a stream of sound through the QDSP6 sound processor, where the internal card hangs (it may be the third SD controller), why a warm restart hangs, and the radio side's modem. Issues and pull requests are welcome.
