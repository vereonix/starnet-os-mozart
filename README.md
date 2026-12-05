# Starnet OS on the HTC 7 Mozart

Linux and a tiny OS of our own for a 2010 Windows Phone, the **HTC 7 Mozart** (T8698). The goal: wipe Windows Phone and turn the phone into a small, light handheld for a home system.

This repo has everything we made along the way: the unlock as we did it, our own kernel for the Mozart (Linux 7.1.6), the drivers we wrote from the phone's own ROM, the tools that read and write HTC's ROM files, and **Starnet OS**, a whole phone OS in one small C program.

> **Where it stands (5 Dec 2026)**
> - **Unlocked**: our Mozart now has HSPL 1.32, done on the real phone on 4 Dec.
> - **Linux boots in an emulator**, by the same route the Mozart's bootloader will take, with the screen, keys, light, battery, WiFi and charging working there.
> - **Nothing of ours has run on the real phone yet.** The first test start is next. Every claim below says whether it was seen on the phone, or only in the emulator.

Written by Vereonix, with Claude (Anthropic's AI) doing most of the reading, coding and testing. If you are an AI helping with this, start at [AGENTS.md](AGENTS.md).

| The phone, unlocked (4 Dec) | Our kernel in the emulator, charging | Starnet OS's home, in its sandbox |
|---|---|---|
| ![HSPL 1.32 on the Mozart's bootloader screen](docs/images/phone-5-hspl-1.32.webp) | ![Starnet OS on our kernel in qemu-hd2, charging](docs/images/emu-1-mozart-charging.png) | ![Starnet OS's widget home, made-up figures](docs/images/sandbox-3-home.png) |

The last two are emulators, not the phone. The figures on the home are made up by the stand-in station.

## What was done

| Step | State | Where |
|---|---|---|
| Bootloader downgrade, SPL 4.6 to 1.30 | **Done on the phone**, 4 Dec | [GUIDE.md](GUIDE.md), step 2 |
| HTC USB Sync driver, so the bootloader says USB and not Serial | **Done on the phone** | [GUIDE.md](GUIDE.md), step 3 |
| RSPL (the unlock in RAM only, the safe test) | **Done on the phone** (second try) | [GUIDE.md](GUIDE.md), step 4 |
| HSPL 1.32 (the unlock written for good) | **Done on the phone**, stays over a restart | [GUIDE.md](GUIDE.md), step 5 |
| Our kernel: Linux 7.1.6, from the HTC Leo Revival Project's tree | Built; boots in the qemu-hd2 emulator | `kernel/` |
| Our loader, a Windows CE header the bootloader starts like Windows | Built; works in the emulator | `kernel/shim.S` |
| A flashable file (NBH) with only the OS part replaced | Made and read back; **never flashed** | `kernel/nbh.mjs` |
| Reading the Mozart's own ROM: its file system, its drivers, its pins | Done, all 4,669 files read | `kernel/imgfs.mjs` |
| WiFi (BCM4329) with the phone's own 2010 firmware | Works in the emulator | `kernel/patches/` |
| The WiFi chip's two pins, read from the ROM (power 127, interrupt 37) | Built in; works in the emulator with stand-ins | `kernel/src/` |
| Charging (a TI TPS65200 chip) and the battery (over HTC's DEX link) | Drivers written from the ROM; work against stand-ins | `kernel/src/drivers/starnet/` |
| The tilt sensor behind the MicroP chip | Driver written from the ROM; works against a stand-in | `kernel/src/drivers/starnet/` |
| A dark screen that still tells: marks painted before there is any text, a time limit on the radio side, a report on the lock screen | Works in the emulator, against a silent stand-in | `kernel/shim.S`, `kernel/patches/` |
| Starnet OS: screen, keys, WiFi, sound, the light, auto-rotate | Works in its own sandbox emulator | `os/`, `sandbox/` |
| Touch, sound, the SIM on the Mozart | **Not started**: no driver yet | [AGENTS.md](AGENTS.md), "Open work" |

## Things we learnt the hard way

- **A big USB stick did not work for the downgrade.** A 30 GB stick on the Y cable sat on "Loading" all night and wrote nothing. An **SD card through a USB card reader** (ours was 2 GB) was fine, first time.
- **No goldcard was needed** on our Orange UK phone: its locked 4.6 bootloader took Orange's own older signed ROM (1.30) from the card.
- **The bootloader screen said "Serial", not "USB"**, and the unlock tool could not reach it, until Windows Update's **HTC USB Sync** driver went on. Windows Settings does not list it: you have to ask Windows Update for it directly (`tools/windows/Setup-Handset-Driver.ps1`).
- **RSPL can halt on a black screen.** Pull the battery and run it again. The tool itself warns of this.
- **A typo in the Linux pin driver** for this chip family (QSD8250) meant no pin from 122 to 152 could ever raise an interrupt. On the Mozart that is the camera key. Fixed in `kernel/patches/pinctrl-qsd8250-bank6.patch`.
- **The 2010 WiFi firmware speaks an older dialect** than Linux's brcmfmac driver expects. Three small changes taught it, without breaking newer firmware.

The full list, with every fix, is in [AGENTS.md](AGENTS.md), "Traps and fixes".

## What is in here

```
GUIDE.md        Step by step: unlock the phone, then build and test our kernel and OS
AGENTS.md       For AIs and anyone digging in: every pin, register and address, its source, how sure it is
os/             Starnet OS: one static ARM program that is the whole system (C, no libraries but libc)
sandbox/        Starnet OS on an emulated ARM board on a Windows PC, the phone drawn on a web page, and tests
kernel/         The Mozart's kernel: the build machine, our patches and drivers, the loader, the ROM tools
  src/            Laid over the Leo Revival Project's Linux tree: our device trees, drivers and config
  patches/        Our changes to Linux files we did not write, and to the qemu-hd2 emulator
  vm/             The scripts the build machine runs (an Alpine Linux in QEMU)
  moz/, tilt/     Stand-ins added to the emulator to test the Mozart's own charger, battery, WiFi pins and tilt sensor
tools/windows/  The USB drivers for the phone, asked of Windows Update directly
docs/images/    Photos of the unlock on our phone
```

## What is not in here, and why

- **No ROM files and nothing cut from them**: not HTC's ROMs, not the WiFi firmware (`rtecdc1.bin`) or its settings (`nvram.txt`), not our disassembly of HTC's drivers. They are not ours to share. [GUIDE.md](GUIDE.md) says where to get each and how to take what is needed from your own ROM with our tools.
- **No unlock tools.** The DFT RSPL and HSPL tool is the Dark Forces Team's, from their XDA thread; the guide links to it.
- **No built kernel or NBH.** Build your own; a built image may carry a WiFi password.
- **The private half of Starnet.** Starnet OS shows what a home "station" sends it. The station is private; `sandbox/standin.mjs` speaks the same plain-text lines with made-up figures, so everything here runs without it. The lines are in [AGENTS.md](AGENTS.md), "The station protocol".

## Building it

On a Windows PC with Node 24, QEMU and Zig. The kernel is built inside an Alpine Linux that QEMU runs with the Windows hypervisor, so no WSL is needed. Details and every download: [GUIDE.md](GUIDE.md), step 6.

```
node sandbox/build.mjs                 Starnet OS, for the sandbox
node sandbox/sandbox.mjs --open        the phone on a web page, at http://localhost:8961
node kernel/kbuild.mjs setup           once: the build machine
node kernel/kbuild.mjs kernel          the Mozart's kernel, with Starnet OS inside
node kernel/kbuild.mjs hd2             boot it in qemu-hd2, two ways
node kernel/kbuild.mjs moz             boot it with stand-ins for the Mozart's charger, battery and WiFi pins
```

## Standing on

- [HTC-Leo-Revival-Project/linux](https://github.com/HTC-Leo-Revival-Project/linux): the close-to-mainline kernel for the HD2 (the Mozart's sister phone) that ours is made from.
- [HTC-Leo-Revival-Project/qemu-hd2](https://github.com/HTC-Leo-Revival-Project/qemu-hd2): an emulator of the HD2. Its own README says it was written wholly by an AI and not reviewed; it is our test bench all the same.
- [HTC-Leo-Revival-Project/HtcLeoPkg](https://github.com/HTC-Leo-Revival-Project/HtcLeoPkg) and [HTC-HD7-Internals](https://github.com/HTC-Leo-Revival-Project/HTC-HD7-Internals): how a payload is started in place of Windows on the HD7, and its wiring.
- The Dark Forces Team (Cotulla and others) for RSPL and HSPL in 2011, still working in 2026.

## Licences

- `kernel/src/drivers/`, `kernel/patches/` and the kernel config: **GPL-2.0**, as the Linux code they join. The brcmfmac patch changes files Broadcom licensed **ISC**, and keeps that.
- The device trees in `kernel/src/arch/arm/boot/dts/`: **BSD-3-Clause**, as the trees they include.
- The qemu-hd2 patches in `kernel/patches/`, `kernel/moz/` and `kernel/tilt/`: **GPL-2.0**, as QEMU.
- Everything else (Starnet OS, the sandbox, the build scripts and ROM tools): **MIT**, see [LICENSE](LICENSE).

The details are in [LICENSING.md](LICENSING.md).

## Help wanted

If you have a Mozart, an HD7 or another first-generation HTC Windows Phone, or you know these chips, the open questions are in [AGENTS.md](AGENTS.md), "Open work". The biggest: whether the Mozart's radio side answers Linux's clock requests (proc_comm) at all, its touch chip's pins, and sound.
