// The Mozart's WiFi firmware, cut out of its own Windows Phone driver (8 Dec 2026), Node core only.
//
// The BCM4329 firmware Windows Phone really loads is not a file in the ROM: it sits inside the driver bcmsddhd.dll,
// version 4.218.234.15, an "ndis-vista" EXT_STA build for Native 802.11. The ROM's rtecdc1.bin (4.218.234.4), which the
// kernel was given until 8 Dec, is a factory test build (MFGTEST) and never joined a network on the phone. Where it
// sits was found by its version strings and the run of zeros after it: 259,940 bytes from 0x5ea74.
// What the firmware does differently, and what the kernel does about it: .claude/rules/handset-wifi.md.
//
//   node kernel/wifi-firmware.mjs [bcmsddhd.dll] [out.bin]
//
// Defaults: the driver as imgfs.mjs extracts it, and kbuild\rom\brcmfmac4329-sdio.bin, which kernel-in.sh lays into
// the initramfs at /lib/firmware/brcm/. A firmware already there is kept beside it unless it is the same.
import fs from 'node:fs'; import path from 'node:path'; import crypto from 'node:crypto';

const AT = 0x5ea74, LEN = 0x3f764;
const SHA = '6930b86c2706609e0d5c916a372a3c80fe0d706559ff19376eb10032c25e3d66';
const dll = process.argv[2] || 'C:/StarnetOS-tools/mozart/rom-orange-1.30/parts/imgfs/bcmsddhd.dll';
const out = process.argv[3] || 'C:/StarnetOS-tools/kbuild/rom/brcmfmac4329-sdio.bin';
const sha = b => crypto.createHash('sha256').update(b).digest('hex');

if (!fs.existsSync(dll)) { console.log(`NO DRIVER AT ${dll}: extract it with  node kernel/imgfs.mjs extract bcmsddhd`); process.exit(1); }
const d = fs.readFileSync(dll);
if (d.length < AT + LEN) { console.log(`${dll} is ${d.length} bytes, too short to hold the firmware: not the Mozart's bcmsddhd.dll`); process.exit(1); }
const fw = d.subarray(AT, AT + LEN), got = sha(fw);
const ver = (fw.toString('latin1').match(/4\.218\.\d+\.\d+/) || ['?'])[0];
if (got !== SHA) { console.log(`NOT THE FIRMWARE EXPECTED: sha256 ${got}, version ${ver}. Another ROM's driver? Nothing written.`); process.exit(1); }
if (fs.existsSync(out)) {
  const old = fs.readFileSync(out);
  if (old.equals(fw)) { console.log(`already there: ${out} (${ver}, sha256 ${got.slice(0, 8)}...${got.slice(-4)})`); process.exit(0); }
  const keep = out.replace(/\.bin$/, '') + `-before-${new Date().toISOString().slice(0, 10)}.bin`;
  fs.renameSync(out, keep); console.log(`the firmware that was there kept as ${path.basename(keep)} (sha256 ${sha(old).slice(0, 8)}...)`);
}
fs.writeFileSync(out, fw);
console.log(`written ${out}: ${fw.length} bytes, version ${ver}, sha256 ${got.slice(0, 8)}...${got.slice(-4)}`);
