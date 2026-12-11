// the build PC's side of the phone's cable (5 Dec 2026). Vereonix: "the ideal way of working would be I connect phone via USB and you
// can just diagnose see all info etc", and before it "set it up so the laptop can communicate directly with the phone and
// push updates etc via usb, and you can do full diagnostics etc and check pins". Starnet OS serves a line on the phone's
// USB (os/cable.c); this talks down it. Node core only.
//   node cable/phone.mjs find                    what of the phone is on USB now, and which COM port is the cable
//   node cable/phone.mjs                         a prompt: the phone's own commands (help lists them), and these:
//   node cable/phone.mjs <command ...>           one command, as: state, log 50, cat /proc/interrupts, peek 0xa8600000 8
//   node cable/phone.mjs screen [file.png]       what is on its screen, as a PNG
//   node cable/phone.mjs push <file> <on phone>  a file onto the phone; pull <on phone> <file> the other way
//   node cable/phone.mjs update [init]           the newest build of Starnet OS put on the phone and run at once
//                                                        (until its next start: a lasting one is a new NBH)
//   node cable/phone.mjs boot [check] [image]    a whole new kernel (kbuild\out\starnet-mozart.bin) started on the
//                                                        phone, nothing flashed (kload.c); "check" only checks it would
//                                                        work. Until the phone is switched off
//   node cable/phone.mjs flash <image> [untried] a kernel written into the phone's flash (NK) for good (nandio.c):
//                                                        only the one it runs now, unless "untried"; needs the NBH whose
//                                                        table ends at NK flashed once (9 Dec). USB or --wifi alike
//   node cable/phone.mjs report [folder]         everything worth reading at once, into a folder on the build PC
//   node cable/phone.mjs wait [seconds]          until the phone answers
//   node cable/phone.mjs console                 the kernel's own console (the USB line's first port), as it prints
//   node cable/phone.mjs ports                   every USB port as the build PC's own hubs see it (usb-ports.ps1), which
//                                                        find also shows when the cable's own port is not there
// Where: --port <n> a sandbox's cable on 127.0.0.1 (its page's port + 4); --com COM7 a COM port by name; --wifi <address>
// the phone on the house WiFi (TCP 8795, or address:port; "auto" looks for it on the build PC's own networks); with none of
// them the phone is found on USB by its id (Linux's USB serial gadget, 0525:A4A7; the cable is its second port, MI_02),
// and when it is not on USB, on the WiFi. Over WiFi the phone asks for proof of the key built into its image
// (C:\StarnetOS-tools\kbuild\secret\cable.key, or --key <file>); the key itself is never sent (6 Dec 2026, Vereonix: "yes
// add wifi"). find also says whether it answers on the WiFi.
// Exit 0 done, 1 the phone said no, 2 no phone.
import fs from 'node:fs';
import path from 'node:path';
import net from 'node:net';
import zlib from 'node:zlib';
import readline from 'node:readline';
import crypto from 'node:crypto';
import os from 'node:os';
import { spawn, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const TOOLS = process.env.STARNET_OS_TOOLS || 'C:/StarnetOS-tools';
const argv = process.argv.slice(2);
const opt = n => { const i = argv.indexOf('--' + n); if (i < 0) return null; const v = argv[i + 1]; argv.splice(i, 2); return v; };
const PORT = opt('port') || process.env.STARNET_CABLE_PORT, COM = opt('com');
const WIFI = opt('wifi') || process.env.STARNET_CABLE_WIFI, KEYFILE = opt('key') || process.env.STARNET_CABLE_KEY || path.join(TOOLS, 'kbuild', 'secret', 'cable.key');

export const fnv = (buf, h = 0x811c9dc5) => { for (const b of buf) { h ^= b; h = Math.imul(h, 16777619) >>> 0; } return h >>> 0; };
const hex8 = n => n.toString(16).padStart(8, '0');
const sleep = ms => new Promise(ok => setTimeout(ok, ms));

// ---- the phone on USB ------------------------------------------------------------------------
const KINDS = [[/VID_0525&PID_A4A7&MI_02/i, 'Starnet OS, the cable (its second USB port)'], [/VID_0525&PID_A4A7&MI_00/i, 'Starnet OS, the kernel console (its first USB port)'],
  [/VID_0525&PID_A4A7/i, 'Starnet OS, as one COM port only: the kernel console (Windows took the whole device as one port: the kernel before patches/g-serial-composite, 6 Dec)'], [/VID_0525/i, 'Linux USB gadget, not the serial one'],
  [/VID_0BB4&PID_00CE/i, 'the phone on its bootloader screen (HTC)'], [/VID_0BB4/i, 'an HTC device'], [/VID_045E&PID_04EC/i, 'the phone running Windows Phone']];
export function usb() {
  const ps = "Get-CimInstance Win32_PnPEntity | Where-Object { $_.PNPDeviceID -match '^USB\\\\VID_(0525|0BB4|045E)' } | ForEach-Object { $_.PNPDeviceID + \"`t\" + $_.Name + \"`t\" + $_.Status }";
  const r = spawnSync('powershell', ['-NoProfile', '-Command', ps], { encoding: 'utf8', windowsHide: true });
  return (r.stdout || '').split(/\r?\n/).filter(Boolean).map(l => { const [id, name = '', status = ''] = l.split('\t'); const k = KINDS.find(([re]) => re.test(id));
    return { id, name, status, what: k ? k[1] : 'something else', com: (/\((COM\d+)\)/.exec(name) || [])[1] || null }; });
}
const comFor = mi => { const d = usb().find(x => new RegExp('VID_0525&PID_A4A7&MI_' + mi, 'i').test(x.id) && x.com); return d ? d.com : null; };
// the console when Windows made the whole device one COM port (6 Dec, the fourth start): that port is the first, the console
const comConsole = () => comFor('00') || (usb().find(x => /VID_0525&PID_A4A7\\/i.test(x.id) && x.com) || {}).com || null;
// every USB port as the build PC's own hubs see it (6 Dec, the fourth start: two cables gave the phone a session and Windows
// nothing at all, and only the hubs' own answer showed no port felt it; then the phone's class and interfaces)
export function hubPorts() {
  const r = spawnSync('powershell', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', path.join(here, 'usb-ports.ps1')], { encoding: 'utf8', windowsHide: true, timeout: 60000 });
  return (r.stdout || '').trimEnd() || ('no answer from usb-ports.ps1' + (r.stderr ? ': ' + r.stderr.trim().split(/\r?\n/)[0] : ''));
}
const freePort = () => new Promise((ok, no) => { const s = net.createServer(); s.on('error', no); s.listen(0, '127.0.0.1', () => { const p = s.address().port; s.close(() => ok(p)); }); });
const tcp = port => new Promise((ok, no) => { const s = net.connect(port, '127.0.0.1'); s.once('connect', () => { s.setNoDelay(true); ok(s); }); s.once('error', no); });
let bridge = null;
async function viaCom(com) {
  const port = await freePort();
  bridge = spawn('powershell', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', path.join(here, 'serial-tcp.ps1'), '-Com', com, '-Port', String(port)], { windowsHide: true });
  await new Promise((ok, no) => { let t = ''; const tm = setTimeout(() => no(new Error('the bridge to ' + com + ' did not start')), 20000);
    bridge.stdout.on('data', d => { t += d; if (/READY/.test(t)) { clearTimeout(tm); ok(); } else if (/^NO /m.test(t)) { clearTimeout(tm); no(new Error(t.trim())); } });
    bridge.on('exit', () => { clearTimeout(tm); no(new Error('the bridge to ' + com + ' stopped: ' + t.trim())); }); });
  return tcp(port);
}
process.on('exit', () => { if (bridge) try { bridge.kill(); } catch { /* gone */ } });
// ---- the same over WiFi (6 Dec) ---------------------------------------------------------------
const NET_PORT = 8795;
const tcpTo = (host, port, ms = 4000) => new Promise((ok, no) => {
  const s = net.connect(port, host), t = setTimeout(() => { s.destroy(); no(new Error('nothing answers at ' + host + ':' + port)); }, ms);
  s.once('connect', () => { clearTimeout(t); s.setNoDelay(true); s.setKeepAlive(true, 30000); ok(s); }); s.once('error', e => { clearTimeout(t); no(e); });
});
const haveKey = (file = KEYFILE) => fs.existsSync(file);
function cableKey(file = KEYFILE) {
  if (!haveKey(file)) throw new Error('no cable key at ' + file + ': the phone\'s image is built with it (kbuild.mjs makes it)');
  const h = fs.readFileSync(file, 'utf8').trim(); if (!/^[0-9a-f]{64}$/i.test(h)) throw new Error(file + ' is not a cable key'); return Buffer.from(h, 'hex');
}
// The phone's first word on the WiFi way in is "= KEY <32 hex digits>"; a knock reads it and keeps the line open.
async function knock(host, port, ms = 4000) {
  const c = new Cable(await tcpTo(host, port, ms), 'wifi ' + host + ':' + port);
  try { const l = await c.line(3000), m = /^= KEY ([0-9a-f]{32})$/.exec(l); if (!m) throw new Error('not Starnet OS on ' + host + ':' + port + ': ' + l.slice(0, 60)); c.nonce = m[1]; return c; }
  catch (e) { c.close(); throw e; }
}
// The answer: the HMAC-SHA1 of "starnet cable <the digits>" under the key, as cable.c works it out
async function prove(c, file = KEYFILE) {
  c.keyFile = file; c.send('key ' + crypto.createHmac('sha1', cableKey(file)).update('starnet cable ' + c.nonce).digest('hex'));
  const r = await c.line(10000);
  if (!r.startsWith('= OK')) { c.close(); throw new Error('the phone refused the key (' + r + '): this PC\'s key is not the one in its image'); }
  return c;
}
// Starnet OS on the house network: every address of the build PC's own private /24s knocked on at once. Knocks only, each left
// at once (the phone notes "it left without a key"); the one kept, if keep, is proved by its caller.
export async function scan({ keep = false, say = () => {} } = {}) {
  const mine = Object.values(os.networkInterfaces()).flat().filter(a => a && a.family === 'IPv4' && !a.internal && /^(192\.168|10)\./.test(a.address));
  const found = [];
  for (const a of mine) {
    const base = a.address.split('.').slice(0, 3).join('.'); say('looking for the phone on ' + base + '.0/24');
    const hosts = []; for (let i = 1; i < 255; i++) if (base + '.' + i !== a.address) hosts.push(base + '.' + i);
    await Promise.all(hosts.map(async h => { try { const c = await knock(h, NET_PORT, 1500); if (keep && !found.length) found.push(c); else { found.push(h); c.close(); } } catch { /* nothing there */ } }));
  }
  return found;
}
async function wifi(addr, file = KEYFILE) {
  if (!addr || addr === 'auto') {
    cableKey(file);
    const f = await scan({ keep: true }); const c = f.find(x => typeof x !== 'string');
    if (!c) throw new Error('the phone does not answer on the WiFi (nothing on port ' + NET_PORT + ' on this PC\'s networks)');
    return prove(c, file);
  }
  const m = /^(.*?)(?::(\d+))?$/.exec(addr); return prove(await knock(m[1], Number(m[2] || NET_PORT)), file);
}
// Any way in, as a Cable: the one asked for, else USB, else the WiFi
async function reach(where = {}) {
  const w = where.wifi || (!where.port && !where.com ? WIFI : null);
  if (w) return wifi(w, where.key || KEYFILE);
  try { const { sock, where: at } = await connect(where); return new Cable(sock, at); }
  catch (e) {
    if (where.port || where.com || PORT || COM || !haveKey()) throw e;
    try { return await wifi('auto'); } catch (e2) { throw new Error(e.message + '; and over WiFi: ' + e2.message); }
  }
}
export async function connect(where = {}) {
  const port = where.port || PORT, com = where.com || COM;
  if (port) return { sock: await tcp(Number(port)), where: '127.0.0.1:' + port };
  const c = com || comFor('02');
  if (!c) { const any = usb(); throw new Error(any.length ? 'no cable port on USB; seen: ' + any.map(d => d.what + (d.com ? ' ' + d.com : '')).join('; ') : 'nothing of the phone on USB'); }
  return { sock: await viaCom(c), where: c };
}

// ---- the line --------------------------------------------------------------------------------
export class Cable {
  constructor(sock, where) {
    this.s = sock; this.where = where; this.buf = ''; this.lines = []; this.wake = null; this.closed = false;
    sock.setEncoding('utf8');
    sock.on('data', d => { this.buf += d; let i; while ((i = this.buf.indexOf('\n')) >= 0) { let l = this.buf.slice(0, i); this.buf = this.buf.slice(i + 1); if (l.endsWith('\r')) l = l.slice(0, -1); this.lines.push(l); } if (this.wake) this.wake(); });
    sock.on('close', () => { this.closed = true; if (this.wake) this.wake(); }); sock.on('error', () => {});
  }
  async line(ms) {
    while (!this.lines.length) {
      if (this.closed) throw new Error('the cable closed');
      await new Promise((ok, no) => { const t = setTimeout(() => { this.wake = null; no(new Error('no answer in ' + Math.round(ms / 1000) + ' s')); }, ms); this.wake = () => { clearTimeout(t); this.wake = null; ok(); }; });
    }
    return this.lines.shift();
  }
  send(l) { this.s.write(l + '\n'); }
  // Back in step: whatever an earlier command left (a transfer cut short, a put still waiting) is read and set aside.
  async sync(ms = 30000) {
    const tok = 's' + Math.random().toString(36).slice(2, 10), stray = [], end = Date.now() + ms;
    this.send('.'); this.send('sync ' + tok);
    for (;;) { const l = await this.line(Math.max(1, end - Date.now())); if (l === '= OK ' + tok) return stray; stray.push(l); }
  }
  // One command: its rows (or each to row()), then how it ended. ms is how long a quiet line may last, not the whole.
  async cmd(l, { row, ms = 30000 } = {}) {
    this.send(l); const rows = [];
    for (;;) {
      const x = await this.line(ms);
      if (x.startsWith('|')) { if (row) row(x.slice(1)); else rows.push(x.slice(1)); continue; }
      if (x.startsWith('= OK') || x.startsWith('= ERR')) { const ok = x.startsWith('= OK'); return { ok, end: x.slice(ok ? 4 : 5).trim(), rows }; }
      // anything else is not an answer: the kernel's console, if it ever shares the line
    }
  }
  async bytes(l, ms) { const parts = []; const r = await this.cmd(l, { ms, row: t => parts.push(Buffer.from(t, 'base64')) }); return { ...r, data: Buffer.concat(parts) }; }
  close() { try { this.s.destroy(); } catch { /* gone */ } }
}
export async function open(where, { wait = 0 } = {}) {
  const until = Date.now() + wait * 1000;
  for (;;) {
    try { const c = await reach(where); try { await c.sync(5000); return c; } catch (e) { c.close(); throw e; } }
    catch (e) { if (Date.now() >= until) throw e; await sleep(1500); }
  }
}

// ---- what comes back -------------------------------------------------------------------------
function png(w, h, rgb) {
  const raw = Buffer.alloc((w * 3 + 1) * h);
  for (let y = 0; y < h; y++) rgb.copy(raw, y * (w * 3 + 1) + 1, y * w * 3, (y + 1) * w * 3);
  const chunk = (type, data) => { const len = Buffer.alloc(4), crc = Buffer.alloc(4), td = Buffer.concat([Buffer.from(type), data]); len.writeUInt32BE(data.length); crc.writeUInt32BE(zlib.crc32(td) >>> 0); return Buffer.concat([len, td, crc]); };
  const ih = Buffer.alloc(13); ih.writeUInt32BE(w, 0); ih.writeUInt32BE(h, 4); ih[8] = 8; ih[9] = 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ih), chunk('IDAT', zlib.deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]);
}
export async function screen(c) {
  let fb = null, rgb = null; const parts = [];
  const r = await c.cmd('screen', { row: t => { if (t.startsWith('fb ')) fb = t.split(' ').slice(1).map(Number); else if (t.startsWith('rgb ')) rgb = t.split(' ').slice(1).map(Number); else parts.push(Buffer.from(t, 'base64')); } });
  if (!r.ok) throw new Error('screen: ' + r.end);
  const [w, h, bpp, stride] = fb, raw = Buffer.concat(parts), B = bpp / 8, out = Buffer.alloc(w * h * 3);
  if (raw.length < stride * h) throw new Error('screen: ' + raw.length + ' bytes of ' + stride * h);
  const ch = (v, off, len) => { const m = 2 ** len - 1; return m ? Math.round(Math.floor(v / 2 ** off) % (m + 1) * 255 / m) : 0; };
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const o = y * stride + x * B, v = B === 2 ? raw.readUInt16LE(o) : B === 3 ? raw[o] | raw[o + 1] << 8 | raw[o + 2] << 16 : raw.readUInt32LE(o), p = (y * w + x) * 3;
    out[p] = ch(v, rgb[0], rgb[1]); out[p + 1] = ch(v, rgb[2], rgb[3]); out[p + 2] = ch(v, rgb[4], rgb[5]);
  }
  return { png: png(w, h, out), w, h, bpp };
}
export async function pull(c, remote) {
  const r = await c.bytes('get ' + remote);
  if (!r.ok) throw new Error(r.end);
  const [size, sum] = r.end.split(' '); if (Number(size) !== r.data.length || parseInt(sum, 16) !== fnv(r.data)) throw new Error('came over wrong: ' + r.data.length + ' bytes, sum ' + hex8(fnv(r.data)) + ', the phone said ' + r.end);
  return r.data;
}
export async function push(c, data, remote, onProgress) {
  c.send('put ' + remote + ' ' + data.length + ' ' + hex8(fnv(data)));
  for (let i = 0; i < data.length; i += 768) { c.send(data.subarray(i, i + 768).toString('base64')); if (onProgress && i % (768 * 256) === 0) onProgress(i, data.length); }
  for (;;) { const x = await c.line(60000); if (x.startsWith('= OK')) return x.slice(4).trim(); if (x.startsWith('= ERR')) throw new Error(x.slice(5).trim()); }
}
const buildOf = rows => { const m = /^build (\d+) bytes, sum ([0-9a-f]{8})/m.exec(rows.join('\n')); return m ? { size: Number(m[1]), sum: m[2] } : null; };
// The version list (8 Dec; Vereonix: "we need a versioning name/number system, i can see change on the phone, but i've no idea what
// version this is"): kernel/versions.json, where kbuild.mjs keeps each kernel's number, SOS <n>.0 once flashed. A test
// update puts on is the next SOS <n>.<t> over the image the phone runs (0 for one from before the numbers), kept there under
// tests once it runs. The sandbox's image (SANDBOX) gives no number, so tests of the sandbox leave the list alone.
const VERSIONS = new URL('../kernel/versions.json', import.meta.url);
const readVersions = () => { const v = JSON.parse(fs.readFileSync(VERSIONS, 'utf8')); if (!Array.isArray(v.versions)) throw new Error('versions.json has no list'); return v; };
// The newest Starnet OS onto the phone, run at once in place of the one running. Until the phone's next start.
export async function update(c, file, say = console.log) {
  const data = fs.readFileSync(file), want = { size: data.length, sum: hex8(fnv(data)) };
  const h0 = (await c.cmd('hello')).rows, was = buildOf(h0);
  if (was && was.size === want.size && was.sum === want.sum) { say('the phone already runs this build (' + want.size + ' bytes, sum ' + want.sum + ')'); return c; }
  // which image the phone runs: hello's "release <name>," (none, or no version row at all: an image from before the numbers)
  const vrow = h0.find(l => l.startsWith('version ')), rel = vrow ? (/release ([^,]+),/.exec(vrow) || [])[1] : 'none';
  const over = !rel || rel === 'none' ? 0 : /^\d+$/.test(rel) ? Number(rel) : null; let t = null;
  if (over !== null) try { t = (readVersions().tests || []).filter(x => x.over === over).reduce((m, x) => Math.max(m, x.t | 0), 0) + 1; } catch (e) { say('no test number (' + e.message + ')'); }
  say('sending ' + path.basename(file) + ', ' + data.length + ' bytes' + (t ? ', to be SOS ' + over + '.' + t + ' TEST' : '') + '...'); const t0 = Date.now();
  await push(c, data, '/tmp/init-new'); say('sent in ' + ((Date.now() - t0) / 1000).toFixed(1) + ' s, checked');
  // when it was added, by this PC's clock (the phone has none it can trust), and its number: one line, as the cable's
  // write takes one; the lock screen shows both in the test colour (8 Dec, os.c versionLook)
  const d = new Date(), p2 = x => String(x).padStart(2, '0'), added = d.getFullYear() + '-' + p2(d.getMonth() + 1) + '-' + p2(d.getDate()) + ' ' + p2(d.getHours()) + ':' + p2(d.getMinutes());
  const st = await c.cmd('write /tmp/init-new.added ' + added + (t ? ' ' + over + '.' + t : '')); if (!st.ok) say('could not stamp it (' + st.end + '): the lock screen will say SOS TEST BUILD alone');
  const r = await c.cmd('exec /tmp/init-new'); if (!r.ok) throw new Error('exec: ' + r.end);
  say('the phone is starting it...'); await sleep(1500);
  const where = c.where; let stray = [];
  for (let i = 0; i < 30; i++) { try { stray = await c.sync(3000); break; } catch (e) { if (c.closed) { c = await open(where.startsWith('wifi ') ? { wifi: where.slice(5), key: c.keyFile } : where.startsWith('127.') ? { port: where.split(':')[1] } : { com: where }, { wait: 60 }); break; } } }
  const bad = stray.find(l => l.startsWith('= ERR exec')); if (bad) throw new Error('the phone could not start it: ' + bad.slice(5));
  const hi = (await c.cmd('hello')).rows, now = buildOf(hi);
  if (!now || now.size !== want.size || now.sum !== want.sum) throw new Error('the phone answers, but runs ' + JSON.stringify(now) + ', not ' + JSON.stringify(want));
  say('the phone runs it now: ' + want.size + ' bytes, sum ' + want.sum);
  if (t) try { const v = readVersions(), m = fs.statSync(file).mtime, built = m.getFullYear() + '-' + p2(m.getMonth() + 1) + '-' + p2(m.getDate()) + ' ' + p2(m.getHours()) + ':' + p2(m.getMinutes());
    (v.tests ||= []).push({ version: over + '.' + t, over, t, added, built, file: path.basename(file), size: want.size, sum: want.sum });
    fs.writeFileSync(VERSIONS, JSON.stringify(v, null, 1) + '\n'); say('kept as SOS ' + over + '.' + t + ' in kernel/versions.json'); } catch (e) { say('SOS ' + over + '.' + t + ' could not be kept: ' + e.message); }
  const ver = hi.find(l => l.startsWith('version ')); if (ver) say('its lock screen says: ' + ver.slice(8).replace(/ \(.*$/, ''));
  return c;
}
// A whole new kernel started on the phone over the cable, nothing flashed (9 Dec; Vereonix: "the main point of the USB and WIFI
// is so you can push updates to the device, so I never need to use the SD card"). kload.c, built here with Zig as Starnet OS
// is, and the kernel image (kbuild's starnet-mozart.bin, Starnet's loader in front, as the NBH holds it) go to /tmp; kload
// checks everything there and, unless only checking, points the kernel's restart at its copier and restarts into the new
// kernel. Until the phone is switched off: a lasting one is still a flash.
export function buildKload(say = console.log) { return buildTool('kload', say); }
// a small static program of handset/cable for the phone (kload, nandio), built with Zig as Starnet OS is, when its .c is newer
export function buildTool(name, say = console.log) {
  const src = path.join(here, name + '.c'), out = path.join(TOOLS, 'out', name);
  if (fs.existsSync(out) && fs.statSync(out).mtimeMs > fs.statSync(src).mtimeMs) return out;
  const zigDir = fs.readdirSync(path.join(TOOLS, 'zig'))[0]; say('building ' + name + '...');
  const r = spawnSync(path.join(TOOLS, 'zig', zigDir, 'zig.exe'), ['cc', '-target', 'arm-linux-musleabihf', '-mcpu=cortex_a8', '-Os', '-static', '-s', '-Wall', '-Wextra', '-o', out, src],
    { encoding: 'utf8', env: { ...process.env, ZIG_GLOBAL_CACHE_DIR: path.join(TOOLS, 'zig-cache'), ZIG_LOCAL_CACHE_DIR: path.join(TOOLS, 'zig-cache') } });
  if (r.status !== 0) throw new Error(name + ' would not build:\n' + (r.stderr || r.stdout));
  if (r.stderr && r.stderr.trim()) say(r.stderr.trim());
  return out;
}
export async function boot(c, image, say = console.log, { go = true } = {}) {
  const kl = buildKload(say), data = fs.readFileSync(image), kd = fs.readFileSync(kl);
  say('kernel image ' + image + ': ' + data.length + ' bytes, sha256 ' + crypto.createHash('sha256').update(data).digest('hex').slice(0, 16) + '...');
  const h0 = (await c.cmd('hello')).rows, k0 = (h0.find(l => l.startsWith('kernel ')) || '').slice(7);
  say('the phone runs now: ' + k0);
  say('sending kload (' + kd.length + ' bytes)...'); await push(c, kd, '/tmp/kload');
  const t0 = Date.now(); say('sending the kernel...'); await push(c, data, '/tmp/kernel.bin', (i, n) => say('  ' + Math.round(100 * i / n) + '%'));
  say('sent in ' + ((Date.now() - t0) / 1000).toFixed(1) + ' s, its sum checked by the phone');
  const seen = [], chk = await c.cmd('run /tmp/kload check /tmp/kernel.bin', { row: t => { seen.push(t); say('  ' + t); }, ms: 75000 });
  if (!chk.ok || chk.end !== 'exit 0' || !seen.some(l => l.startsWith('CHECKED'))) throw new Error('kload check failed (' + chk.end + '): nothing was changed');
  if (!go) { say('CHECKED, nothing changed. "boot" without "check" starts it.'); return c; }
  say('starting the new kernel: the cable goes now, and comes back from it');
  try { await c.cmd('run /tmp/kload go /tmp/kernel.bin', { row: t => say('  ' + t), ms: 60000 }); say('the phone came back from kload without restarting: nothing changed'); return c; }
  catch (e) { if (!c.closed) throw e; }
  try { c.close(); } catch {}
  await sleep(8000); say('waiting for the phone to come back (up to 4 minutes)...');
  const n = await open({}, { wait: 240 }); const h1 = (await n.cmd('hello')).rows, k1 = (h1.find(l => l.startsWith('kernel ')) || '').slice(7);
  say('back on ' + n.where + ': kernel ' + k1);
  const ver = h1.find(l => l.startsWith('version ')); if (ver) say('its lock screen says: ' + ver.slice(8).replace(/ \(.*$/, ''));
  say(k1 && k1 !== k0 ? 'THE NEW KERNEL RUNS (not flashed: switched off, the phone starts its flashed one again)' : 'the phone answers, but its kernel line is the same as before');
  return n;
}
// A kernel written into the phone's flash for good, over USB or the WiFi alike (9 Dec; Vereonix: "point of wifi/usb is to push
// changes to the device permanently", then "the latest kernel/OS on the device via USB permanently, and then for temp and
// permanent updates over WIFI"). Temporary is `boot`; this is permanent. nandio.c does the writing into NK (blocks 360 to
// 386), which the bootloader opens to Linux only when the partition table ends at NK (the NBH nbh.mjs packs since 9 Dec,
// flashed once from the card): handset-nand.md. Only the kernel the phone runs now goes in, so a kernel reaches flash only
// once it has come up on the phone (versions.json's `made` against hello's kernel line); "untried" passes that by. Once
// started, nandio writes by itself on the phone and a cable pulled or a WiFi drop changes nothing: this reads its log,
// coming back in if the cable went, until FLASHED or NOT FLASHED. Nothing is restarted: a warm restart of the running
// phone hangs at the loader's two marks (9 Dec), so the kernel written is the one running, and a switch off and on
// starts it from flash.
const MON = { Jan: 1, Feb: 2, Mar: 3, Apr: 4, May: 5, Jun: 6, Jul: 7, Aug: 8, Sep: 9, Oct: 10, Nov: 11, Dec: 12 };
export const kernelMade = line => { const m = /\w{3} (\w{3}) +(\d+) (\d\d):(\d\d):\d\d \w+ (\d{4})/.exec(line || ''); if (!m || !MON[m[1]]) return null;
  const p2 = x => String(x).padStart(2, '0'); return m[5] + '-' + p2(MON[m[1]]) + '-' + p2(m[2]) + ' ' + m[3] + ':' + m[4]; };
export async function flash(c, image, say = console.log, { untried = false } = {}) {
  const data = fs.readFileSync(image), sha = crypto.createHash('sha256').update(data).digest('hex');
  if (data.length < 0x2000 || data[3] !== 0xEA || data.subarray(0x40, 0x44).toString('latin1') !== 'ECEC') throw new Error(image + ' is not a kernel image with Starnet\'s loader in front');
  let v = null, ent = null; try { v = readVersions(); ent = v.versions.find(x => x.mozart === sha) || null; } catch (e) { say('versions.json: ' + e.message); }
  say('kernel image ' + image + ': ' + data.length + ' bytes, sha256 ' + sha.slice(0, 16) + '...' + (ent ? ', SOS ' + ent.n + '.0, made ' + ent.made : ', not in versions.json'));
  const h0 = (await c.cmd('hello')).rows, k0 = (h0.find(l => l.startsWith('kernel ')) || '').slice(7), made = kernelMade(k0);
  say('the phone runs now: ' + k0 + ' (on ' + c.where + ')');
  if (!untried) {
    if (!ent) throw new Error('nothing says this image has run on the phone (it is not in kernel/versions.json): start it with boot first, or say untried. Nothing written');
    if (made !== ent.made) throw new Error('the phone runs a kernel made ' + (made || '?') + ', not this one (made ' + ent.made + '): start it with boot first and flash it once it has worked, or say untried. Nothing written');
  }
  const nb = fs.readFileSync(buildTool('nandio', say));
  say('sending nandio (' + nb.length + ' bytes)...'); await push(c, nb, '/tmp/nandio');
  const t0 = Date.now(); say('sending the kernel...'); await push(c, data, '/tmp/kernel-nk.bin', (i, n) => say('  ' + Math.round(100 * i / n) + '%'));
  say('sent in ' + ((Date.now() - t0) / 1000).toFixed(1) + ' s, its sum checked by the phone');
  const tbl = []; const r0 = await c.cmd('run /tmp/nandio nk', { row: t => { tbl.push(t); say('  ' + t); }, ms: 75000 });
  if (!r0.ok || r0.end !== 'exit 0') throw new Error('nandio could not read the partition table (' + r0.end + '). Nothing written');
  const parts = tbl.filter(l => /^\s*\S+\s+type 0x[0-9a-f]+ blocks /.test(l));
  if (!parts.some(l => /^\s*NK\s+type 0x23 blocks 360 to 386/.test(l))) throw new Error('NK is not at blocks 360 to 386 in this table. Nothing written');
  if (!/^\s*NK\s/.test(parts[parts.length - 1] || '')) throw new Error('the partition table goes on past NK, so the bootloader has not opened NK to Linux and every write would be refused: this needs the NBH whose table ends at NK, flashed once from the card (handset-nand.md). Nothing written');
  const st = []; const r1 = await c.cmd('run /tmp/nandio flash /tmp/kernel-nk.bin sure', { row: t => { st.push(t); say('  ' + t); }, ms: 75000 });
  if (!r1.ok || r1.end !== 'exit 0' || !st.some(l => l.startsWith('STARTED'))) throw new Error('nandio would not start (' + r1.end + '). Nothing written');
  say('WRITING THE FLASH: nandio goes on by itself on the phone; reading its log');
  const where = c.where, again = () => open(where.startsWith('wifi ') ? { wifi: where.slice(5), key: c.keyFile } : where.startsWith('127.') ? { port: where.split(':')[1] } : { com: where }, { wait: 120 });
  let seen = 0, end = null;
  for (const until = Date.now() + 300000; !end && Date.now() < until;) {
    await sleep(2000); let r;
    try { r = await c.cmd('cat /tmp/nandio-flash.log', { ms: 20000 }); }
    catch (e) { if (!c.closed) throw e; say('the cable went; the flash goes on by itself. Coming back in...'); c = await again(); continue; }
    if (!r.ok) continue;
    for (const l of r.rows.slice(seen)) say('  ' + l); seen = r.rows.length;
    end = r.rows.find(l => /^(NOT )?FLASHED/.test(l)) || null;
  }
  if (!end) throw new Error('no end in /tmp/nandio-flash.log after 5 minutes: read it with "cat /tmp/nandio-flash.log" before anything else, and do not switch the phone off');
  if (end.startsWith('NOT')) throw new Error('NOT FLASHED. ' + end + '. The kernel running now is untouched, but do not switch the phone off: run flash again, or the card');
  if (ent && v) try { const d = new Date(), p2 = x => String(x).padStart(2, '0');
    (ent.nk ||= []).push({ at: d.getFullYear() + '-' + p2(d.getMonth() + 1) + '-' + p2(d.getDate()) + ' ' + p2(d.getHours()) + ':' + p2(d.getMinutes()), over: where });
    fs.writeFileSync(VERSIONS, JSON.stringify(v, null, 1) + '\n'); } catch (e) { say('could not note it in versions.json: ' + e.message); }
  say('FLASHED' + (ent ? ': SOS ' + ent.n + '.0' : '') + ' is in the phone\'s flash and starts at every start. ' + (made && ent && made === ent.made ? 'It runs now as well, so nothing needs restarting.' : 'The phone still runs its old kernel until it is switched off and on (not restarted: a restart hangs at the loader marks).'));
  return c;
}
// Everything worth reading at once, each to its own file.
export async function report(c, dir, say = console.log) {
  fs.mkdirSync(dir, { recursive: true }); const done = [], failed = [];
  const keep = async (name, line, ms) => { const r = await c.cmd(line, { ms }); fs.writeFileSync(path.join(dir, name + '.txt'), r.rows.join('\n') + '\n= ' + (r.ok ? 'OK ' : 'ERR ') + r.end + '\n'); (r.ok ? done : failed).push(name + (r.ok ? '' : ': ' + r.end)); return r; };
  const ls = async d => { const r = await c.cmd('ls ' + d); return r.ok ? r.rows.map(l => { const m = /^(\S) (\d+) (.*?)(?: -> (.*))?$/.exec(l); return m && { type: m[1], name: m[3], to: m[4] }; }).filter(Boolean) : []; };
  for (const [n, l] of [['hello', 'hello'], ['state', 'state'], ['kernel-log', 'log'], ['os-log', 'oslog'], ['cmdline', 'cat /proc/cmdline'], ['version', 'cat /proc/version'],
    ['interrupts', 'cat /proc/interrupts'], ['iomem', 'cat /proc/iomem'], ['meminfo', 'cat /proc/meminfo'], ['gpio', 'cat /sys/kernel/debug/gpio'], ['clocks', 'cat /sys/kernel/debug/clk/clk_summary'],
    ['deferred', 'cat /sys/kernel/debug/devices_deferred'], ['pinctrl', 'cat /sys/kernel/debug/pinctrl/pinctrl-handles'], ['regulators', 'cat /sys/kernel/debug/regulator/regulator_summary'],
    ['usb-gadget', 'ls /sys/class/udc'], ['mmc', 'ls /sys/class/mmc_host'], ['net', 'ls /sys/class/net'], ['input', 'cat /proc/bus/input/devices']]) { say('  ' + n); await keep(n, l); }
  // the radio side's yes and no, and what the kernel did itself when it said no (6 Dec: the clock driver's state and
  // the registers as it found them, the pin driver's and the USB reset's counts; handset-clocks.md)
  say('  radio side'); { const out = []; for (const m of ['msm_proc_comm', 'qsd8250_direct_clk', 'pinctrl_qsd8250', 'reset_qcom_pcom']) for (const f of await ls('/sys/module/' + m + '/parameters')) { const r = await c.cmd('cat /sys/module/' + m + '/parameters/' + f.name); out.push(m + ' ' + f.name + ' = ' + r.rows.join(' ')); } fs.writeFileSync(path.join(dir, 'radio-side.txt'), out.join('\n') + '\n'); }
  say('  power supplies'); { const out = []; for (const f of await ls('/sys/class/power_supply')) { const r = await c.cmd('cat /sys/class/power_supply/' + f.name + '/uevent'); out.push('[' + f.name + ']', ...r.rows, ''); } fs.writeFileSync(path.join(dir, 'power-supply.txt'), out.join('\n')); }
  say('  which driver took which device'); { const out = []; for (const d of await ls('/sys/bus/platform/drivers')) { const devs = (await ls('/sys/bus/platform/drivers/' + d.name)).filter(x => x.type === 'l' && !['module'].includes(x.name)).map(x => x.name); out.push(d.name + ': ' + (devs.length ? devs.join(', ') : '(none)')); } fs.writeFileSync(path.join(dir, 'drivers.txt'), out.join('\n') + '\n'); }
  say('  i2c buses'); for (const b of (await ls('/dev')).filter(x => /^i2c-\d+$/.test(x.name))) await keep(b.name + '-scan', 'i2cscan ' + b.name.slice(4), 180000);
  say('  kept from the last start'); for (const f of await ls('/sys/fs/pstore')) await keep('pstore-' + f.name, 'cat /sys/fs/pstore/' + f.name);
  say('  the screen'); try { fs.writeFileSync(path.join(dir, 'screen.png'), (await screen(c)).png); done.push('screen'); } catch (e) { failed.push('screen: ' + e.message); }
  fs.writeFileSync(path.join(dir, 'summary.txt'), 'read: ' + done.join(', ') + '\n' + (failed.length ? 'could not read:\n  ' + failed.join('\n  ') + '\n' : ''));
  return { done, failed };
}

// ---- the command line ------------------------------------------------------------------------
async function run(c, words, say) {
  const [w, ...a] = words;
  if (w === 'screen') { const s = await screen(c); const f = a[0] || path.join(TOOLS, 'cable', 'screen-' + new Date().toISOString().replace(/[:.]/g, '-') + '.png'); fs.mkdirSync(path.dirname(f), { recursive: true }); fs.writeFileSync(f, s.png); say(s.w + ' x ' + s.h + ' at ' + s.bpp + ' bits: ' + f); return true; }
  if (w === 'push') { if (a.length < 2) { say('push <file on the build PC> <path on the phone>'); return false; } say(await push(c, fs.readFileSync(a[0]), a[1])); return true; }
  if (w === 'pull') { if (a.length < 2) { say('pull <path on the phone> <file on the build PC>'); return false; } const d = await pull(c, a[0]); fs.writeFileSync(a[1], d); say(d.length + ' bytes, checked: ' + a[1]); return true; }
  if (w === 'update') { await update(c, a[0] || path.join(TOOLS, 'out', 'init'), say); return true; }
  if (w === 'boot') { const check = a[0] === 'check', img = (check ? a[1] : a[0]) || path.join(TOOLS, 'kbuild', 'out', 'starnet-mozart.bin'); const n = await boot(c, img, say, { go: !check }); if (n !== c) n.close(); return true; }
  if (w === 'flash') { const img = a.find(x => x !== 'untried'); if (!img) { say('flash <kernel image> [untried]: the image is always named (a bare default once nearly started the wrong kernel)'); return false; } const n = await flash(c, img, say, { untried: a.includes('untried') }); if (n !== c) n.close(); return true; }
  if (w === 'report') { const d = a[0] || path.join(TOOLS, 'cable', 'report-' + new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19)); say('reading everything into ' + d); const r = await report(c, d, say); say(r.done.length + ' read' + (r.failed.length ? ', ' + r.failed.length + ' could not be: ' + r.failed.join('; ') : '') + '\n' + d); return true; }
  const r = await c.cmd(words.join(' '), { row: t => say(t), ms: w === 'run' ? 75000 : w === 'i2cscan' ? 180000 : 30000 });
  say((r.ok ? '= OK ' : '= ERR ') + r.end); return r.ok;
}
async function consoleLines() {
  const com = COM || comConsole(); if (!com) { console.error('NO CONSOLE: ' + (usb().map(d => d.what).join('; ') || 'nothing of the phone on USB')); process.exit(2); }
  const s = await viaCom(com); s.setEncoding('utf8'); console.log('the kernel console on ' + com + ' (Ctrl+C to stop)'); s.pipe(process.stdout); await new Promise(ok => s.on('close', ok));
}
async function main() {
  const [w, ...a] = argv;
  if (w === 'find') {
    const d = usb(); if (!d.length) console.log('Nothing of the phone on USB.');
    for (const x of d) console.log(x.what + (x.com ? ', ' + x.com : '') + (x.status && x.status !== 'OK' ? ', Windows says ' + x.status : '') + '\n   ' + x.id + '  ' + x.name);
    if (!d.some(x => /VID_0525&PID_A4A7&MI_02/i.test(x.id) && x.com)) console.log('\nNo cable port. the build PC\'s own USB ports, as its hubs see them:\n' + hubPorts() + '\n');
    const f = await scan({ say: t => console.log(t) }); for (const h of f) console.log('Starnet OS\'s cable over WiFi at ' + h + ':' + NET_PORT);
    if (!f.length) console.log('Nothing of the phone on the WiFi.');
    process.exit(d.length || f.length ? 0 : 2);
  }
  if (w === 'console') return consoleLines();
  if (w === 'ports') { console.log(hubPorts()); process.exit(0); }
  let c;
  try { c = await open({}, { wait: w === 'wait' ? Number(a[0] || 120) : 0 }); }
  catch (e) { console.error('NO PHONE: ' + e.message); process.exit(2); }
  if (w === 'wait') { console.log('the phone answers on ' + c.where); c.close(); process.exit(0); }
  if (w) { let ok = false; try { ok = await run(c, argv, t => console.log(t)); } catch (e) { console.error('FAILED: ' + e.message); } c.close(); process.exit(ok ? 0 : 1); }
  console.log('The phone on ' + c.where + '. Its commands: help. Also here: screen, push, pull, update, report. Ctrl+C or exit to leave.');
  const rl = readline.createInterface({ input: process.stdin, output: process.stdout, prompt: 'phone> ' }); rl.prompt();
  for await (const l of rl) {
    const words = l.trim().split(/\s+/).filter(Boolean);
    if (words[0] === 'exit' || words[0] === 'quit') break;
    if (words.length) { try { await run(c, words, t => console.log(t)); } catch (e) { console.log('FAILED: ' + e.message); if (c.closed) { try { c = await open({}, { wait: 30 }); console.log('back on ' + c.where); } catch { console.log('the phone has gone'); break; } } } }
    rl.prompt();
  }
  c.close(); process.exit(0);
}
if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) main();
