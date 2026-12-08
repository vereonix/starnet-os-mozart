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
// The newest Starnet OS onto the phone, run at once in place of the one running. Until the phone's next start.
export async function update(c, file, say = console.log) {
  const data = fs.readFileSync(file), want = { size: data.length, sum: hex8(fnv(data)) };
  const was = buildOf((await c.cmd('hello')).rows);
  if (was && was.size === want.size && was.sum === want.sum) { say('the phone already runs this build (' + want.size + ' bytes, sum ' + want.sum + ')'); return c; }
  say('sending ' + path.basename(file) + ', ' + data.length + ' bytes...'); const t0 = Date.now();
  await push(c, data, '/tmp/init-new'); say('sent in ' + ((Date.now() - t0) / 1000).toFixed(1) + ' s, checked');
  const r = await c.cmd('exec /tmp/init-new'); if (!r.ok) throw new Error('exec: ' + r.end);
  say('the phone is starting it...'); await sleep(1500);
  const where = c.where; let stray = [];
  for (let i = 0; i < 30; i++) { try { stray = await c.sync(3000); break; } catch (e) { if (c.closed) { c = await open(where.startsWith('wifi ') ? { wifi: where.slice(5), key: c.keyFile } : where.startsWith('127.') ? { port: where.split(':')[1] } : { com: where }, { wait: 60 }); break; } } }
  const bad = stray.find(l => l.startsWith('= ERR exec')); if (bad) throw new Error('the phone could not start it: ' + bad.slice(5));
  const now = buildOf((await c.cmd('hello')).rows);
  if (!now || now.size !== want.size || now.sum !== want.sum) throw new Error('the phone answers, but runs ' + JSON.stringify(now) + ', not ' + JSON.stringify(want));
  say('the phone runs it now: ' + want.size + ' bytes, sum ' + want.sum);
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
