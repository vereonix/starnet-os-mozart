// The handset kernel's build machine (2 Dec 2026): Alpine Linux 3.24 for x86 in the QEMU already on the build PC, run
// by the Windows hypervisor (WHPX), so a Linux kernel can be built on a PC with no WSL. It boots from a small
// image made here, keeps its tools and the sources on its own disk (C:\StarnetOS-tools\kbuild\disk.qcow2), and
// talks to this script over QEMU's own network: it fetches a job and files from it, and sends results back.
//   node kernel/kbuild.mjs <job>      jobs are kernel/vm/<job>.sh: setup, kernel, hd2
// exit 0 when the job said it was done. What came back is in C:\StarnetOS-tools\kbuild\out, the whole console in
// kbuild\logs. Node core only; the downloads it serves were fetched with Vereonix's yes (2 Dec).
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import http from 'node:http';
import zlib from 'node:zlib';
import crypto from 'node:crypto';
import { spawn, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const TOOLS = process.env.STARNET_OS_TOOLS || 'C:/StarnetOS-tools';
const KB = path.join(TOOLS, 'kbuild'), OUT = path.join(KB, 'out'), LOGS = path.join(KB, 'logs');
const here = path.dirname(fileURLToPath(import.meta.url));
const PORT = +process.env.KBUILD_PORT || 8931;
const QEMU = path.join(TOOLS, 'qemu');
// What the machine may fetch by name. Nothing else on this PC is reachable from it.
const FILES = {
  minirootfs: path.join(KB, 'dl/alpine/alpine-minirootfs-3.24.4-x86_64.tar.gz'),
  'leo-linux': path.join(KB, 'dl/leo-linux/leo-linux-17e4827.tar.gz'),
  'qemu-hd2': path.join(KB, 'dl/qemu-hd2/qemu-hd2-bb53b5b.tar.gz'),
  keycodemapdb: path.join(KB, 'dl/keycodemapdb/keycodemapdb-f5772a6.tar.gz'),      // QEMU's key tables, not in GitHub's archive
  init: path.join(TOOLS, 'out/init'),
};
// The phone's versions (8 Dec; Vereonix: "start versioning the kernal/OS on the device so on the lock screen I can see what
// version we're on"): each kernel built for the phone is the next number. kernel-in.sh asks GET /release for it and lays it
// in the image as /etc/starnet/release (the number, then when, this PC's time), which Starnet OS shows on the lock screen
// as SOS <n>. A number is kept in kernel/versions.json only once its job has ended well, so a build that fails
// leaves it for the next. A versions.json that will not read gives no number at all, rather than starting again at 1.
const VERSIONS = path.join(here, 'versions.json');
const fnv32 = b => { let h = 0x811c9dc5; for (const x of b) h = Math.imul(h ^ x, 0x01000193) >>> 0; return h.toString(16).padStart(8, '0'); };
function versions() {
  if (!fs.existsSync(VERSIONS)) return { about: 'Each kernel built for the phone, numbered by kernel/kbuild.mjs (8 Dec 2026): Starnet OS shows the number on its lock screen as SOS <n>. Kept once its kernel job ended well; nbh.mjs pack adds the NBH made from it.', versions: [] };
  const v = JSON.parse(fs.readFileSync(VERSIONS, 'utf8')); if (!Array.isArray(v.versions)) throw new Error('versions.json has no list'); return v;
}
function release() {
  const n = versions().versions.reduce((m, x) => Math.max(m, x.n | 0), 0) + 1, d = new Date(), p2 = x => String(x).padStart(2, '0');
  const init = fs.existsSync(FILES.init) ? fs.readFileSync(FILES.init) : null;
  return { n, made: d.getFullYear() + '-' + p2(d.getMonth() + 1) + '-' + p2(d.getDate()) + ' ' + p2(d.getHours()) + ':' + p2(d.getMinutes()), init: init ? init.length + ' bytes, sum ' + fnv32(init) : null };
}
const VMOD =['virtio_blk', 'failover', 'net_failover', 'virtio_net', 'crc16', 'mbcache', 'jbd2', 'ext4', 'af_packet'];

// ---- tar, read and written ------------------------------------------------------------------------
function untar(buf) {
  const out = []; let o = 0, longName = null, pax = {};
  const str = (a, b) => buf.toString('utf8', a, b).replace(/\0[\s\S]*$/, '');
  while (o + 512 <= buf.length) {
    if (buf.subarray(o, o + 512).every(b => b === 0)) break;
    const h = o, size = parseInt(str(h + 124, h + 136).trim() || '0', 8), type = String.fromCharCode(buf[h + 156] || 48);
    const mode = parseInt(str(h + 100, h + 108).trim() || '0', 8) & 0o7777;
    let name = str(h, h + 100), link = str(h + 157, h + 257); const prefix = str(h + 345, h + 500); if (prefix) name = prefix + '/' + name;
    const data = buf.subarray(h + 512, h + 512 + size); o = h + 512 + Math.ceil(size / 512) * 512;
    if (type === 'L') { longName = data.toString('utf8').replace(/\0.*$/, ''); continue; }
    if (type === 'x') { for (const l of data.toString('utf8').split('\n')) { const m = /^\d+ (\w+)=(.*)$/.exec(l); if (m) pax[m[1]] = m[2]; } continue; }
    if (type === 'g') continue;
    if (longName) { name = longName; longName = null; } if (pax.path) name = pax.path; if (pax.linkpath) link = pax.linkpath; pax = {};
    out.push({ name: name.replace(/^\.\//, '').replace(/\/$/, ''), mode, type, link, data });
  }
  return out.filter(e => e.name);
}
function tar(files) {         // [{ name, data }]: plain files, as GNU tar reads them
  const parts = [];
  for (const f of files) {
    const h = Buffer.alloc(512), nm = Buffer.from(f.name);
    if (nm.length > 100) { const cut = f.name.lastIndexOf('/', nm.length - 101 < 0 ? 100 : 155); h.write(f.name.slice(cut + 1), 0); h.write(f.name.slice(0, cut), 345); } else nm.copy(h, 0);
    h.write('0000644\0', 100); h.write('0000000\0', 108); h.write('0000000\0', 116);
    h.write(f.data.length.toString(8).padStart(11, '0') + '\0', 124); h.write(Math.floor(Date.now() / 1000).toString(8).padStart(11, '0') + '\0', 136);
    h.write('        ', 148); h[156] = 48; h.write('ustar\0', 257); h.write('00', 263);
    let sum = 0; for (const b of h) sum += b; h.write(sum.toString(8).padStart(6, '0') + '\0 ', 148);
    parts.push(h, f.data, Buffer.alloc((512 - f.data.length % 512) % 512));
  }
  parts.push(Buffer.alloc(1024)); return Buffer.concat(parts);
}
function walk(dir, base = dir) {
  return fs.readdirSync(dir, { withFileTypes: true }).flatMap(e => e.isDirectory() ? walk(path.join(dir, e.name), base)
    : [{ name: path.relative(base, path.join(dir, e.name)).split(path.sep).join('/'), data: fs.readFileSync(path.join(dir, e.name)) }]);
}
// ---- the machine's boot image: Alpine's mini system, its drivers, and our /init -------------------------
function cpio(files) {
  const parts = []; let ino = 1; const pad = b => Buffer.concat([b, Buffer.alloc((4 - b.length % 4) % 4)]);
  for (const f of [...files, { name: 'TRAILER!!!', mode: 0, data: Buffer.alloc(0) }]) {
    const h = n => (n >>> 0).toString(16).padStart(8, '0'), data = f.data || Buffer.alloc(0), nm = Buffer.from(f.name + '\0');
    parts.push(pad(Buffer.concat([Buffer.from('070701' + [ino++, f.mode, 0, 0, 1, 0, data.length, 0, 0, f.major || 0, f.minor || 0, nm.length, 0].map(h).join('')), nm])), pad(data));
  }
  return Buffer.concat(parts);
}
function vmImage() {
  const img = path.join(KB, 'vm-initrd.gz'), init = path.join(here, 'vm/init.sh');
  if (fs.existsSync(img) && fs.statSync(img).mtimeMs > fs.statSync(init).mtimeMs) return img;
  const ents = untar(zlib.gunzipSync(fs.readFileSync(FILES.minirootfs))), byName = new Map(ents.map(e => [e.name, e])), files = [];
  for (const e of ents) {
    if (e.type === '5') files.push({ name: e.name, mode: 0o40000 | e.mode });
    else if (e.type === '2') files.push({ name: e.name, mode: 0o120777, data: Buffer.from(e.link) });
    else if (e.type === '1') files.push({ name: e.name, mode: 0o100000 | e.mode, data: byName.get(e.link.replace(/^\.\//, ''))?.data });
    else if (e.type === '0') files.push({ name: e.name, mode: 0o100000 | e.mode, data: e.data });
  }
  const kmod = path.join(KB, 'vmkernel/lib/modules'), ver = path.join(kmod, fs.readdirSync(kmod)[0]);
  const dep = fs.readFileSync(path.join(ver, 'modules.dep'), 'utf8').split('\n').map(l => l.split(':')[0]);
  const mods = VMOD.map(m => { const f = dep.find(k => k.endsWith('/' + m + '.ko.gz')); if (!f) throw new Error('no driver ' + m); return { name: m + '.ko', data: zlib.gunzipSync(fs.readFileSync(path.join(ver, f))) }; });
  files.push({ name: 'mods', mode: 0o40755 }, { name: 'mods/list', mode: 0o100644, data: Buffer.from(mods.map(m => m.name).join('\n') + '\n') },
    ...mods.map(m => ({ name: 'mods/' + m.name, mode: 0o100644, data: m.data })), { name: 'w', mode: 0o40755 },
    { name: 'init', mode: 0o100755, data: Buffer.from(fs.readFileSync(init, 'utf8').replace(/\r/g, '')) });
  if (!files.some(f => f.name === 'dev/console')) files.push({ name: 'dev/console', mode: 0o20600, major: 5, minor: 1 });
  fs.writeFileSync(img, zlib.gzipSync(cpio(files), { level: 6 })); return img;
}
// A screen dump from QEMU (binary PPM) as a PNG, so it can be looked at.
export function ppmToPng(ppm) {
  const m = /^P6\s+(\d+)\s+(\d+)\s+255\s/.exec(ppm.toString('latin1', 0, 64)); if (!m) return null;
  const w = +m[1], h = +m[2], px = ppm.subarray(m[0].length), rows = Buffer.alloc((w * 3 + 1) * h);
  for (let y = 0; y < h; y++) px.copy(rows, y * (w * 3 + 1) + 1, y * w * 3, (y + 1) * w * 3);
  const chunk = (t, d) => { const b = Buffer.alloc(12 + d.length); b.writeUInt32BE(d.length, 0); b.write(t, 4, 'latin1'); d.copy(b, 8); b.writeUInt32BE(zlib.crc32(b.subarray(4, 8 + d.length)), 8 + d.length); return b; };
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4); ihdr[8] = 8; ihdr[9] = 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr), chunk('IDAT', zlib.deflateSync(rows)), chunk('IEND', Buffer.alloc(0))]);
}
// ---- the stand-in station, for Starnet OS over qemu-hd2's WiFi (3 Dec) --------------------------
// What the sandbox's stand-in sends for the face and the pages, made by sandbox/standin.mjs from made-up figures; never a real station.
let stand = null;
function standIn() {
  return stand ||= (async () => {
    const root = path.join(here, '..'), { faceText, widgetLines, pageText } = await import(new URL('file:///' + path.join(root, 'sandbox/standin.mjs').replace(/\\/g, '/')));
    const fix = JSON.parse(fs.readFileSync(path.join(root, 'sandbox/fixture-state.json'), 'utf8'));
    const wings = null;   // the public stand-in keeps its made-up wings in fixture-state.json
    return url => {
      if (url === '/api/handset/face') return faceText({ widgets: widgetLines(fix, wings), alerts: [], odin: false, nodes: [{ label: 'NAS', status: 'online' }, { label: 'STAND-IN, OVER WIFI', status: 'online' }], jobs: [] });
      if (url.startsWith('/api/handset/page?id=')) return pageText(decodeURIComponent(url.split('=')[1]), fix, wings);
      return null;
    };
  })();
}
// ---- the conversation with the machine ---------------------------------------------------------
function serve(job, state) {
  const lib = fs.readFileSync(path.join(here, 'vm/lib.sh'), 'utf8');
  const server = http.createServer((q, r) => {
    const u = decodeURIComponent(q.url.split('?')[0]), send = (code, body, type = 'application/octet-stream') => { r.writeHead(code, { 'content-type': type }); r.end(body); };
    try {
      let m;
      if (q.method === 'GET' && (m = /^\/job\/([a-z0-9-]+)$/.exec(u))) { const f = path.join(here, 'vm', m[1] + '.sh'); return fs.existsSync(f) ? send(200, (lib + '\n' + fs.readFileSync(f, 'utf8')).replace(/\r/g, ''), 'text/plain') : send(404, 'no job'); }
      if (q.method === 'GET' && (m = /^\/f\/([a-z0-9-]+)$/.exec(u)) && FILES[m[1]]) { const f = FILES[m[1]]; if (!fs.existsSync(f)) return send(404, 'missing'); r.writeHead(200, { 'content-length': fs.statSync(f).size }); return fs.createReadStream(f).pipe(r); }
      if (q.method === 'GET' && (m = /^\/k\/([A-Za-z0-9._/-]+)$/.exec(u)) && !m[1].includes('..')) { const f = path.join(here, m[1]); return fs.existsSync(f) && fs.statSync(f).isFile() ? send(200, fs.readFileSync(f)) : send(404, 'no file'); }
      if (q.method === 'GET' && u === '/tar/src') return send(200, tar(walk(path.join(here, 'src'))));
      // A stand-in station for Starnet OS in qemu-hd2, reached over its emulated WiFi (3 Dec): the sandbox's own
      // (sandbox/standin.mjs over its made-up fixture-state.json), read only; every ask counted for the job.
      if (q.method === 'GET' && u.startsWith('/api/handset/')) {
        state.asks = (state.asks || 0) + 1;
        return standIn().then(s => { const t = s(q.url); if (t == null) return send(404, 'no'); send(200, t, 'text/plain'); }, e => send(500, String(e.message)));
      }
      if (q.method === 'GET' && u === '/asks') return send(200, String(state.asks || 0), 'text/plain');
      // this kernel's version (8 Dec, above): the same number however often a job asks
      if (q.method === 'GET' && u === '/release') { try { state.release ||= release(); } catch (e) { console.log('kbuild: no version number: ' + e.message); return send(404, 'none'); } return send(200, state.release.n + '\n' + state.release.made + '\n', 'text/plain'); }
      // The WiFi network built into the test image (4 Dec): the block Setup-Handset-WiFi.cmd wrote on this PC's own
      // disk (kbuild\secret\wifi.blk: it holds the network's key, so never the share). KBUILD_WIFI_BLOCK names
      // another block (a test network), or "none" to build with no network in it.
      if (q.method === 'GET' && u === '/secret/wifi') { const f = process.env.KBUILD_WIFI_BLOCK || path.join(KB, 'secret/wifi.blk'); return f !== 'none' && fs.existsSync(f) && fs.statSync(f).size === 512 ? send(200, fs.readFileSync(f)) : send(404, 'none'); }
      // The cable over WiFi's key (6 Dec, os/cable.c): 32 random bytes as 64 hex digits, made here once, on this
      // PC's own disk (kbuild\secret\cable.key, never the share), and kept: cable/phone.mjs proves it to the phone.
      // KBUILD_CABLE_KEY names another key file (a test), or "none" to build with no WiFi way in.
      if (q.method === 'GET' && u === '/secret/cable') {
        const f = process.env.KBUILD_CABLE_KEY || path.join(KB, 'secret/cable.key');
        if (f === 'none') return send(404, 'none');
        if (!fs.existsSync(f)) { fs.mkdirSync(path.dirname(f), { recursive: true }); fs.writeFileSync(f, crypto.randomBytes(32).toString('hex') + '\n'); console.log('a new cable key made: ' + f); }
        const k = fs.readFileSync(f, 'utf8').trim(); return /^[0-9a-f]{64}$/i.test(k) ? send(200, k + '\n') : send(404, 'not a key');
      }
      // Code taken from the Mozart's own ROM to be disassembled (3 Dec): only what is laid in kbuild\rom.
      if (q.method === 'GET' && (m = /^\/rom\/([A-Za-z0-9._-]+)$/.exec(u))) { const f = path.join(KB, 'rom', m[1]); return fs.existsSync(f) ? send(200, fs.readFileSync(f)) : send(404, 'no file'); }
      if (q.method === 'POST' && (m = /^\/up\/([A-Za-z0-9._-]+)$/.exec(u))) {
        const parts = []; q.on('data', d => parts.push(d));
        q.on('end', () => { const b = Buffer.from(Buffer.concat(parts).toString('latin1').replace(/[^A-Za-z0-9+/=]/g, ''), 'base64'), png = m[1].endsWith('.ppm') && ppmToPng(b);
          if (png) fs.writeFileSync(path.join(OUT, m[1].replace(/\.ppm$/, '.png')), png); else fs.writeFileSync(path.join(OUT, m[1]), b);
          state.got.push(png ? m[1].replace(/\.ppm$/, '.png') : m[1]); send(200, 'ok'); }); return;
      }
      send(404, 'not here');
    } catch (e) { send(500, String(e.message)); }
  });
  return new Promise((ok, no) => { server.on('error', no); server.listen(PORT, '127.0.0.1', () => ok(server)); });
}
export async function run(job, { timeoutMin = +process.env.KBUILD_MINUTES || 180, quiet = false } = {}) {
  for (const d of [OUT, LOGS]) fs.mkdirSync(d, { recursive: true });
  const disk = path.join(KB, 'disk.qcow2');
  if (!fs.existsSync(disk)) { const r = spawnSync(path.join(QEMU, 'qemu-img.exe'), ['create', '-f', 'qcow2', disk, '40G'], { encoding: 'utf8' }); if (r.status) throw new Error('qemu-img: ' + r.stderr); }
  const img = vmImage(), state = { got: [], exit: null }, server = await serve(job, state);
  // Memory as the PC can spare it (2 GB at least, KBUILD_MEM to choose); run below normal priority, so a game or
  // anything else Vereonix is using comes first (WoW was open when this was first run, 2 Dec).
  const mem = +process.env.KBUILD_MEM || Math.max(2048, Math.min(6144, Math.floor(os.freemem() / 1048576) - 2048)), cpus = Math.min(8, os.cpus().length);
  const log = path.join(LOGS, job + '-' + new Date().toISOString().replace(/[:.]/g, '-') + '.log'), lf = fs.openSync(log, 'w');
  const args = ['-accel', 'whpx', '-M', 'q35', '-smp', String(cpus), '-m', String(mem), '-nodefaults', '-display', 'none', '-no-reboot',
    '-kernel', path.join(KB, 'vmkernel/boot/vmlinuz-virt'), '-initrd', img, '-append', `console=ttyS0 loglevel=4 kbuild=10.0.2.2:${PORT} job=${job}`,
    '-drive', `file=${disk},if=virtio,format=qcow2,cache=writeback,discard=unmap`, '-netdev', 'user,id=n0', '-device', 'virtio-net-pci,netdev=n0',
    '-serial', 'stdio', '-monitor', 'none'];
  if (!quiet) console.log(`kbuild: ${job}, ${cpus} cores, ${mem} MB, console in ${log}`);
  const vm = spawn(path.join(QEMU, 'qemu-system-x86_64.exe'), args, { stdio: ['ignore', 'pipe', 'pipe'] });
  try { os.setPriority(vm.pid, os.constants.priority.PRIORITY_BELOW_NORMAL); } catch {}
  let tail = [], partial = '';
  const take = d => { fs.writeSync(lf, d); partial += d.toString('utf8');
    const lines = partial.split(/\r?\n/); partial = lines.pop();
    for (const l of lines) { tail.push(l); if (tail.length > 60) tail.shift(); const m = /## JOB EXIT (\d+)/.exec(l); if (m) state.exit = +m[1]; if (!quiet && l.startsWith('## ')) console.log(l.slice(3)); } };
  vm.stdout.on('data', take); vm.stderr.on('data', take);
  const timer = setTimeout(() => { take(Buffer.from('\n## kbuild: out of time, stopped\n')); vm.kill(); }, timeoutMin * 60000);
  const code = await new Promise(ok => vm.on('close', ok)); clearTimeout(timer); server.close(); fs.closeSync(lf);
  if (state.exit !== 0 && !quiet) console.log('---- the last of the console ----\n' + tail.join('\n'));
  // the version kept, now that its kernel was built (8 Dec): with the Mozart image's sha256, which nbh.mjs pack looks for
  if (state.exit === 0 && state.release) try {
    const v = versions(), bin = path.join(OUT, 'starnet-mozart.bin');
    const mozart = state.got.includes('starnet-mozart.bin') && fs.existsSync(bin) ? crypto.createHash('sha256').update(fs.readFileSync(bin)).digest('hex') : null;
    v.versions.push({ n: state.release.n, made: state.release.made, job, init: state.release.init, mozart, nbh: [] });
    fs.writeFileSync(VERSIONS, JSON.stringify(v, null, 1) + '\n');
    if (!quiet) console.log('kbuild: this kernel is SOS ' + state.release.n + '.0 (kept in kernel/versions.json)');
  } catch (e) { console.log('kbuild: SOS ' + state.release.n + '.0 could not be kept: ' + e.message); }
  return { exit: state.exit, qemu: code, got: state.got, log, release: state.release?.n };
}
if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const job = process.argv[2];
  if (!job || !fs.existsSync(path.join(here, 'vm', job + '.sh'))) { console.error('which job? ' + fs.readdirSync(path.join(here, 'vm')).filter(f => f.endsWith('.sh') && !['lib.sh', 'init.sh'].includes(f) && !f.includes('-in')).map(f => f.slice(0, -3)).join(', ')); process.exit(2); }
  run(job).then(r => { console.log(r.exit === 0 ? `kbuild: ${job} done` + (r.got.length ? ', back: ' + r.got.join(' ') : '') : `kbuild: ${job} FAILED (exit ${r.exit ?? 'none'}, qemu ${r.qemu})`); process.exit(r.exit === 0 ? 0 : 1); },
    e => { console.error('kbuild: ' + e.message); process.exit(1); });
}
