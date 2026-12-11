// Starnet OS's screen turned round tested (3 Dec 2026, Vereonix: "the HTC mozart is actually better to use upside down", and "a
// system setting to set the default "upright" oriention for when "auto-rotate" is off"). Its own sandbox on 8911, with the
// pretend air, whose stand-in tilt sensor (air.c) is turned from here. The picture is checked to be the same page turned
// half round, touch is checked to follow it, and AUTO-ROTATE and UPRIGHT are set by touch on the pulled-down bar, as Vereonix
// would, then kept over a restart. Exit 0 all passed.
//   node sandbox/turn-test.mjs [folder for pictures]
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { OUT } from './build.mjs';
const here = path.dirname(fileURLToPath(import.meta.url)), PORT = 8911, U = 'http://localhost:' + PORT, pics = process.argv[2];
const sleep = t => new Promise(r => setTimeout(r, t));
const post = (p, o) => fetch(U + p, { method: 'POST', headers: { origin: U }, body: JSON.stringify(o) }).then(r => r.json());
let pass = 0, bad = 0, lines = [], from = 0, upside = false;      // upside: the screen as this test expects it, so a touch lands where it means
const check = (n, ok, extra) => { ok ? pass++ : bad++; console.log((ok ? 'ok    ' : 'FAIL  ') + n + (ok || !extra ? '' : '  ' + extra)); return ok; };
// The screen's picture as RGB, from the PNG QEMU gives (8 bit RGB or RGBA, the five filters).
function pixels(b) {
  let i = 8, w = 0, h = 0, ct = 0; const idat = [];
  while (i < b.length) { const n = b.readUInt32BE(i), t = b.toString('ascii', i + 4, i + 8); if (t === 'IHDR') { w = b.readUInt32BE(i + 8); h = b.readUInt32BE(i + 12); ct = b[i + 17]; } if (t === 'IDAT') idat.push(b.subarray(i + 8, i + 8 + n)); i += 12 + n; }
  const bpp = ct === 6 ? 4 : 3, st = w * bpp, raw = zlib.inflateSync(Buffer.concat(idat)), out = Buffer.alloc(w * h * 3); let prev = Buffer.alloc(st), cur = Buffer.alloc(st);
  for (let y = 0; y < h; y++) {
    const f = raw[y * (st + 1)], ln = raw.subarray(y * (st + 1) + 1, (y + 1) * (st + 1));
    for (let x = 0; x < st; x++) { const a = x >= bpp ? cur[x - bpp] : 0, u = prev[x], c = x >= bpp ? prev[x - bpp] : 0; let v = ln[x];
      if (f === 1) v += a; else if (f === 2) v += u; else if (f === 3) v += (a + u) >> 1; else if (f === 4) { const p = a + u - c, pa = Math.abs(p - a), pb = Math.abs(p - u), pc = Math.abs(p - c); v += pa <= pb && pa <= pc ? a : pb <= pc ? u : c; } cur[x] = v & 255; }
    for (let x = 0; x < w; x++) cur.copy(out, (y * w + x) * 3, x * bpp, x * bpp + 3); [prev, cur] = [cur, prev];
  }
  return { w, h, px: out };
}
// How much of b is not a turned half round: 0 is exactly the same page upside down. And how much of b differs from a as it is.
const offTurned = (a, b) => { const n = a.w * a.h; let d = 0; for (let i = 0; i < n; i++) { const j = n - 1 - i; if (a.px[3 * i] !== b.px[3 * j] || a.px[3 * i + 1] !== b.px[3 * j + 1] || a.px[3 * i + 2] !== b.px[3 * j + 2]) d++; } return d / n; };
// The same for a page with the bar: upside down it is at the foot, so turned back its page starts at the very top, 56 higher.
const offBarred = (a, b) => { let d = 0; const n = a.w * (a.h - 56); for (let y = 56; y < a.h; y++) for (let x = 0; x < a.w; x++) { const i = y * a.w + x, j = b.w * b.h - 1 - ((y - 56) * a.w + x); if (a.px[3 * i] !== b.px[3 * j] || a.px[3 * i + 1] !== b.px[3 * j + 1] || a.px[3 * i + 2] !== b.px[3 * j + 2]) d++; } return d / n; };
const differs = (a, b) => { const n = a.w * a.h; let d = 0; for (let i = 0; i < n * 3; i += 3) if (a.px[i] !== b.px[i] || a.px[i + 1] !== b.px[i + 1] || a.px[i + 2] !== b.px[i + 2]) d++; return d / n; };
const pic = async n => { const b = Buffer.from(await (await fetch(U + '/screen.png?' + Math.random())).arrayBuffer()); if (b.readUInt32BE(16) !== 480 || b.readUInt32BE(20) !== 800) check('the screen is lit at ' + n, false); if (pics) fs.writeFileSync(path.join(pics, n + '.png'), b); return pixels(b); };
const key = (k, down) => post('/key', { k, down });
const press = async (k, hold = 60) => { await key(k, true); await sleep(hold); await key(k, false); await sleep(300); };
// Touch where the page means: on the panel that is the other corner while the screen is upside down.
const at = (x, y) => upside ? { x: 479 - x, y: 799 - y } : { x, y };
// Upside down the bar is at the bottom (10 Dec), so a page's places are 56 higher on the glass.
const tap = async (x, y) => { const p = at(x, upside ? y - 56 : y); await post('/touch', { ...p, down: true }); await sleep(40); await post('/touch', { ...p, down: false }); await sleep(250); };
const shade = async () => { await post('/touch', { ...at(240, 20), down: true }); for (let i = 1; i <= 6; i++) { await post('/touch', at(240, 20 + i * 50)); await sleep(30); } await post('/touch', { ...at(240, 320), down: false }); await sleep(350); };
const tilt = c => post('/air', { c });
const said = async (re, ms = 8000) => { const t = Date.now(); while (Date.now() - t < ms) { if (lines.slice(from).some(l => re.test(l))) return true; await sleep(100); } return false; };
const quiet = (re, ms) => sleep(ms).then(() => !lines.slice(from).some(l => re.test(l)));
const mark = () => { from = lines.length; };
const AUTO = [120, 480], UPRIGHT = [350, 480];        // the bar's last row
fs.rmSync(path.join(OUT, 'settings-' + PORT + '.img'), { force: true });      // a phone as it came
const p = spawn('node', [path.join(here, 'sandbox.mjs'), '--wifi', '--quiet', ...(process.env.NO_BUILD ? ['--no-build'] : [])], { env: { ...process.env, SANDBOX_PORT: String(PORT) } });
let rest = ''; p.stdout.on('data', d => { rest += d; const a = rest.split(/\r?\n/); rest = a.pop(); for (const l of a) lines.push(l.replace(/^ {2}phone: /, '')); });
try {
  check('it boots', await said(/^READY/, 200000)); await sleep(1500);
  check('it finds the stand-in tilt sensor', lines.some(l => /^TILT \/dev\/input\/event\d$/.test(l)), lines.find(l => /^TILT/.test(l)));
  check('as it came: AUTO-ROTATE on, UPRIGHT as it came', lines.includes('SCREENTURN auto=1 upright=0'), lines.find(l => /^SCREENTURN/.test(l)));
  check('standing as it came, it does not turn', !lines.some(l => /^TURN /.test(l)));
  mark(); await tap(240, 650); await said(/^PAGE 1$/); await sleep(1500); const home = await pic('t1-home');
  // turned round by the sensor
  mark(); await tilt('2'); check('turned upside down, the screen turns with it', await said(/^TURN UPSIDE DOWN, tilted$/)); upside = true; await sleep(700);
  const down = await pic('t2-home-upside-down'); const off = offBarred(home, down), dif = differs(home, down);
  check('the picture is the same page, turned half round, its bar at the bottom', off < 0.01 && dif > 0.05, 'off by ' + (off * 100).toFixed(2) + '%, differs ' + (dif * 100).toFixed(1) + '%');
  mark(); await shade(); check('touch turns with it: pulled from the top as it now stands, the bar opens', await said(/^SHADE 1$/)); await sleep(300); await pic('t3-bar-upside-down');
  mark(); await press('back'); await said(/^SHADE 0$/);
  mark(); await tilt('f'); check('laid flat, it stays as it was', await quiet(/^TURN /, 1500));
  mark(); await tilt('f'); check('flat on a table, it stays as it was', await quiet(/^TURN /, 1500));
  mark(); await tilt('0'); await sleep(120); await tilt('2'); check('a moment the other way does not turn it', await quiet(/^TURN /, 1500), lines.slice(from).filter(l => /TILT|TURN/.test(l)).join(' / '));
  mark(); await tilt('0'); check('stood up as it came, it turns back', await said(/^TURN AS IT CAME, tilted$/)); upside = false;
  // screen off: the sensor is let go, and read at once when it wakes
  mark(); await press('power'); await said(/^SCREEN OFF$/); await tilt('2'); check('screen off: turning the phone does nothing', await quiet(/^TURN /, 1500));
  mark(); await press('power'); check('woken upside down, it is the right way up at once', await said(/^SCREEN ON$/) && await said(/^TURN UPSIDE DOWN, tilted$/, 3000)); upside = true; await sleep(500); await pic('t4-lock-upside-down');
  mark(); await tilt('0'); await said(/^TURN AS IT CAME, tilted$/); upside = false;
  // AUTO-ROTATE off, UPRIGHT upside down, on the bar
  mark(); await tap(240, 650); await said(/^PAGE 1$/); await shade(); await said(/^SHADE 1$/);
  mark(); await tap(...AUTO); check('AUTO-ROTATE on the bar turns it off', await said(/^AUTOROTATE 0$/)); await sleep(300); await pic('t5-bar-auto-off');
  mark(); await tilt('2'); check('with it off, turning the phone does nothing', await quiet(/^TURN /, 1500));
  mark(); await tap(...UPRIGHT); check('UPRIGHT on the bar set to upside down turns the screen at once', await said(/^UPRIGHT UPSIDE DOWN$/) && await said(/^TURN UPSIDE DOWN, upright$/)); upside = true; await sleep(400); await pic('t6-bar-upright-upside-down');
  mark(); await tilt('0'); check('and it stays upside down, whichever way the phone is', await quiet(/^TURN /, 1500));
  // kept over a restart
  mark(); await tap(350, 380); await said(/^PAGE 7$/); mark(); await tap(240, 285);
  check('restarted, both are kept', await said(/^STARNET OS starting/, 30000) && await said(/^SCREENTURN auto=0 upright=1$/, 8000), lines.slice(from).find(l => /^SCREENTURN/.test(l)));
  await said(/^READY/, 60000); await sleep(1500); const lock = await pic('t7-lock-after-restart');
  mark(); await tilt('2'); await sleep(300); await tilt('0'); check('after it, the sensor still does nothing', await quiet(/^TURN /, 1500));
  // AUTO-ROTATE back on: the sensor decides again, at once
  mark(); await tap(240, 650); check('opened from the lock screen upside down', await said(/^PAGE 1$/)); await shade(); await said(/^SHADE 1$/);
  mark(); await tap(...AUTO); check('AUTO-ROTATE back on, standing as it came, it turns to the sensor at once', await said(/^AUTOROTATE 1$/) && await said(/^TURN AS IT CAME, tilted$/, 3000)); upside = false;
  mark(); await press('back'); await press('start'); await press('power'); await said(/^SCREEN OFF$/); mark(); await press('power'); await said(/^SCREEN ON$/); await sleep(800);
  const lock2 = await pic('t8-lock-as-it-came'); const off2 = offTurned(lock, lock2);
  check('the lock screen upside down then as it came: the same page turned', off2 < 0.06, 'off by ' + (off2 * 100).toFixed(2) + '% (the big clock may have moved on a minute)');
} catch (e) { bad++; console.log('FAIL  ' + e.stack); } finally { if (bad) console.log(lines.slice(-60).join('\n')); p.kill(); }
console.log(pass + ' passed, ' + bad + ' failed'); process.exit(bad ? 1 : 0);
