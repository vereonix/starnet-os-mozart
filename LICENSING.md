# Licensing

Different parts of this repo join different code, so they carry different licences. Each file's own header, where it has one, wins over this list.

| Path | Licence | Why |
|---|---|---|
| `kernel/src/drivers/starnet/` | GPL-2.0-only | Linux drivers, built into the Linux kernel. Each file says so in its SPDX line |
| `kernel/src/arch/arm/configs/starnet.config` | GPL-2.0-only | Part of a Linux build |
| `kernel/src/arch/arm/boot/dts/` | BSD-3-Clause | As the HTC Leo Revival Project's device trees they include. Each file says so |
| `kernel/patches/pinctrl-qsd8250-*.patch`, `kernel/patches/msm-proc_comm-timeout.patch` | GPL-2.0-only | Changes to Linux files under GPL-2.0 |
| `kernel/patches/brcmfmac-2010-firmware.patch` | ISC | Changes to Broadcom's brcmfmac files, which are ISC licensed |
| `kernel/patches/qemu-hd2-bcm4329.patch`, `kernel/moz/qemu-hd2-mozart.patch`, `kernel/tilt/qemu-hd2-gsensor.patch` | GPL-2.0 | Changes to qemu-hd2, which is QEMU, under GPL-2.0 |
| `os/readfont.h` | OFL-1.1 | The reader's font: Noto Sans (Copyright The Noto Project Authors) rendered to bitmaps by `os/mkfont.ps1`, so it stays under the font's own licence. See `LICENSES/OFL-1.1.txt` |
| Everything else: `os/`, `sandbox/`, `kernel/*.mjs`, `kernel/shim.S`, `kernel/vm/`, `kernel/moz/*.py`, `kernel/tilt/*.py`, `tools/`, the docs | MIT | Original to this project. See `LICENSE` |

The licence texts are in `LICENSES/` (GPL-2.0, ISC and BSD-3-Clause, as the Linux tree has them, and the SIL Open Font License 1.1 for the reading font) and `LICENSE` (MIT).

`kernel/shim.S` is this project's own loader. It is assembled and put in front of a GPL-2.0 kernel image, as a boot loader is; it is MIT so it can be reused anywhere.

## Not included (third-party material)

- HTC's ROMs and anything taken from them: the WiFi firmware `rtecdc1.bin`, its settings `nvram.txt`, HTC's drivers and any disassembly of them.
- The Dark Forces Team's RSPL and HSPL tool.
- Microsoft's and HTC's USB drivers (the script in `tools/windows/` asks Windows Update for them).

[GUIDE.md](GUIDE.md) says where to get each from its own source.
