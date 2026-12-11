import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
// Starnet OS's thumb rule tested (11 Dec, Vereonix: "all touch inputs shouldbe top 1/3 all scroll lists for page with options need to be
// able toscroll up so the bortom options reachtop 1/3 of screen"): each page with options is pushed up as far as it goes,
// its picture read (something in the top third, nothing below), and the last option touched there.
//   node sandbox/thumb-test.mjs [folder for pictures]
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
const here = path.dirname(fileURLToPath(import.meta.url)), PORT = 8861, U = 'http://localhost:' + PORT, pics = process.argv[2];
const sleep = t => new Promise(r => setTimeout(r, t));
const post = (p, o) => fetch(U + p, { method: 'POST', headers: { origin: U }, body: JSON.stringify(o) }).then(r => r.json());
const state = () => fetch(U + '/state').then(r => r.json());
let pass = 0, bad = 0;
const check = (n, ok, extra) => { ok ? pass++ : bad++; console.log((ok ? 'ok    ' : 'FAIL  ') + n + (ok || !extra ? '' : '  ' + extra)); };
const pic = async n => { const b = Buffer.from(await (await fetch(U + '/screen.png?' + Math.random())).arrayBuffer()); const w = b.readUInt32BE(16), h = b.readUInt32BE(20); if (w !== 480 || h !== 800) check('the screen is lit at ' + n, false, w + ' x ' + h); if (pics) fs.writeFileSync(path.join(pics, n + '.png'), b); return b; };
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
const press = async (k, hold = 60) => { await post('/key', { k, down: true }); await sleep(hold); await post('/key', { k, down: false }); await sleep(250); };
const tap = async (x, y) => { await post('/touch', { x, y, down: true }); await sleep(40); await post('/touch', { x, y, down: false }); await sleep(70); };
const drag = async (x, a, b) => { await post('/touch', { x, y: a, down: true }); for (let i = 1; i <= 6; i++) { await post('/touch', { x, y: a + (b - a) * i / 6 }); await sleep(30); } await post('/touch', { x, y: b, down: false }); await sleep(250); };
const said = async (s, n = 1) => { for (let i = 0; i < 30; i++) { const l = (await state()).log.filter(x => x === s).length; if (l >= n) return true; await sleep(150); } return false; };
const onPage = async n => { for (let i = 0; i < 30; i++) { if ((await state()).log.filter(l => /^PAGE /.test(l)).pop() === 'PAGE ' + n) return true; await sleep(150); } return false; };
const shade = async () => { await post('/touch', { x: 240, y: 20, down: true }); for (let i = 1; i <= 6; i++) { await post('/touch', { x: 240, y: 20 + i * 50 }); await sleep(30); } await post('/touch', { x: 240, y: 320, down: false }); await sleep(350); };
const swipe = async dir => { const a = dir > 0 ? 400 : 80, b = dir > 0 ? 80 : 400; await post('/touch', { x: a, y: 500, down: true }); for (let i = 1; i <= 6; i++) { await post('/touch', { x: a + (b - a) * i / 6, y: 500 }); await sleep(30); } await post('/touch', { x: b, y: 500, down: false }); await sleep(350); };
const ROW = ['qwertyuiop', 'asdfghjkl', 'zxcvbnm'];
const type = async t => { for (const c of t) { if (c === ' ') { await tap(216, 262); continue; } for (let r = 0; r < 3; r++) { const i = ROW[r].indexOf(c); if (i >= 0) await tap([0, 24, 72][r] + i * 48 + 24, 108 + r * 44 + 22); } } };
const p = spawn('node', [path.join(here, 'sandbox.mjs'), '--quiet', ...(process.env.NO_BUILD ? ['--no-build'] : [])], { env: { ...process.env, SANDBOX_PORT: String(PORT) } });
const up = async () => { for (let i = 0; i < 6; i++) await drag(240, 700, 130); await sleep(500); };
// How much of the rows a..b is not the page's own background: the colour of the very last row.
const inked = (im, a, b) => { const bg = im.px.subarray((im.w * (im.h - 1) + 2) * 3, (im.w * (im.h - 1) + 2) * 3 + 3); let n = 0; for (let y = a; y < b; y++) for (let x = 0; x < im.w; x++) if (!im.px.subarray((y * im.w + x) * 3, (y * im.w + x) * 3 + 3).equals(bg)) n++; return n / (im.w * (b - a)); };
const shot = async n => pixels(await (async () => { await pic(n); return Buffer.from(await (await fetch(U + '/screen.png?' + Math.random())).arrayBuffer()); })());
const atEnd = async (name, blankFrom) => { await up(); const a = await shot(name); await up(); const b = await shot(name); const top = inked(a, 100, 267), low = inked(a, blankFrom, 795);
  check(name + ': scrolls until the last option is up by the thumb, blank below', top > 0.05 && low < 0.004, 'above ' + (top * 100).toFixed(1) + '%, below ' + (low * 100).toFixed(2) + '%');
  check(name + ': and no further', a.px.subarray(480 * 100 * 3).equals(b.px.subarray(480 * 100 * 3))); };
try {
  let on = false; for (let i = 0; i < 400 && !on; i++) { await sleep(500); on = await state().then(s => s.log.some(l => l.startsWith('READY'))).catch(() => false); }
  check('it boots', on); if (!on) throw new Error('no boot');
  await sleep(1500); await tap(240, 650); await said('PAGE 1'); await sleep(1500);
  await atEnd('command', 345);
  await press('start'); await sleep(500); await tap(400, 76); check('STATION opens', await said('HP 2')); await sleep(500);
  await atEnd('station', 345); const v = (await state()).log.filter(l => /^VIEW /.test(l)).length; await tap(240, 240); await sleep(500); check('the last STATION row opens by the thumb', (await state()).log.filter(l => /^VIEW /.test(l)).length > v); await press('start'); await sleep(500);
  await shade(); await said('SHADE 1'); await pic('settings');
  const shut = async () => (await state()).log.filter(l => l === 'SHADE 0').length;
  await drag(240, 700, 130); await sleep(500); const s1 = await shot('settings-end');
  check('SETTINGS: pushed up it scrolls, and stays open', await shut() === 0 && inked(s1, 450, 795) < 0.004, 'below ' + (inked(s1, 450, 795) * 100).toFixed(2) + '%');
  await tap(350, 130); check('and POWER, near the bottom before, is up by the thumb', await said('PAGE 7')); await sleep(500);
  await atEnd('power', 345); await press('back'); await sleep(500);
  await shade(); await drag(240, 700, 130); await sleep(300); const z = await shut(); await drag(240, 700, 130); await sleep(600); check('SETTINGS: pushed up again at its end, it shuts', await shut() > z);
  await shade(); await tap(120, 385); check('ABOUT opens', await said('PAGE 6')); await sleep(500); await press('back'); await sleep(500);
  await shade(); await tap(350, 290); await said('PAGE 12'); await sleep(500); await atEnd('buttons', 345);
  await tap(360, 232); check('the last button opens its jobs', await said('PAGE 14')); await sleep(500); await atEnd('pick', 345);
 }
catch (e) { bad++; console.log('FAIL  ' + e.stack); } finally { p.kill(); }
console.log(pass + ' passed, ' + bad + ' failed'); process.exit(bad ? 1 : 0);
