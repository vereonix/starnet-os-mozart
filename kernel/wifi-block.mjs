// The WiFi network built into the phone's test image (4 Dec 2026), Node core only.
//
// On the Mozart, Starnet OS cannot be told a WiFi password (no touch driver yet) and cannot keep one (its card is
// locked to Windows Phone), so for its first start a network is laid into the image itself: one 512 byte block,
// the same that Starnet OS writes on its settings device when a network is joined by hand (os/wifi.c: the
// magic "STARNET1", the name, open or not, the key made from the password, a sum). Starnet OS uses it when its
// settings device gives none (wifi.c, BUILTIN).
//
// The password itself is never kept: only the key WPA2 makes from it and the name (PBKDF2, 4096 rounds). That key
// still lets a device join that network, so the block is a secret: it is written on this PC's own disk only
// (C:\StarnetOS-tools\kbuild\secret\wifi.blk), never on the share, and nothing here prints the password or the key.
// vm/kernel-in.sh lays it into the kernel's initramfs as /etc/starnet/wifi, so the kernel image and the NBH made
// from it then hold it too: they stay on this PC.
//
//   node wifi-block.mjs make [file]     the name and the password come in on stdin, a line each (an empty password
//                                       is an open network); Setup-Handset-WiFi.cmd does this, the password typed hidden
//   node wifi-block.mjs show [file]     says whose network a block is for, and whether it has a key. Never the key
//   node wifi-block.mjs selftest        the key sum against the standard's own test value
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';

const DEFAULT = 'C:/StarnetOS-tools/kbuild/secret/wifi.blk';
const sumOf = b => { let h = 2166136261; for (let i = 0; i < 76; i++) h = Math.imul(h ^ b[i], 16777619) >>> 0; return h; };

export function block(name, pass) {
  const n = Buffer.from(name, 'utf8');
  if (!n.length || n.length > 32) throw new Error('the name must be 1 to 32 bytes long');
  const b = Buffer.alloc(512);
  b.write('STARNET1', 0, 'latin1'); n.copy(b, 8);
  if (!pass) b[41] = 1;                                           // open
  else if (/^[0-9a-fA-F]{64}$/.test(pass)) Buffer.from(pass, 'hex').copy(b, 42);   // the 64 hex digit key itself
  else {
    if (pass.length < 8 || pass.length > 63) throw new Error('a WPA2 password is 8 to 63 characters long');
    crypto.pbkdf2Sync(Buffer.from(pass, 'utf8'), n, 4096, 32, 'sha1').copy(b, 42);
  }
  b.writeUInt32LE(sumOf(b), 76);
  return b;
}
export function look(b) {
  if (b.length !== 512 || b.toString('latin1', 0, 8) !== 'STARNET1' || b.readUInt32LE(76) !== sumOf(b)) return null;
  const end = b.indexOf(0, 8);
  return { name: b.toString('utf8', 8, Math.min(end < 0 ? 40 : end, 40)), open: b[41] === 1 };
}

const [cmd, file = DEFAULT] = process.argv.slice(2);
if (cmd === 'selftest') {
  // IEEE 802.11i, H.4.1: the password "password" on the network "IEEE"
  const k = block('IEEE', 'password').subarray(42, 74).toString('hex');
  const ok = k === 'f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e' && look(block('IEEE', 'password')).name === 'IEEE' && look(block('Open Cafe', '')).open;
  console.log(ok ? 'selftest passed' : 'SELFTEST FAILED'); process.exit(ok ? 0 : 1);
} else if (cmd === 'show') {
  if (!fs.existsSync(file)) { console.log('No network is laid by: ' + file); process.exit(2); }
  const l = look(fs.readFileSync(file));
  if (!l) { console.log('That file is not a WiFi block: ' + file); process.exit(1); }
  console.log(`Network "${l.name}", ${l.open ? 'open (no password)' : 'with its key (not shown)'}`);
} else if (cmd === 'make') {
  const lines = fs.readFileSync(0, 'utf8').replace(/^\uFEFF/, '').split(/\r?\n/);
  const name = (lines[0] || ''), pass = lines[1] || '';
  try {
    const b = block(name, pass);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, b);
    console.log(`Written: network "${name}", ${pass ? 'with its key (the password itself is not kept)' : 'open (no password)'}`);
    console.log('  ' + file);
  } catch (e) { console.log('Nothing written: ' + e.message); process.exit(1); }
} else if (cmd) { console.log('node wifi-block.mjs make [file] | show [file] | selftest'); process.exit(2); }
