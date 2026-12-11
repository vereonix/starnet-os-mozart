// The handset sandbox (1 Dec 2026): Starnet OS running on an emulated ARM phone, with the phone
// drawn on a page at http://localhost:8961. Its seven keys, touch, and the keyboard are sent in
// as the hardware would send them. Node core only.
//   node sandbox/sandbox.mjs            against the stand-in station (says it is one)
//   node sandbox/sandbox.mjs --live     against the real station: Odin is really asked
//   --wifi       a pretend radio and a real access point: the phone reaches the station only once it has joined;
//                also the stand-in motor and tilt sensor (air.c), turned from the page's TURN IT ROUND or POST /air
//   --quiet      nothing from this PC's speakers or microphone (tests: SANDBOX_AUDIO the wav it plays into,
//                SANDBOX_MIC the raw 16 bit stereo file the phone hears, by SDL's "disk" driver)
//   --no-build   use what is built; --mem 64    the phone's memory in MB
// The cable (5 Dec, os/cable.c): the phone's /dev/hvc0 is a line on 127.0.0.1:<port + 4>, as the Mozart's USB line is on the build PC;
//   node cable/phone.mjs --port <port + 4> talks down it.
// The emulator is not the Mozart: a Cortex-A7 board with the same 480 x 800 screen. It proves the
// OS, not the phone's own drivers or its speed.
import fs from 'node:fs';
import path from 'node:path';
import http from 'node:http';
import net from 'node:net';
import os from 'node:os';
import { spawn, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { build, TOOLS, OUT } from './build.mjs';
import { addLight } from './light-dtb.mjs';
import { odinText, faceText, widgetLines, pageText } from './standin.mjs';   // the public stand-in station
const standBlog = () => null;   // MY POSTS needs a station that reads the posts: not in the public repo

const arg = n => { const i = process.argv.indexOf('--' + n); return i < 0 ? null : process.argv[i + 1] || ''; };
const has = n => process.argv.includes('--' + n);
const PORT = Number(process.env.SANDBOX_PORT || 8961), QMP = PORT + 1, STAND = PORT + 2, CABLE = PORT + 4, NETCABLE = PORT + 5;
const LIVE = has('live'), WIFI = has('wifi'), MEM = Number(arg('mem') || (WIFI ? 128 : 64)), AIR = PORT + 3;
const here = path.dirname(fileURLToPath(import.meta.url));
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'starnet-os-'));
const log = []; let buzzes = 0, alerts = [], lamps = { red: 0, green: 0 }, lampLog = [], vm = null, qmp = null, waiting = [], started = 0;

// ---- the stand-in station: the same lines the real one sends, from face.mjs itself ------------
// its widgets: made-up lines from fixture-state.json, served by standin.mjs (the real station is private)
const FIX = JSON.parse(fs.readFileSync(path.join(path.dirname(fileURLToPath(import.meta.url)), 'fixture-state.json'), 'utf8'));
const WINGS = null;   // the public stand-in keeps its made-up wings in fixture-state.json
const turns = []; let msgs = [], standAsks = 0, standDown = false;
// MY POSTS only when asked for (SANDBOX_BLOG=fixture or real): its tile goes first on HOME and moves the others down
const blog = process.env.SANDBOX_BLOG ? standBlog(PORT, process.env.SANDBOX_BLOG === 'real') : null;
const standIn = http.createServer(async (req, res) => {
  standAsks++;
  if (standDown) { res.writeHead(503).end(); return; }
  const text = s => { res.writeHead(200, { 'content-type': 'text/plain' }); res.end(s); };
  if (req.url === '/api/handset/face') return text(faceText({ widgets: has('no-widgets') ? [] : [...(blog ? [blog.tile()] : []), ...widgetLines(FIX, WINGS)], alerts, odin: msgs.length > 0, nodes: [{ label: 'NAS', status: 'online' }, { label: 'WORK PC', status: 'online' }, { label: 'LAPTOP', status: 'online' }, { label: 'STAND-IN PC', status: 'asleep' }],
    jobs: [{ state: 'running', title: 'A made up job, reading the salerooms', agent_id: 'scout' }, { state: 'queued', title: 'A made up job that waits', agent_id: 'haze' }, { state: 'done', title: 'A made up job that finished', agent_id: 'gauge' }, { state: 'failed', title: 'A made up job that failed', agent_id: 'reel' }] }));
  if (blog && req.url.startsWith('/api/handset/blog')) { const u = new URL(req.url, 'http://x'); if (await blog.handle(req, res, u.pathname, u)) return; }
  if (req.url.startsWith('/api/handset/page?id=')) { const t = pageText(decodeURIComponent(req.url.split('=')[1]), FIX, WINGS); if (!t) { res.writeHead(404).end(); return; } return text(t); }
  if (req.url !== '/api/handset/odin') { res.writeHead(404).end(); return; }
  if (req.method === 'POST') {
    let b = ''; for await (const c of req) b += c;
    const t = JSON.parse(b).text, m = { text: t, state: 'working' }; msgs.push(m);
    setTimeout(() => { msgs = msgs.filter(x => x !== m); turns.push({ who: 'me', text: t }, { who: 'npc', text: 'This is the stand-in, not Odin. You said:\n"' + t + '"\nOn the live station this would be his own answer, wrapped to the screen, however long it runs.' }); }, 4000);
  }
  text(odinText({ turns, msgs }));
});

// ---- the emulator ----------------------------------------------------------------------------
function boot() {
  started = Date.now(); buzzes = 0;
  const station = process.env.SANDBOX_STATION || (LIVE ? (process.env.STARNET_STATION || '192.0.2.1:8098') : '10.0.2.2:' + STAND);   // SANDBOX_STATION: a throwaway station in a test
  const K = path.join(TOOLS, WIFI ? 'alpine-lts/boot/vmlinuz-lts' : 'alpine-kernel/boot/vmlinuz-virt');
  // what the phone remembers (its WiFi): one block, kept between runs like the phone's own storage
  const store = path.join(OUT, 'settings-' + PORT + '.img'); if (WIFI && !fs.existsSync(store)) fs.writeFileSync(store, Buffer.alloc(65536));
  const AUDIO = process.env.SANDBOX_AUDIO, qemu = path.join(TOOLS, 'qemu/qemu-system-arm.exe');
  const args = ['-cpu', 'cortex-a7', '-smp', '1', '-m', String(MEM), '-global', 'virtio-mmio.force-legacy=false',
    '-kernel', K, '-initrd', path.join(OUT, WIFI ? 'initrd-wifi.gz' : 'initrd.gz'), '-append', 'console=ttyAMA0 quiet loglevel=3 ' + (WIFI ? 'rdinit=/sandbox/air starnet.station=192.168.77.1:8098 air.station=' + station : 'rdinit=/init starnet.ip=10.0.2.15 starnet.gw=10.0.2.2 starnet.station=' + station) + ' starnet.cable=/dev/hvc0' + (process.env.SANDBOX_REPORT ? ' starnet.report=1' : ''),   // SANDBOX_REPORT: the first start's report strip, as on the phone
    ...(WIFI ? ['-drive', 'if=none,id=s,format=raw,file=' + store.replace(/\\/g, '/'), '-device', 'virtio-blk-device,drive=s'] : []),
    '-device', 'virtio-gpu-device,xres=480,yres=800', '-device', 'virtio-keyboard-device', '-device', 'virtio-tablet-device',
    // the cable over WiFi (6 Dec): the phone's TCP 8795 on 127.0.0.1:<port + 5>, the plain sandbox only (with --wifi the phone's own address is on the pretend air)
    '-netdev', 'user,id=n' + (WIFI ? ',hostfwd=tcp:127.0.0.1:' + AIR + '-10.0.2.15:9100' : ',hostfwd=tcp:127.0.0.1:' + NETCABLE + '-10.0.2.15:8795'), '-device', 'virtio-net-device,netdev=n', '-display', 'none', '-monitor', 'none', '-serial', 'stdio', '-qmp', 'tcp:127.0.0.1:' + QMP + ',server=on,wait=off',
    // sound: this PC's own speakers and microphone, opened only when the phone opens its own; or files, in a test
    ...(AUDIO ? ['-audiodev', 'sdl,id=m', '-device', 'virtio-sound-device,audiodev=m', '-audiodev', 'wav,id=a,path=' + AUDIO, '-device', 'virtio-sound-device,streams=1,audiodev=a'] : ['-audiodev', has('quiet') ? 'none,id=a' : 'dsound,id=a', '-device', 'virtio-sound-device,audiodev=a'])];
  let machine = 'virt,highmem=off', dtb = [];
  // The light: two lamps on pins of the board's GPIO chip, added to the description of the board QEMU itself would give.
  if (WIFI) { const f = path.join(tmp, 'board.dtb').replace(/\\/g, '/'); const plain = []; for (let i = 0; i < args.length; i += 2) if (!['-serial', '-qmp', '-audiodev'].includes(args[i])) plain.push(args[i], args[i + 1]);
    spawnSync(qemu, ['-M', machine + ',dumpdtb=' + f, ...plain, '-audiodev', 'none,id=a', '-audiodev', 'none,id=m', '-serial', 'none'], { windowsHide: true });
    try { fs.writeFileSync(f, addLight(fs.readFileSync(f))); dtb = ['-dtb', f]; } catch (e) { console.error('NO LIGHT: ' + e.message); } }
  const cable = ['-device', 'virtio-serial-device', '-chardev', 'socket,id=cb,host=127.0.0.1,port=' + CABLE + ',server=on,wait=off', '-device', 'virtconsole,chardev=cb'];   // the cable, left out of the board's dump above
  vm = spawn(qemu, ['-M', machine, ...dtb, ...args, ...cable], { windowsHide: true, env: AUDIO ? { ...process.env, SDL_AUDIODRIVER: 'disk', SDL_DISKAUDIOFILE: 'NUL', SDL_DISKAUDIOFILEIN: process.env.SANDBOX_MIC } : process.env });
  let rest = '';
  const take = d => { rest += d; const l = rest.split(/\r?\n/); rest = l.pop(); for (const s of l) { if (s === 'BUZZ') buzzes++; log.push(s); if (log.length > 500) log.shift(); console.log('  phone: ' + s); } };
  vm.stdout.on('data', take); vm.stderr.on('data', take);
  vm.on('exit', c => { log.push('SWITCHED OFF (' + c + ')'); vm = null; if (qmp) qmp.destroy(); qmp = null; });
  vm.on('error', e => { log.push('EMULATOR: ' + e.message); console.error(e.message); });
  dial();
}
function dial() {
  if (!vm) return;
  const s = net.connect(QMP, '127.0.0.1'); let buf = '';
  s.on('connect', () => { qmp = s; s.write('{"execute":"qmp_capabilities"}\n'); waiting = [() => {}]; });
  s.on('data', d => { buf += d; let i; while ((i = buf.indexOf('\n')) >= 0) { const l = buf.slice(0, i); buf = buf.slice(i + 1); try { const j = JSON.parse(l); if ('return' in j || 'error' in j) { const f = waiting.shift(); if (f) f(j); } } catch { /* not a whole line of it */ } } });
  s.on('error', () => { if (vm && !qmp) setTimeout(dial, 300); });
  s.on('close', () => { if (qmp === s) qmp = null; for (const f of waiting.splice(0)) f({ error: 'closed' }); });
}
const ask = (execute, args) => new Promise(ok => { if (!qmp) return ok({ error: 'off' }); waiting.push(ok); qmp.write(JSON.stringify({ execute, arguments: args }) + '\n'); });
const input = events => ask('input-send-event', { events });
// The light as it is: the pins read from the board's GPIO chip itself, not what the phone says of it.
async function lampRead() {
  if (!WIFI || !qmp) return;
  const r = await ask('human-monitor-command', { 'command-line': 'xp /1bx 0x090303fc' }), m = /: 0x([0-9a-f]+)/i.exec(r.return || ''); if (!m) return;
  const b = parseInt(m[1], 16), now = { red: b >> 5 & 1, green: b >> 6 & 1 };
  if (now.red !== lamps.red || now.green !== lamps.green) { lamps = now; lampLog.push({ t: Date.now(), ...now }); if (lampLog.length > 400) lampLog.shift(); }
}
setInterval(() => { lampRead().catch(() => {}); }, 40);
// The phone's own codes where the emulated keyboard has them, else os.c's stand-ins.
const CODE = { volup: 'volumeup', voldown: 'volumedown', power: 'power', half: 'f11', camera: 'f12', back: 'ac_back', start: 'ac_home', search: 'find' };
const key = (code, down) => input([{ type: 'key', data: { down, key: { type: 'qcode', data: code } } }]);
const at = (x, y) => [['x', x, 480], ['y', y, 800]].map(([axis, v, m]) => ({ type: 'abs', data: { axis, value: Math.max(0, Math.min(32767, Math.round(v * 32767 / (m - 1)))) } }));
let shot = null, shotAt = 0, shooting = null;
async function screen() {
  if (shooting) return shooting;
  if (shot && Date.now() - shotAt < 80) return shot;
  shooting = (async () => { const f = path.join(tmp, 'screen.png'); const r = await ask('screendump', { filename: f.replace(/\\/g, '/'), format: 'png' }); if (!r.error) { try { shot = fs.readFileSync(f); shotAt = Date.now(); } catch { /* the next one */ } } return r.error ? null : shot; })();
  try { return await shooting; } finally { shooting = null; }
}

// ---- the page --------------------------------------------------------------------------------
const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, 'http://x'), json = (c, o) => { res.writeHead(c, { 'content-type': 'application/json' }); res.end(JSON.stringify(o)); };
  // Only this page may press the buttons: with --live a press can reach Odin.
  if (!/^(localhost|127\.0\.0\.1):/.test(req.headers.host || '') || (req.method === 'POST' && !/^http:\/\/(localhost|127\.0\.0\.1):/.test(req.headers.origin || ''))) return json(403, { error: 'this page only' });
  if (req.method === 'GET' && url.pathname === '/') { res.writeHead(200, { 'content-type': 'text/html; charset=utf-8' }); return res.end(fs.readFileSync(path.join(here, 'phone.html'))); }
  if (url.pathname === '/screen.png') { const b = await screen(); if (!b) return json(503, { error: 'off' }); res.writeHead(200, { 'content-type': 'image/png', 'cache-control': 'no-store' }); return res.end(b); }
  if (url.pathname === '/state') return json(200, { lamps, on: !!qmp, live: LIVE, wifi: WIFI, mem: MEM, cable: CABLE, netCable: WIFI ? null : NETCABLE, buzzes, standAsks, log: log.slice(-Math.min(500, Math.max(1, Number(url.searchParams.get('lines')) || 40))), up: Date.now() - started });      // ?lines= up to 500 (8 Dec: a test update's start is 40 lines and more)
  if (url.pathname === '/lamps') return json(200, { now: lamps, log: lampLog });
  if (req.method !== 'POST') return json(404, {});
  let b = ''; for await (const c of req) b += c; let o; try { o = JSON.parse(b || '{}'); } catch { return json(400, {}); }
  if (url.pathname === '/key') { if (!CODE[o.k]) return json(400, { error: 'no such key' }); return json(200, await key(CODE[o.k], !!o.down)); }
  if (url.pathname === '/type') { if (!/^([a-z0-9]|spc|ret|backspace|dot|comma)$/.test(o.c)) return json(400, {}); await key(o.c, true); return json(200, await key(o.c, false)); }
  if (url.pathname === '/touch') { const ev = at(+o.x, +o.y); if ('down' in o) ev.push({ type: 'btn', data: { down: !!o.down, button: 'left' } }); return json(200, await input(ev)); }
  if (url.pathname === '/boot') { if (!vm) boot(); return json(200, { ok: true }); }
  if (url.pathname === '/air' && WIFI && /^[dulpqbnyz0123f]$/.test(o.c)) return new Promise(ok => { const s = net.connect(AIR, '127.0.0.1'); let t = ''; s.on('connect', () => s.write(o.c)); s.on('data', d => { t += d; }); s.on('error', () => {}); s.on('close', () => ok(json(200, { text: t }))); });
  if (url.pathname === '/alert' && !LIVE) { alerts.unshift({ id: (alerts[0] ? alerts[0].id : 100) + 1, at: Date.now(), text: String(o.text || 'A made up alert') }); return json(200, { n: alerts.length }); }
  if (url.pathname === '/standdown') { standDown = !!o.down; return json(200, { standDown }); }
  json(404, {});
});
const stop = () => { if (vm) vm.kill(); try { fs.rmSync(tmp, { recursive: true, force: true }); } catch { /* the temp folder goes with Windows */ } process.exit(0); };
process.on('SIGINT', stop); process.on('SIGTERM', stop); process.on('exit', () => { if (vm) vm.kill(); });
if (!has('no-build')) { console.log('Building Starnet OS...'); try { const r = build(); console.log('Built: ' + Math.round(r.init / 1024) + ' KB'); } catch (e) { console.error('NOT BUILT: ' + e.message); process.exit(1); } }
for (const s of [server, standIn]) s.on('error', e => { console.error(e.code === 'EADDRINUSE' ? 'THE PHONE IS ALREADY RUNNING in another window. Use http://localhost:' + PORT + ', or close that window first.' : e.message); process.exit(2); });
standIn.listen(STAND, '127.0.0.1'); server.listen(PORT, '127.0.0.1', () => { console.log('The phone: http://localhost:' + PORT + (LIVE ? '  (LIVE station: Odin is really asked)' : '  (stand-in station)') + ', its cable on 127.0.0.1:' + CABLE); boot();
  if (has('open')) spawn('cmd', ['/c', 'start', '', 'http://localhost:' + PORT], { windowsHide: true }); });   // only once the page is there
