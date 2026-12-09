// The cable tested end to end (5 Dec 2026): a sandbox phone of its own on 8901 (its cable on 8905, the stand-in station),
// driven only through cable/phone.mjs, as the build PC will drive the Mozart over USB. Nothing real is asked.
//   node sandbox/cable-test.mjs [folder for pictures]      exit 0 all passed. NO_BUILD=1 to use what is built
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import zlib from 'node:zlib';
import crypto from 'node:crypto';
import { spawn, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { open, screen, push, pull, update, report, fnv } from '../cable/phone.mjs';
import { TOOLS, OUT } from './build.mjs';

const here = path.dirname(fileURLToPath(import.meta.url)), PORT = Number(process.env.CABLE_TEST_PORT || 8901), CABLE = PORT + 4, U = 'http://localhost:' + PORT, pics = process.argv[2];
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'starnet-cable-'));
const sleep = t => new Promise(r => setTimeout(r, t));
const state = (lines) => fetch(U + '/state' + (lines ? '?lines=' + lines : '')).then(r => r.json());
let pass = 0, bad = 0;
const check = (n, ok, extra) => { ok ? pass++ : bad++; console.log((ok ? 'ok    ' : 'FAIL  ') + n + (ok || !extra ? '' : '  ' + String(extra).slice(0, 300))); };
const has = (rows, re) => rows.some(r => re.test(r));
// A PNG read back (8 bit RGB or RGBA, any filter), to set the cable's picture beside QEMU's own of the same screen.
function unpng(b) {
  let i = 8, w, h, ct, idat = [];
  while (i < b.length) { const n = b.readUInt32BE(i), t = b.toString('latin1', i + 4, i + 8), d = b.subarray(i + 8, i + 8 + n); if (t === 'IHDR') { w = d.readUInt32BE(0); h = d.readUInt32BE(4); ct = d[9]; } if (t === 'IDAT') idat.push(d); i += 12 + n; }
  const z = zlib.inflateSync(Buffer.concat(idat)), bpp = ct === 6 ? 4 : 3, stride = w * bpp, out = Buffer.alloc(w * h * 3); let prev = Buffer.alloc(stride);
  for (let y = 0; y < h; y++) {
    const f = z[y * (stride + 1)], row = Buffer.from(z.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1)));
    for (let x = 0; x < stride; x++) { const a = x >= bpp ? row[x - bpp] : 0, up = prev[x], c = x >= bpp ? prev[x - bpp] : 0;
      const p = a + up - c, pa = Math.abs(p - a), pb = Math.abs(p - up), pc = Math.abs(p - c);
      row[x] = (row[x] + (f === 1 ? a : f === 2 ? up : f === 3 ? (a + up) >> 1 : f === 4 ? (pa <= pb && pa <= pc ? a : pb <= pc ? up : c) : 0)) & 255; }
    for (let x = 0; x < w; x++) row.copy(out, (y * w + x) * 3, x * bpp, x * bpp + 3);
    prev = row;
  }
  return { w, h, px: out };
}
const sameShare = (a, b) => { if (a.w !== b.w || a.h !== b.h) return 0; let s = 0; for (let i = 0; i < a.px.length; i += 3) if (Math.abs(a.px[i] - b.px[i]) < 9 && Math.abs(a.px[i + 1] - b.px[i + 1]) < 9 && Math.abs(a.px[i + 2] - b.px[i + 2]) < 9) s++; return s / (a.w * a.h); };
const page = async c => ((await c.cmd('state')).rows.find(r => r.startsWith('page ')) || '');
const waitPage = async (c, re) => { let p = ''; for (let i = 0; i < 20; i++) { p = await page(c); if (re.test(p)) return true; await sleep(150); } return p; };

// a small program to send and run: says its words and leaves with 3
const zig = path.join(TOOLS, 'zig', fs.readdirSync(path.join(TOOLS, 'zig'))[0], 'zig.exe'), hello = path.join(tmp, 'hello');
fs.writeFileSync(path.join(tmp, 'hello.c'), '#include <stdio.h>\nint main(int n, char **a) { printf("hello from the cable"); for (int i = 1; i < n; i++) printf(" %s", a[i]); printf("\\n"); fprintf(stderr, "and its errors\\n"); return 3; }\n');
const z = spawnSync(zig, ['cc', '-target', 'arm-linux-musleabihf', '-Os', '-static', '-s', path.join(tmp, 'hello.c'), '-o', hello], { encoding: 'utf8', env: { ...process.env, ZIG_GLOBAL_CACHE_DIR: path.join(TOOLS, 'zig-cache'), ZIG_LOCAL_CACHE_DIR: path.join(TOOLS, 'zig-cache') } });
if (z.status) { console.error('the small program did not build: ' + z.stderr); process.exit(1); }

const p = spawn('node', [path.join(here, 'sandbox.mjs'), '--quiet', ...(process.env.NO_BUILD ? ['--no-build'] : [])], { env: { ...process.env, SANDBOX_PORT: String(PORT) } });
let c;
try {
  let on = false; for (let i = 0; i < 400 && !on; i++) { await sleep(500); on = await state().then(s => s.log.some(l => l.startsWith('READY'))).catch(() => false); }
  check('the phone boots', on); if (!on) throw new Error('no boot');
  c = await open({ port: CABLE }, { wait: 30 }); check('the cable answers', !!c);
  const init = fs.readFileSync(path.join(OUT, 'init')), want = fnv(init).toString(16).padStart(8, '0');
  let r = await c.cmd('hello'); check('hello: it is Starnet OS, the build just made', r.ok && has(r.rows, /^starnet-os cable 1$/) && has(r.rows, new RegExp('^build ' + init.length + ' bytes, sum ' + want)), r.rows.join(' / '));
  check('hello: the line is /dev/hvc0', has(r.rows, /^line \/dev\/hvc0$/));
  r = await c.cmd('state'); check('state: on the lock screen, the stand-in station', r.ok && has(r.rows, /^page LOCK/) && has(r.rows, /^station 10\.0\.2\.2:8903/), r.rows.join(' / '));
  r = await c.cmd('log'); check('log: the kernel\'s own lines', r.ok && r.rows.length > 30 && has(r.rows, /Linux version/), r.rows.length + ' lines');
  r = await c.cmd('log 5'); check('log 5: the last five', r.ok && r.rows.length === 5, r.rows.length);
  r = await c.cmd('oslog'); check('oslog: Starnet OS\'s own lines, the cable among them', r.ok && has(r.rows, /^READY \d+ ms/) && has(r.rows, /^CABLE open \/dev\/hvc0/), r.rows.slice(-8).join(' / '));
  r = await c.cmd('cat /proc/cmdline'); check('cat: the kernel line names the cable', r.ok && has(r.rows, /starnet\.cable=\/dev\/hvc0/));
  r = await c.cmd('ls /proc'); check('ls: types, sizes and links', r.ok && has(r.rows, /^f \d+ cmdline$/) && has(r.rows, /^l \d+ self -> \d+$/), r.rows.slice(0, 5).join(' / '));
  r = await c.cmd('ls /sys/kernel/debug'); check('debugfs mounted by the cable (pins, clocks)', r.ok && r.rows.length > 3, r.end);
  r = await c.cmd('cat /nothing/here'); check('a file that is not there: a plain refusal', !r.ok && /No such file/.test(r.end), r.end);
  r = await c.cmd('peek 0x08000000 2'); check('peek: the interrupt controller\'s first two registers', r.ok && /^0x08000000 0x0000000[1-3]$/.test(r.rows[0] || '') && r.rows.length === 2, r.rows.join(' / ') + ' ' + r.end);
  r = await c.cmd('peek 0x09100000'); const peekBad = r; r = await c.cmd('hello');
  check('peek where nothing answers: a fault reported, and Starnet OS still runs', /faulted|not permitted|Bad address|Invalid/.test(peekBad.end) && r.ok, peekBad.end);
  r = await c.cmd('peek 0x08000002'); check('peek off a word: refused', !r.ok && /multiple of 4/.test(r.end));
  r = await c.cmd('i2c 0 0x6a 0'); check('i2c with no bus here: a plain refusal', !r.ok && /i2c-0/.test(r.end), r.end);
  r = await c.cmd('frobnicate'); check('a word it does not know: says so', !r.ok && /what is frobnicate/.test(r.end));
  r = await c.cmd('help'); check('help lists the commands', r.ok && r.rows.length > 15);

  // the same over WiFi (6 Dec): the phone's TCP 8795 on 127.0.0.1:<port + 5>, with the sandbox's own test key
  const NET = PORT + 5, testKey = path.join(OUT, 'cable-test.key'), wrongKey = path.join(tmp, 'wrong.key');
  fs.writeFileSync(wrongKey, crypto.randomBytes(32).toString('hex') + '\n');
  let w = null;
  try { w = await open({ wifi: '127.0.0.1:' + NET, key: testKey }, { wait: 10 }); } catch (e) { check('over WiFi: in with the key', false, e.message); }
  if (w) {
    r = await w.cmd('hello'); check('over WiFi: in with the key, the same Starnet OS', r.ok && has(r.rows, /^line wifi from 10\.0\.2\.\d+$/) && has(r.rows, new RegExp('^build ' + init.length + ' bytes')), r.rows.join(' / '));
    const [a1, a2] = await Promise.all([c.cmd('ls /proc'), w.cmd('log 5')]);
    check('both ways in at once, each its own answer', a1.ok && has(a1.rows, /^f \d+ cmdline$/) && a2.ok && a2.rows.length === 5, a1.end + ' / ' + a2.end);
    w.close(); await sleep(500);
  }
  let refused = ''; try { const x = await open({ wifi: '127.0.0.1:' + NET, key: wrongKey }); x.close(); } catch (e) { refused = e.message; }
  check('over WiFi with the wrong key: refused', /refused the key/.test(refused), refused || 'it let me in');
  r = await c.cmd('oslog'); check('the phone logs both', has(r.rows, /^CABLE WIFI open 10\.0\.2\.\d+$/) && has(r.rows, /^CABLE WIFI refused 10\.0\.2\.\d+: not the key$/), r.rows.filter(l => /CABLE WIFI/.test(l)).join(' / '));

  // its screen, set beside QEMU's own picture of it
  // The lock screen can change between the two reads (the clock comes with the first answer from the station: 6 Dec, the clock
  // session saw "--:--" on one and "04:10" on the other three runs running), so the cable is read either side of QEMU's picture,
  // and again a moment later if the screen moved in between.
  let s1, q1, share = 0;
  for (let i = 0; i < 6 && share <= 0.995; i++) {
    if (i) await sleep(700);
    const a = await screen(c); q1 = Buffer.from(await (await fetch(U + '/screen.png?' + Math.random())).arrayBuffer()); const b = await screen(c), q = unpng(q1);
    const sa = sameShare(unpng(a.png), q), sb = sameShare(unpng(b.png), q); s1 = sa >= sb ? a : b; share = Math.max(sa, sb);
  }
  check('screen: 480 x 800, the same picture as the emulator\'s own', s1.w === 480 && s1.h === 800 && share > 0.995, s1.w + 'x' + s1.h + ', ' + (share * 100).toFixed(2) + '% the same');
  if (pics) { fs.writeFileSync(path.join(pics, 'cable-1-lock.png'), s1.png); fs.writeFileSync(path.join(pics, 'cable-1-lock-qemu.png'), q1); }

  // hands: touch and keys, as the main loop does them
  r = await c.cmd('tap 240 650'); check('tap on the lock screen opens it', r.ok && await waitPage(c, /^page HOME/) === true);
  r = await c.cmd('key camera'); check('key camera: the computers, as its job says', r.ok && await waitPage(c, /^page NODES/) === true);
  r = await c.cmd('key back'); check('key back: home again', r.ok && await waitPage(c, /^page HOME/) === true);
  r = await c.cmd('swipe 400 500 80 500'); check('swipe: sideways to what needs him', r.ok && await waitPage(c, /home page NEEDS/) === true);
  r = await c.cmd('key search'); check('key search: Odin', r.ok && await waitPage(c, /^page ODIN/) === true);
  r = await c.cmd('key start'); await waitPage(c, /^page HOME/);
  r = await c.cmd('key nosuch'); check('a key it does not know: refused', !r.ok);
  r = await c.cmd('oslog'); check('the phone logs what the cable did', has(r.rows, /^CABLE TAP 240 650$/) && has(r.rows, /^CABLE SWIPE 400 500 TO 80 500$/) && has(r.rows, /^KEY CAMERA FULL down$/));
  const s2 = await screen(c); if (pics) fs.writeFileSync(path.join(pics, 'cable-2-home.png'), s2.png);
  check('and the screen changed with it', sameShare(unpng(s1.png), unpng(s2.png)) < 0.9);

  // files both ways
  const blob = Buffer.alloc(300000); for (let i = 0; i < blob.length; i++) blob[i] = (i * 2654435761 >>> 13) & 255;
  let t0 = Date.now(); const said = await push(c, blob, '/tmp/blob.bin'); const tPush = Date.now() - t0;
  t0 = Date.now(); const back = await pull(c, '/tmp/blob.bin'); const tPull = Date.now() - t0;
  check('push and pull: 300 KB there and back, the same to the byte', back.equals(blob), said);
  console.log('      (there in ' + tPush + ' ms, back in ' + tPull + ' ms over the sandbox line)');
  c.send('put /tmp/wrong.bin 3 00000000'); c.send(Buffer.from('abc').toString('base64'));
  for (;;) { const l = await c.line(10000); if (l.startsWith('= ')) { check('a put whose sum is wrong is refused', l.startsWith('= ERR') && /sum/.test(l), l); break; } }
  r = await c.cmd('ls /tmp'); check('and leaves nothing behind', r.ok && !has(r.rows, /wrong\.bin/), r.rows.join(' / '));
  r = await c.cmd('write /tmp/note hello there'); const rn = await c.cmd('cat /tmp/note'); check('write then cat', r.ok && rn.rows[0] === 'hello there', rn.rows.join('|'));
  r = await c.cmd('mkdir /tmp/d'); const rr = await c.cmd('rm /tmp/note'); check('mkdir and rm', r.ok && rr.ok && !has((await c.cmd('ls /tmp')).rows, /note/));

  // a program sent and run
  await push(c, fs.readFileSync(hello), '/tmp/hello');
  r = await c.cmd('run /tmp/hello a b', { ms: 75000 }); check('run: a program sent down the cable runs, its output and exit come back', r.ok && r.end === 'exit 3' && has(r.rows, /^hello from the cable a b$/) && has(r.rows, /^and its errors$/), r.rows.join(' / ') + ' ' + r.end);
  r = await c.cmd('run /tmp/none'); check('run of nothing: refused', !r.ok, r.end);

  // a new build of Starnet OS put on and run at once (the same program with a byte more, so its sum differs)
  const nb = path.join(tmp, 'init-next'); fs.writeFileSync(nb, Buffer.concat([init, Buffer.from('\n')]));
  // (8 Dec) the whole kept log, not the last 40 lines: a start after an update is over 40 lines (the sandbox's drivers said again)
  const startsBefore = (await state(500)).log.filter(l => l === 'STARNET OS starting').length;
  check('as built, its version is the sandbox image\'s, not a test', has((await c.cmd('hello')).rows, /^version SOS SANDBOX, \d+ [A-Z]{3} \d\d:\d\d \(as flashed; release SANDBOX,/));
  c = await update(c, nb, t => console.log('      ' + t));
  r = await c.cmd('hello'); const upNow = Number((/^os-up (\d+) s/m.exec(r.rows.join('\n')) || [])[1]);
  check('update: the new build runs, the cable back by itself', r.ok && has(r.rows, new RegExp('^build ' + (init.length + 1) + ' bytes, sum ' + fnv(fs.readFileSync(nb)).toString(16).padStart(8, '0'))) && upNow < 20, r.rows.join(' / '));
  check('and says it is a test, with when it was added (the lock screen\'s violet lines)', has(r.rows, /^version SOS SANDBOX TEST; ADDED \d+ [A-Z]{3} \d\d:\d\d, BUILT \d+ [A-Z]{3} \d\d:\d\d \(a test; release SANDBOX,/), r.rows.join(' / '));
  let st = (await state(500)).log; check('it started again as /init (the emulator saw it)', st.filter(l => l === 'STARNET OS starting').length > startsBefore || st.some(l => l === 'CABLE exec /tmp/init-new'));
  r = await c.cmd('tap 240 650'); check('and the new one takes touch', r.ok && await waitPage(c, /^page HOME/) === true);
  const s3 = await screen(c); if (pics) fs.writeFileSync(path.join(pics, 'cable-3-after-update.png'), s3.png); check('and draws', s3.w === 480);
  r = await c.cmd('exec /tmp/none'); check('exec of nothing: refused, Starnet OS goes on', !r.ok && (await c.cmd('hello')).ok, r.end);

  // an update over WiFi: the line drops when the new build takes over, and phone.mjs comes back in with the key
  await sleep(2500);
  try {
    let w2 = await open({ wifi: '127.0.0.1:' + NET, key: testKey }, { wait: 20 });
    r = await w2.cmd('hello'); check('over WiFi after the update: in again, the new build', r.ok && has(r.rows, new RegExp('^build ' + (init.length + 1) + ' bytes')), r.rows.join(' / '));
    const nb2 = path.join(tmp, 'init-next2'); fs.writeFileSync(nb2, Buffer.concat([init, Buffer.from('\n\n')]));
    w2 = await update(w2, nb2, t => console.log('      ' + t));
    r = await w2.cmd('hello'); check('update over WiFi: the new build runs, WiFi back in by itself', r.ok && has(r.rows, new RegExp('^build ' + (init.length + 2) + ' bytes')) && has(r.rows, /^line wifi from /), r.rows.join(' / '));
    w2.close(); await c.sync(10000);
  } catch (e) { check('the WiFi update went through', false, e.message); }

  // everything at once
  const rep = path.join(tmp, 'report'); const rp = await report(c, rep, () => {});
  check('report: the lot into a folder', ['hello', 'state', 'kernel-log', 'os-log', 'interrupts', 'screen'].every(n => rp.done.includes(n)) && fs.existsSync(path.join(rep, 'drivers.txt')) && fs.existsSync(path.join(rep, 'screen.png')), 'failed: ' + rp.failed.join('; '));
  console.log('      (could not read here, as expected in the sandbox: ' + (rp.failed.join('; ') || 'nothing') + ')');

  // a restart, and the cable back after it
  r = await c.cmd('reboot'); check('reboot: answered', r.ok);
  await sleep(3000); c.close(); c = await open({ port: CABLE }, { wait: 120 });
  r = await c.cmd('hello'); const up2 = Number((/^os-up (\d+) s/m.exec(r.rows.join('\n')) || [])[1]);
  check('after the restart the cable answers again, the build it started with', r.ok && up2 < 60 && has(r.rows, new RegExp('^build ' + init.length + ' bytes')), r.rows.join(' / '));
} catch (e) { check('the run went through', false, e.stack); }
finally { try { if (c) c.close(); } catch { /* gone */ } spawnSync('taskkill', ['/pid', String(p.pid), '/T', '/F'], { windowsHide: true }); try { fs.rmSync(tmp, { recursive: true, force: true }); } catch { /* left for Windows */ } }
console.log('\n' + pass + ' passed, ' + bad + ' failed'); process.exit(bad ? 1 : 0);
