// The touch training (9 Dec 2026) run end to end in a sandbox of its own on 8891, with the pretend air's stand-in tilt
// sensor: started over the cable (`train`), every step done as Vereonix would (each way up held by tilting, the dots tapped, the
// edges swiped, the list dragged and flicked, the keys pressed), a tap where a swipe is asked refused, and the log read back.
// Vereonix, 9 Dec: "we should do training for the touch screen, have me do different inputs and gestures, and from different screen
// rotation orientations". Exit 0 all passed.
//   node sandbox/train-test.mjs [folder for pictures] [--log <file>]   (NO_BUILD=1: the last build)
import fs from 'node:fs';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { OUT } from './build.mjs';
import { open } from '../cable/phone.mjs';
const here = path.dirname(fileURLToPath(import.meta.url)), PORT = 8891, U = 'http://localhost:' + PORT;
const args = process.argv.slice(2), li = args.indexOf('--log'), logOut = li >= 0 ? args.splice(li, 2)[1] : null, pics = args[0];
const sleep = t => new Promise(r => setTimeout(r, t));
const post = (p, o) => fetch(U + p, { method: 'POST', headers: { origin: U }, body: JSON.stringify(o) }).then(r => r.json());
let pass = 0, bad = 0; const lines = [];
const check = (n, ok, extra) => { ok ? pass++ : bad++; console.log((ok ? 'ok    ' : 'FAIL  ') + n + (ok || !extra ? '' : '  ' + extra)); return ok; };
const said = async (re, ms = 8000) => { const t = Date.now(); while (Date.now() - t < ms) { if (lines.some(l => re.test(l))) return true; await sleep(100); } return false; };
const AIR = { 0: '0', 1: '2', 3: '1', 2: '3' };          // the way to the air's tilt letter (its 1 is buttons right, our 3)
const KEY = { 5: 'back', 6: 'start', 7: 'search' };
// The panel's place for a place on the screen as it stands, the inverse of os.c's trXY.
const raw = (w, x, y) => w === 1 ? { x: 479 - x, y: 799 - y } : w === 2 ? { x: y, y: 799 - x } : w === 3 ? { x: 479 - y, y: x } : { x, y };
const dims = w => w >= 2 ? [800, 480] : [480, 800];
const touch = (w, x, y, down) => post('/touch', { ...raw(w, Math.round(x), Math.round(y)), ...(down === undefined ? {} : { down }) });
const tap = async (w, x, y) => { await touch(w, x, y, true); await sleep(60); await touch(w, x, y, false); };
const swipe = async (w, a, b, steps, ms) => { await touch(w, a[0], a[1], true); for (let i = 1; i <= steps; i++) { await touch(w, a[0] + (b[0] - a[0]) * i / steps, a[1] + (b[1] - a[1]) * i / steps); await sleep(ms); } await touch(w, b[0], b[1], false); };
const press = async (k, hold = 80) => { await post('/key', { k, down: true }); await sleep(hold); await post('/key', { k, down: false }); };
const shot = async n => { if (!pics) return; fs.mkdirSync(pics, { recursive: true }); fs.writeFileSync(path.join(pics, 'train-' + n + '.png'), Buffer.from(await (await fetch(U + '/screen.png?' + Math.random())).arrayBuffer())); };

fs.rmSync(path.join(OUT, 'settings-' + PORT + '.img'), { force: true });
const p = spawn('node', [path.join(here, 'sandbox.mjs'), '--wifi', '--quiet', ...(process.env.NO_BUILD ? ['--no-build'] : [])], { env: { ...process.env, SANDBOX_PORT: String(PORT) } });
let rest = ''; p.stdout.on('data', d => { rest += d; const a = rest.split(/\r?\n/); rest = a.pop(); for (const l of a) lines.push(l.replace(/^ {2}phone: /, '')); });
p.stderr.on('data', d => process.stderr.write(d));
let c;
try {
  check('it boots', await said(/^READY/, 120000));
  check('it finds the stand-in tilt sensor', lines.some(l => /^TILT \/dev\/input\/event\d$/.test(l)));
  await post('/touch', { x: 240, y: 500, down: true }); await sleep(30); await post('/touch', { x: 240, y: 300 }); await post('/touch', { x: 240, y: 200, down: false }); await sleep(400);   // past the lock screen first
  c = await open({ port: PORT + 4 }, { wait: 30 });
  const r = await c.cmd('train');
  check('the cable starts it', r.ok && /touch training started/.test(r.end), r.end);
  check('it says so, with its steps', await said(/^TRAIN start, 73 steps, \/tmp\/touch-train\.log$/, 4000), lines.filter(l => /TRAIN/.test(l)).join(' / '));
  check('its page', await said(/^PAGE 15$/, 2000));
  const logNow = async () => { const x = await c.cmd('cat /tmp/touch-train.log', { ms: 30000 }); return x.ok ? x.rows : []; };
  const stepNow = async () => { const l = (await logNow()).filter(x => / S \d+ kind /.test(x)).pop(); if (!l) return null; const m = l.match(/ S (\d+) kind (\d) way (-?\d) a (\d+) at (\d+) (\d+) .*\) (.*)$/); return m && { i: +m[1], kind: +m[2], way: +m[3], a: +m[4], fx: +m[5], fy: +m[6], say: m[7] }; };
  let shots = new Set(), refused = false, began = false, steps = 0, ways = new Set(), turned = [];
  for (let guard = 0; guard < 90; guard++) {
    const s = await stepNow(); if (!s) { check('a step to do', false); break; }
    const w = s.way, [fw, fh] = dims(w < 0 ? 0 : w), name = ['hold', 'tap', 'edge', 'drag', 'flick', 'key', 'end'][s.kind] + '-' + w;
    if (!shots.has(name) && s.kind !== 6) { shots.add(name); if (s.kind !== 0) { await sleep(250); await shot(String(s.i).padStart(2, '0') + '-' + name); } }
    if (s.kind === 0) { await post('/air', { c: AIR[w] }); ways.add(w); }
    else if (s.kind === 1) await tap(w, s.fx * fw / 1000 + 6, s.fy * fh / 1000 - 4);
    else if (s.kind === 2) {
      if (!refused) { await tap(w, fw / 2, fh / 2); await sleep(500); refused = (await logNow()).some(x => / R \d+ a tap, not a swipe/.test(x)); check('a tap where a swipe is asked is refused', refused); }
      if (s.fx === 1) { await press(KEY[5]); began = true; }      // here the driver keeps a finger started on the keys a key
      else { const a = s.a, from = a === 0 ? [fw / 2, 4] : a === 1 ? [fw / 2, fh - 4] : a === 2 ? [4, fh / 2] : [fw - 4, fh / 2], to = a === 0 ? [fw / 2, 320] : a === 1 ? [fw / 2, fh - 320] : a === 2 ? [320, fh / 2] : [fw - 320, fh / 2]; await swipe(w, from, to, 8, 25); }
    }
    else if (s.kind === 3 || s.kind === 4) { const up = s.kind === 3 ? s.a === 0 : s.a < 2, y1 = fh * 0.85, y2 = fh * 0.45; await swipe(w, [fw / 2, up ? y1 : y2], [fw / 2, up ? y2 : y1], s.kind === 3 ? 14 : 4, s.kind === 3 ? 70 : 12); }
    else if (s.kind === 5) await press(KEY[s.a], s.fx === 1 ? 2100 : 90);
    else if (s.kind === 6) { await shot('99-end'); await tap(0, 240, 600); break; }
    let moved = false; for (let t = 0; t < 40 && !moved; t++) { await sleep(150); const n = await stepNow(); moved = !n || n.i > s.i; }
    if (!moved) { check('step ' + s.i + ' (' + s.say + ') goes on', false); break; }
    steps++;
  }
  check('all 72 steps done', steps === 72, 'done ' + steps);
  check('every way held, by tilting', ways.size === 4, [...ways].join(','));
  check('a start on the buttons taken as the swipe', began && (await logNow()).some(x => /began on a key/.test(x)));
  check('it ends and goes home', await said(/^TRAIN ended \(all done\) at step 73 of 73$/, 4000) && await said(/^PAGE 1$/, 2000), lines.filter(l => /TRAIN|PAGE/.test(l)).slice(-3).join(' / '));
  // How a touch feels since his training (9 Dec): a flick goes on, a slow drag does not, a tap may roll 25 px
  await post('/air', { c: '0' }); await said(/^TURN AS IT CAME/, 4000); await sleep(600);
  const n0 = lines.length, since = re => lines.slice(n0).some(l => re.test(l));
  await swipe(0, [240, 400], [240, 650], 20, 60); await sleep(800);
  check('a slow drag does not coast', !since(/^FLING/), lines.slice(n0).filter(l => /FLING/.test(l)).join(' / '));
  await swipe(0, [240, 700], [240, 380], 4, 12); await sleep(800);
  check('a flick coasts on', since(/^FLING -?\d+ px\/s$/), lines.slice(n0).slice(-5).join(' / '));
  const n1 = lines.length; await touch(0, 400, 66, true); for (let i = 1; i <= 5; i++) { await touch(0, 400, 66 + i * 5); await sleep(15); } await touch(0, 400, 91, false); await sleep(500);
  check('a tap that rolls 25 px is still a tap', lines.slice(n1).some(l => /^HP 2$/.test(l)), lines.slice(n1).join(' / '));
  const log = await logNow();
  const E = log.filter(x => / E [dmu] /.test(x)), K = log.filter(x => / K /.test(x));
  check('touches logged, down, moves and lifts', E.some(x => / E d /.test(x)) && E.some(x => / E m /.test(x)) && E.some(x => / E u /.test(x)), E.length + ' lines');
  check('the keys logged', K.length >= 8, K.length + ' lines');
  for (const w of [1, 0, 3, 2]) check('turned ' + w + ' while its steps ran', log.some(x => new RegExp(' E d \\d+ \\d+ \\d+ \\d+ ' + w + '$').test(x)));
  const first = log.find(x => / S 1 kind 1 way 1 /.test(x)), tapE = log.slice(log.indexOf(first)).find(x => / E d /.test(x));
  if (tapE) { const [, , , , px, py] = tapE.split(' ').slice(1).map(Number); check('the first tap lands on its dot, upside down', Math.abs(px - (57 + 6)) <= 2 && Math.abs(py - (96 - 4)) <= 2, tapE); }
  if (logOut) { fs.writeFileSync(logOut, log.join('\n') + '\n'); console.log('the log: ' + logOut + ' (' + log.length + ' lines)'); }
  check('no crash', !lines.some(l => /Segmentation|Oops|Kernel panic|BUG/.test(l)));
} catch (e) { check('ran without an error', false, e.stack); }
if (c) c.close();
p.kill(); try { spawn('taskkill', ['/pid', String(p.pid), '/T', '/F']); } catch { /* gone */ }
console.log(`\n${pass} of ${pass + bad} passed`);
process.exit(bad ? 1 : 0);
