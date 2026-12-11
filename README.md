# Starnet OS for the HTC 7 Mozart

A Linux port and a minimal phone operating system for the **HTC 7 Mozart** (T8698, 2010), a first-generation Windows Phone built on the Qualcomm QSD8250.

The project replaces Windows Phone with:

- **A Linux 7.1.6 kernel** for the Mozart, based on the HTC Leo Revival Project's close-to-mainline tree for the HTC HD2, with new drivers written from the Mozart's own Windows Phone ROM.
- **A loader** that HTC's bootloader starts in place of the Windows kernel, and a tool that packs it into a flashable NBH file.
- **Starnet OS**, a complete phone system in a single static C program of about 126 KB: screen, touch, keys, WiFi (WPA2 built in), sound, notification light, vibration and auto-rotate.

It also documents the bootloader unlock (SPL downgrade, RSPL, HSPL) step by step, as carried out on a T8698 in December 2026.

> **Status (December 2026)**
> - **Bootloader unlock**: complete and verified on a T8698. See [GUIDE.md](GUIDE.md).
> - **Kernel and Starnet OS**: boot in the qemu-hd2 emulator by the same route the Mozart's bootloader uses, with display, keys, light, battery, charging and WiFi working.
> - **11 December:** a newer build (SOS 14) is on the phone, and the screen now follows the cable being plugged in or pulled out almost at once (confirmed on the phone). The code here is the current source, work in progress included; the table and the paragraphs below were last brought fully up to date on 8 December.
> - **On Mozart hardware (five starts, 5 to 8 December 2026)**: the phone's bootloader takes the image, and the kernel and Starnet OS start. The Mozart's radio side refuses every clock the kernel asks for, so the kernel now sets them itself: **the phone charges, a PC enumerates it over USB at high speed and reads it over the cable, and the WiFi chip and its firmware answer.** Joining a WPA2 network failed until 8 December, when its four causes were found and each fix proved by hand on the phone; the fixes and a touch screen driver are built and pass in the emulator, not yet flashed. Sound, the light and the internal card do not work yet. Throughout this repository, every result states whether it was seen on the phone or only in an emulator.

Built by Vereonix with Claude (Anthropic's AI model), which did most of the research, code and testing. AI agents picking this project up should start at [AGENTS.md](AGENTS.md).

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
| Linux 7.1.6 kernel for the Mozart | Boots in qemu-hd2 | `kernel/` |
| Loader (Windows CE header, started by HTC's SPL) | Works in qemu-hd2 | `kernel/shim.S` |
| Flashable NBH (OS partition only) | **Flashed under HSPL and started on a Mozart** | `kernel/nbh.mjs` |
| Kernel and Starnet OS on the Mozart | **Started on hardware, five times**: screen, battery reading, charging and USB work; the WiFi chip answers; a WPA2 join worked by hand, its built fixes not yet flashed | [AGENTS.md](AGENTS.md), "The second to fifth starts" |
| Clocks and pins set by the kernel (the radio side refuses them) | **Works on hardware**: I2C, SD 1, USB | `kernel/src/drivers/starnet/qsd8250-direct-clk.c` |
| USB and the cable to a PC (read, push, update with no flash) | **Works on hardware**: enumerated at high speed, `report` read over it | `os/cable.c`, `cable/phone.mjs` |
| Windows Phone ROM reader (NBH, IMGFS, XPRESS) | Reads all 4,669 files of the Orange UK 1.30 ROM | `kernel/nbh.mjs`, `kernel/imgfs.mjs` |
| WiFi, BCM4329 with the phone's own 2010 firmware | Works in qemu-hd2. On hardware: the chip answers; the real firmware is the one in Windows' own driver, not the ROM's test firmware; a WPA2 join completed with fixes made by hand (8 Dec), the built fixes not yet flashed | `kernel/patches/` |
| WiFi power and interrupt pins (GPIO 127, 37) | From the ROM; works in qemu-hd2 against stand-ins | `kernel/src/` |
| Charger (TI TPS65200) and battery (HTC DEX link) | From the ROM and datasheet. **Works on hardware**: the battery reads, and it charges at 500 mA from a PC's port | `kernel/src/drivers/starnet/` |
| Tilt sensor (behind HTC's MicroP chip) | From the ROM; works in qemu-hd2 against a stand-in | `kernel/src/drivers/starnet/` |
| Boot diagnostics: screen marks before any console, radio-side timeout, lock screen report | Works in qemu-hd2 | `kernel/shim.S`, `kernel/patches/` |
| Starnet OS | Works in its QEMU sandbox | `os/`, `sandbox/` |
| Touch on the Mozart | A Cypress chip; a driver is built and passes against a stand-in in qemu-hd2 (8 Dec), not yet on the phone | `kernel/src/drivers/starnet/cy8c-touch.c` |
| Audio, SIM and modem on the Mozart | Not started: no drivers yet | [AGENTS.md](AGENTS.md), "Open work" |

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

The full list is in [AGENTS.md](AGENTS.md), "Traps and fixes".

## Repository layout

```
GUIDE.md        Step-by-step guide: unlock the phone, then build and test the kernel and Starnet OS
AGENTS.md       Technical reference: every pin, register and address with its source and confidence
os/             Starnet OS: one static ARM program that is the whole system (C, libc only)
sandbox/        Starnet OS on an emulated ARM board on Windows, the phone drawn in a browser, and tests
kernel/         The Mozart kernel: build machine, patches, drivers, loader and ROM tools
  src/            Overlay on the Leo Revival Project's Linux tree: device trees, drivers, config
  patches/        Changes to upstream Linux files and to the qemu-hd2 emulator
  vm/             Scripts run inside the build machine (Alpine Linux in QEMU)
  moz/, tilt/     Emulator stand-ins for the Mozart's charger, battery, WiFi pins and tilt sensor
cable/          The PC's side of the cable: read, drive and update the phone over USB (or WiFi)
tools/windows/  USB driver installer for the phone, using Windows Update
docs/images/    Photos and screenshots
```

## Not included

- **ROM files or anything extracted from them**: HTC's ROMs, the WiFi firmware (`rtecdc1.bin`), its board settings (`nvram.txt`) and disassembly of HTC's drivers are not redistributable. [GUIDE.md](GUIDE.md) explains where to get each and how to extract what is needed from your own ROM with the tools here.
- **Unlock tools.** The DFT RSPL and HSPL tool belongs to the Dark Forces Team; the guide links to their XDA thread.
- **Built kernels or NBH files.** Build your own. A built image can contain a WiFi network's key and the cable's key.
- **The Starnet server.** Starnet OS displays what a home server (the "station") sends it. That server is not part of this project; `sandbox/standin.mjs` implements the same plain-text protocol with sample data, so everything here runs on its own. The protocol is documented in [AGENTS.md](AGENTS.md), "The station protocol".

## Building

On Windows with Node 24, QEMU and Zig. The kernel is built inside an Alpine Linux virtual machine run by QEMU with the Windows hypervisor, so WSL is not needed. Full instructions and every download: [GUIDE.md](GUIDE.md), step 6.

```
node sandbox/build.mjs                 build Starnet OS for the sandbox
node sandbox/sandbox.mjs --open        run the phone in a browser at http://localhost:8961
node kernel/kbuild.mjs setup           set up the build machine (once)
node kernel/kbuild.mjs kernel          build the Mozart kernel with Starnet OS inside
node kernel/kbuild.mjs hd2             boot it in qemu-hd2, two ways
node kernel/kbuild.mjs moz             boot it with stand-ins for the Mozart's charger, battery and WiFi pins
```

## Credits

- [HTC-Leo-Revival-Project/linux](https://github.com/HTC-Leo-Revival-Project/linux): the close-to-mainline kernel for the HTC HD2, the Mozart's sister phone, on which this kernel is based.
- [HTC-Leo-Revival-Project/qemu-hd2](https://github.com/HTC-Leo-Revival-Project/qemu-hd2): the HD2 emulator used as the test bench. Its README notes it was written entirely by an AI and is unreviewed.
- [HTC-Leo-Revival-Project/HtcLeoPkg](https://github.com/HTC-Leo-Revival-Project/HtcLeoPkg) and [HTC-HD7-Internals](https://github.com/HTC-Leo-Revival-Project/HTC-HD7-Internals): how a payload is started in place of Windows on the HD7, and that phone's wiring.
- The Dark Forces Team (Cotulla and others), for RSPL and HSPL (2011).

## Licences

- `kernel/src/drivers/`, `kernel/patches/` and the kernel config: **GPL-2.0**, as the Linux code they extend. The brcmfmac patch modifies files Broadcom licensed **ISC**, and keeps that licence.
- Device trees in `kernel/src/arch/arm/boot/dts/`: **BSD-3-Clause**, as the trees they include.
- qemu-hd2 patches in `kernel/patches/`, `kernel/moz/` and `kernel/tilt/`: **GPL-2.0**, as QEMU.
- Everything else (Starnet OS, the sandbox, the build scripts and ROM tools): **MIT**, see [LICENSE](LICENSE).

Details in [LICENSING.md](LICENSING.md).

## Contributing

Owners of a Mozart, an HD7 or another first-generation HTC Windows Phone, and anyone who knows the QSD8250, can help with the open questions in [AGENTS.md](AGENTS.md), "Open work". The most important: whether the Mozart's radio processor answers Linux's clock requests (proc_comm), touch on the real glass, and audio. Issues and pull requests are welcome.
