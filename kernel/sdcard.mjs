// The phone's SD card, done the same way every time (6 Dec 2026). Vereonix: "if that could be a repeatable programmatic
// thing rather than wasting ai tokens, would be great".
//
// HSPL flashes whatever is on the card's root as MOZAIMG.nbh, when the phone is started into its bootloader.
//   node kernel/sdcard.mjs            what is on the card now (the same as "show")
//   node kernel/sdcard.mjs put [nbh]  the newest Starnet OS file (kbuild\out\starnet-mozart.nbh) onto the card
//   node kernel/sdcard.mjs stock      Windows Phone back onto the card (the Orange UK 1.30 ROM, RUU_signed.nbh)
//   node kernel/sdcard.mjs wipe       the card's MOZAIMG.nbh overwritten with zeros, then deleted
//   node kernel/sdcard.mjs menu       asks which, for Put-Handset-On-SD.cmd
//   --drive E:   a card other than the one removable FAT32 drive found
//
// A Starnet OS file holds the house WiFi key (Setup-Handset-WiFi.cmd built it in) and, since 6 Dec, the cable key, so it is never left lying on a
// card: after the test, "wipe" or "stock". Every copy goes to MOZAIMG.nbh.part, is read back and checked by its
// sha256, and only then takes the name. Node core only. Nothing here flashes: the phone does that, in Vereonix's hands.
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import readline from 'node:readline';
import { execFileSync } from 'node:child_process';

const TOOLS = 'C:\\StarnetOS-tools';
const OUT = path.join(TOOLS, 'kbuild', 'out');
const NEWEST = path.join(OUT, 'starnet-mozart.nbh');
const STOCK = path.join(TOOLS, 'mozart', 'rom-orange-1.30', 'nbh', 'RUU_signed.nbh');
const NAME = 'MOZAIMG.nbh';

const loud = s => console.log('\n  ' + s.toUpperCase() + '\n');
const fail = (s, code = 1) => { loud(s); process.exit(code); };

function sha(file) {
  const h = crypto.createHash('sha256'), fd = fs.openSync(file, 'r'), b = Buffer.alloc(1 << 20);
  try { for (let n; (n = fs.readSync(fd, b, 0, b.length, null)) > 0;) h.update(b.subarray(0, n)); } finally { fs.closeSync(fd); }
  return h.digest('hex');
}

// the removable drives, from Windows itself
function drives() {
  const ps = "Get-CimInstance Win32_LogicalDisk -Filter 'DriveType=2' | Select-Object DeviceID,VolumeName,FileSystem,Size | ConvertTo-Json -Compress";
  let out = '';
  try { out = execFileSync('powershell', ['-NoProfile', '-Command', ps], { encoding: 'utf8', windowsHide: true }).trim(); } catch { return []; }
  if (!out) return [];
  const j = JSON.parse(out); return (Array.isArray(j) ? j : [j]).filter(d => d && d.DeviceID);
}

function card(args) {
  const i = args.indexOf('--drive');
  const want = i >= 0 ? String(args[i + 1] || '').toUpperCase().replace(/[\\/]+$/, '') : '';
  const all = drives();
  if (want) {
    const d = all.find(x => x.DeviceID.toUpperCase() === want);
    if (!d) fail(`${want} is not a removable drive. Removable now: ${all.map(x => x.DeviceID).join(', ') || 'none'}`, 2);
    return d;
  }
  const fat = all.filter(d => /^FAT(32)?$/i.test(d.FileSystem || ''));
  if (!fat.length) fail(all.length ? `No FAT32 card. Removable drives: ${all.map(d => `${d.DeviceID} ${d.FileSystem || 'not formatted'}`).join(', ')}` : 'No SD card found. Put the card in the reader', 2);
  if (fat.length > 1) fail(`More than one card: ${fat.map(d => d.DeviceID).join(', ')}. Say which with --drive`, 2);
  return fat[0];
}

// what a file is, by its sha256: one of ours, the stock ROM, or not known
function known() {
  const m = new Map();
  if (fs.existsSync(OUT)) for (const f of fs.readdirSync(OUT)) if (/^starnet-mozart.*\.nbh$/i.test(f)) m.set(sha(path.join(OUT, f)), f);
  if (fs.existsSync(STOCK)) m.set(sha(STOCK), 'the stock Windows Phone ROM (RUU_signed.nbh)');
  return m;
}
// which version a file of ours is, by its sha256 (8 Dec): nbh.mjs pack adds each NBH to its kernel's number in
// versions.json, the SOS <n> the lock screen shows. '' for a file made before, or one not known
function sosOf(h) {
  try { const v = JSON.parse(fs.readFileSync(new URL('./versions.json', import.meta.url), 'utf8')); const e = v.versions.find(x => (x.nbh || []).some(f => f.sha256 === h)); return e ? 'SOS ' + e.n + '.0' : ''; }
  catch { return ''; }
}

function describe(d) {
  const gb = (Number(d.Size) / 1e9).toFixed(1);
  console.log(`  The card: ${d.DeviceID} "${d.VolumeName || ''}", ${d.FileSystem}, ${gb} GB`);
  const f = d.DeviceID + '\\' + NAME;
  if (!fs.existsSync(f)) { loud(`Nothing to flash on the card (no ${NAME})`); return null; }
  const st = fs.statSync(f), h = sha(f), what = known().get(h);
  console.log(`  ${NAME}: ${st.size.toLocaleString()} bytes, written ${st.mtime.toLocaleString()}`);
  console.log(`  sha256 ${h}`);
  if (!what) loud('It is not a file this PC knows');
  else if (/^starnet/i.test(what)) loud(`It is Starnet OS${sosOf(h) ? ', ' + sosOf(h) : ''}: ${what}. It holds the house keys (WiFi, and the cable key from 6 Dec night on)`);
  else loud(`It is ${what}`);
  return h;
}

function copy(src, d) {
  if (!fs.existsSync(src)) fail(`No file at ${src}`, 2);
  const head = Buffer.alloc(6), fd = fs.openSync(src, 'r'); fs.readSync(fd, head, 0, 6, 0); fs.closeSync(fd);
  if (!/^R000FF/.test(head.toString('latin1'))) fail(`${path.basename(src)} is not an HTC NBH file`, 2);
  const size = fs.statSync(src).size;
  const want = sha(src), dst = d.DeviceID + '\\' + NAME, part = dst + '.part';
  const sf = fs.statfsSync(d.DeviceID + '\\'), free = sf.bavail * sf.bsize;
  if (free < size + (1 << 20)) fail(`Not enough room on the card: ${(free / 1e6).toFixed(0)} MB free, ${(size / 1e6).toFixed(0)} MB needed`);
  console.log(`  Copying ${path.basename(src)} (${size.toLocaleString()} bytes) to ${dst}`);
  if (fs.existsSync(part)) fs.unlinkSync(part);
  fs.copyFileSync(src, part);
  const w = fs.openSync(part, 'r+'); fs.fsyncSync(w); fs.closeSync(w);
  const got = sha(part);
  if (got !== want) { scrub(part); fail(`The copy read back wrong (sha256 ${got.slice(0, 8)}, not ${want.slice(0, 8)}). Nothing was left on the card`); }
  if (fs.existsSync(dst)) scrub(dst);
  fs.renameSync(part, dst);
  if (sha(dst) !== want) fail('The file changed after it was named. Try another card reader');
  console.log(`  Read back: every byte as on this PC. sha256 ${want}`);
  return want;
}

// a file overwritten with zeros, flushed, then deleted: what held the WiFi key is not left on the card's free space
function scrub(f) {
  const size = fs.statSync(f).size, fd = fs.openSync(f, 'r+'), z = Buffer.alloc(1 << 20);
  try { for (let at = 0; at < size; at += z.length) fs.writeSync(fd, z, 0, Math.min(z.length, size - at), at); fs.fsyncSync(fd); } finally { fs.closeSync(fd); }
  fs.unlinkSync(f);
}

async function ask(q) {
  const rl = readline.createInterface({ input: process.stdin, output: process.stdout });
  return new Promise(r => rl.question(q, a => { rl.close(); r(a.trim().toUpperCase()); }));
}

async function main() {
  const args = process.argv.slice(2);
  let cmd = (args.find(a => !a.startsWith('--') && !/^[A-Z]:$/i.test(a)) || 'show').toLowerCase();
  const d = card(args);
  console.log('');
  if (cmd === 'menu') {
    describe(d);
    console.log('  P   put the newest Starnet OS on the card');
    console.log('  S   put Windows Phone (stock) back on the card');
    console.log('  W   wipe the file from the card');
    console.log('  Q   leave it as it is\n');
    const a = await ask('  Which? ');
    cmd = { P: 'put', S: 'stock', W: 'wipe' }[a] || 'quit';
    if (cmd === 'quit') { loud('Left as it is'); return; }
  }
  if (cmd === 'show') { describe(d); return; }
  if (cmd === 'put') {
    const src = args.find(a => /\.nbh$/i.test(a)) || NEWEST;
    const v = sosOf(copy(src, d));
    loud(v ? `Starnet OS ${v} is on the card as ${NAME}. After the flash its lock screen says ${v}` : `Starnet OS is on the card as ${NAME}`);
    loud('It holds the house keys: after the test, wipe or stock');
    console.log('  Nothing is flashed until the phone is started into its bootloader with the card in.');
    return;
  }
  if (cmd === 'stock') {
    copy(STOCK, d);
    loud(`Windows Phone (stock) is on the card as ${NAME}. No key on the card`);
    return;
  }
  if (cmd === 'wipe') {
    const f = d.DeviceID + '\\' + NAME;
    for (const g of [f, f + '.part']) if (fs.existsSync(g)) scrub(g);
    loud(`No ${NAME} on the card now. Overwritten with zeros, then deleted`);
    return;
  }
  fail(`What is ${cmd}? show, put, stock, wipe or menu`, 2);
}

main().catch(e => fail(String(e && e.message || e)));
