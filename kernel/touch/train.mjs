// The touch training's log (9 Dec 2026) pulled off the phone and read: where Vereonix's taps land against the dots, where his
// swipes in from each edge start, how fast he drags and flicks, how long he holds a key, each way up. Starnet OS's TOUCH
// TRAINING page (os.c, started by the cable's `train`) writes /tmp/touch-train.log. Vereonix, 9 Dec: "we should do training for
// the touch screen ... then can learn how to make the inputs feel natural ... the scroll acceleration and deceleration, how
// long a scroll list should keep scrolling even once finger lifted", and "you then grab the results from the touch sensors".
//   node kernel/touch/train.mjs pull [phone.mjs's --com/--wifi]   the log off the phone, kept, then read
//   node kernel/touch/train.mjs <log file>                         a kept log read again
// Kept in docs/touch-training/<date>-<time>.log with its reading beside it as .md (no keys in it: touches only).
// Node core only. Exit 0 read, 1 nothing to read, 2 no phone.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { open, pull } from '../../cable/phone.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const KEEP = path.join(here, '..', '..', 'docs', 'touch-training');
const WAY = ['as it came (buttons at the bottom)', 'upside down (buttons at the top, the thumb way)', 'sideways, buttons on the left', 'sideways, buttons on the right'];
const EDGE = ['top', 'bottom', 'left', 'right'], BTN_EDGE = [1, 0, 2, 3];
const KIND = ['hold', 'tap', 'edge', 'drag', 'flick', 'key', 'end'];
const dims = w => w >= 2 ? [800, 480] : [480, 800];
// A place on the screen as it stands back to the panel's (os.c's trXY the other way)
const toPanel = (w, x, y) => w === 1 ? [479 - x, 799 - y] : w === 2 ? [y, 799 - x] : w === 3 ? [479 - y, x] : [x, y];
const avg = a => a.length ? a.reduce((s, v) => s + v, 0) / a.length : NaN;
const pct = (a, p) => { if (!a.length) return NaN; const s = [...a].sort((x, y) => x - y); return s[Math.min(s.length - 1, Math.floor(p * (s.length - 1) + 0.5))]; };
const r0 = v => Number.isFinite(v) ? Math.round(v) : '-';

function read(text) {
  const steps = [], head = []; let cur = null;
  for (const l of text.split(/\r?\n/)) {
    const m = l.match(/^(\d+) (\w) (.*)$/); if (!m) continue;
    const t = +m[1], k = m[2], rest = m[3];
    if (k === 'H' || k === 'Z') { head.push(rest); continue; }
    if (k === 'S') { const s = rest.match(/^(\d+) kind (\d) way (-?\d) a (\d+) at (\d+) (\d+) .*\) (.*)$/); if (!s) continue;
      cur = { i: +s[1], kind: +s[2], way: +s[3], a: +s[4], fx: +s[5], fy: +s[6], say: s[7], t, E: [], K: [], L: [], R: 0, A: '' }; steps.push(cur); continue; }
    if (!cur) continue;
    if (k === 'E') { const e = rest.split(' '); cur.E.push({ t, ph: e[0], rx: +e[1], ry: +e[2], x: +e[3], y: +e[4], turned: +e[5] }); }
    else if (k === 'K') { const e = rest.match(/^(.*) ([du])$/); if (e) cur.K.push({ t, key: e[1], down: e[2] === 'd' }); }
    else if (k === 'L') cur.L.push(rest);
    else if (k === 'R') cur.R++;
    else if (k === 'A') cur.A = rest.replace(/^\d+ /, '');
  }
  return { head, steps };
}
// The touches of a step, one finger each, from down to up
const strokes = s => { const out = []; let c = null; for (const e of s.E) { if (e.ph === 'd') { c = [e]; out.push(c); } else if (c) { c.push(e); if (e.ph === 'u') c = null; } } return out; };
// Speed along an axis at the lift: over the last 100 ms before it, as Android's VelocityTracker looks (a pause before the lift is
// rightly no fling), in px a second; and the most it reached over any 25 ms
function lift(st, axis, ms = 100) {
  const u = st[st.length - 1], from = st.filter(e => u.t - e.t <= ms);
  const a = from.length >= 2 ? from[0] : st[Math.max(0, st.length - 2)];
  const v = u.t > a.t ? (u[axis] - a[axis]) * 1000 / (u.t - a.t) : 0;
  let peak = 0; for (let i = 1, j = 0; i < st.length; i++) { while (j < i - 1 && st[i].t - st[j + 1].t >= 25) j++; const dt = st[i].t - st[j].t; if (dt >= 25) peak = Math.max(peak, Math.abs(st[i][axis] - st[j][axis]) * 1000 / dt); }   // over 25 ms at least: two readings 1 ms apart say nothing
  return { v, peak, dist: u[axis] - st[0][axis], ms: u.t - st[0].t };
}
const travel = st => Math.max(...st.map(e => Math.hypot(e.x - st[0].x, e.y - st[0].y)));
const rawOf = l => { const m = l.match(/raw (\d+),(\d+)/); return m ? [+m[1], +m[2]] : null; };

function report(name, { head, steps }) {
  const out = [], say = l => out.push(l);
  say(`# Touch training, ${name}`); say('');
  for (const h of head) say(`- ${h}`);
  const holds = steps.filter(s => s.kind === 0);
  say(`- each way held: ${holds.map(s => WAY[s.way].split(' (')[0] + ' ' + (s.A === 'held that way' ? 'by the tilt sensor' : s.A || 'not done') + ' after ' + ((steps[s.i + 1] || s).t - s.t) / 1000 + ' s').join('; ')}`);
  const done = steps.filter(s => s.A).length;
  say(`- ${steps.length} steps shown, ${done} done; taps where a swipe was asked: ${steps.reduce((n, s) => n + s.R, 0)}`); say('');

  // Taps: where they landed against the dot, on the screen as he saw it and on the panel
  say('## Taps on the dot'); say('');
  say('| Way | Off right | Off down | Spread | Moved while down (most) | Held (ms) |'); say('|---|---|---|---|---|---|');
  const allPanel = [], allMove = [], allHeld = [], wild = [];
  for (const w of [1, 0, 3, 2]) {
    const T = steps.filter(s => s.kind === 1 && s.way === w), dx = [], dy = [], mv = [], hd = [];
    for (const s of T) { const st = strokes(s)[0]; if (!st) continue; const [fw, fh] = dims(w), tx = s.fx * fw / 1000, ty = s.fy * fh / 1000;
      if (Math.hypot(st[0].x - tx, st[0].y - ty) > 100) { wild.push(WAY[w] + ': step ' + (s.i + 1) + ' came down at ' + st[0].x + ',' + st[0].y + ' for a dot at ' + r0(tx) + ',' + r0(ty)); continue; }   // over 100 px off: the grip or a slip, not aim
      dx.push(st[0].x - tx); dy.push(st[0].y - ty); mv.push(travel(st)); hd.push(st[st.length - 1].t - st[0].t);
      const [px, py] = toPanel(w, tx, ty); allPanel.push([st[0].rx - px, st[0].ry - py]); }
    allMove.push(...mv); allHeld.push(...hd);
    if (dx.length) say(`| ${WAY[w]} | ${r0(avg(dx))} px | ${r0(avg(dy))} px | ${r0(Math.max(...dx.map((v, i) => Math.hypot(v - avg(dx), dy[i] - avg(dy)))))} px | ${r0(Math.max(...mv))} px | ${r0(avg(hd))} |`);
  }
  say('');
  if (allPanel.length) {
    say(`On the panel itself, all ways together: ${r0(avg(allPanel.map(p => p[0])))} px across, ${r0(avg(allPanel.map(p => p[1])))} px down. ` +
      'An offset that stays the same on the panel whichever way up is the driver\'s mapping (cy8c-touch.c); one that turns with the phone is where the eye and the thumb meet, for Starnet OS to allow for each way.');
    say(`A tap moved at most ${r0(Math.max(...allMove))} px before it lifted (95% within ${r0(pct(allMove, 0.95))} px); Starnet OS counts more than 14 px as a swipe. Taps were held ${r0(pct(allHeld, 0.5))} ms (median), ${r0(Math.max(...allHeld))} ms at most.`);
  }
  if (wild.length) say('Left out as not aimed (over 100 px from the dot): ' + wild.join('; ') + '.');
  say('');

  // Edges: where a swipe in from each edge began
  say('## Swipes in from an edge'); say('');
  say('| Way | Edge | Asked | Began this far in | Length | Took (ms) | How it went |'); say('|---|---|---|---|---|---|---|');
  const startIn = {};
  for (const s of steps.filter(s => s.kind === 2)) {
    const w = s.way, [fw, fh] = dims(w), st = strokes(s).find(x => x.length > 1 && travel(x) > 14), btn = s.a === BTN_EDGE[w];
    const asked = s.fx === 1 ? 'start on the buttons' : 'from the edge';
    if (!st) { const k = s.K.find(x => !x.down); say(`| ${WAY[w]} | ${EDGE[s.a]}${btn ? ' (buttons)' : ''} | ${asked} | ${k ? 'on the key ' + k.key : '-'} | - | - | ${s.A || 'not done'} |`); continue; }
    const a = st[0], d = s.a === 0 ? a.y : s.a === 1 ? fh - 1 - a.y : s.a === 2 ? a.x : fw - 1 - a.x, l = lift(st, s.a < 2 ? 'y' : 'x');
    (startIn[(btn ? 'buttons ' : '') + EDGE[s.a]] ||= []).push(d);
    say(`| ${WAY[w]} | ${EDGE[s.a]}${btn ? ' (buttons)' : ''} | ${asked} | ${r0(d)} px | ${r0(Math.abs(l.dist))} px | ${l.ms} | ${s.A}${s.R ? ', ' + s.R + ' tap(s) first' : ''} |`);
  }
  say('');
  const allIn = Object.values(startIn).flat();
  if (allIn.length) say(`Swipes in began ${r0(pct(allIn, 0.5))} px from the edge (median), ${r0(Math.max(...allIn))} px at most. Starnet OS pulls the bar down only from a swipe that starts in the top 60 px.`);
  const onKey = steps.filter(s => s.kind === 2 && /began on a key/.test(s.A));
  say(`${onKey.length} of the swipes from the buttons' edge began on a touch key, which the driver keeps a key: those never reach Starnet OS as a swipe.`);
  const held = s => { const d = s.K.find(k => k.down), u = d && s.K.find(k => !k.down && k.key === d.key && k.t >= d.t); return d && u ? u.t - d.t : NaN; };
  const sw = onKey.map(held).filter(Number.isFinite), pr = steps.filter(s => s.kind === 5 && s.fx !== 1).map(held).filter(Number.isFinite);
  if (sw.length) say(`On the key from down to lift: those swipes ${Math.min(...sw)} to ${Math.max(...sw)} ms; plain presses of a key ${pr.length ? Math.min(...pr) + ' to ' + Math.max(...pr) + ' ms' : '-'}. Time alone barely parts them: a swipe has to be told by its moving up onto the screen.`);
  say('');

  // Drags and flicks, along the list
  say('## Dragging and flicking the list'); say('');
  say('| Way | Asked | Moved | Took (ms) | Speed at the lift | Fastest | '); say('|---|---|---|---|---|---|');
  const slowLift = [], gentle = [], hard = [], down = [];
  for (const s of steps.filter(s => s.kind === 3 || s.kind === 4)) {
    const st = strokes(s).find(x => x.length > 1 && travel(x) > 14); if (!st) continue; const l = lift(st, 'y');
    if (s.kind === 3) slowLift.push(Math.abs(l.v)); else if (s.a === 0) hard.push(Math.abs(l.v)); else if (s.a === 1) gentle.push(Math.abs(l.v)); else down.push(Math.abs(l.v));
    say(`| ${WAY[s.way]} | ${s.say.toLowerCase()} | ${r0(Math.abs(l.dist))} px | ${l.ms} | ${r0(Math.abs(l.v))} px/s | ${r0(l.peak)} px/s |`);
  }
  say('');
  if (gentle.length || hard.length) {
    const slowMax = Math.max(0, ...slowLift), gentleMin = gentle.length ? Math.min(...gentle) : NaN, g = avg(gentle), h = avg(hard);
    say(`Slow drags lifted at up to ${r0(slowMax)} px/s; gentle flicks at ${r0(gentleMin)} to ${r0(Math.max(...gentle))} px/s; hard ones at ${r0(Math.min(...hard))} to ${r0(Math.max(...hard))} px/s; flicks down at ${down.map(r0).join(', ')} px/s.`);
    const th = Number.isFinite(gentleMin) ? (slowMax + gentleMin) / 2 : NaN;
    say(`A first guess for the list to keep going after the lift: from ${r0(th)} px/s (halfway between his slowest flick and fastest drag), slowing evenly so a gentle flick (${r0(g)} px/s) runs on about two thirds of a screen: ${r0(g * g / (2 * 0.66 * 800))} px/s each second. A hard flick (${r0(h)} px/s) would then run on ${r0(h * h / (2 * (g * g / (2 * 0.66 * 800))))} px, about ${(h * h / (2 * (g * g / (2 * 0.66 * 800))) / 800).toFixed(1)} screens. Numbers to try on the glass, not settled.`);
  }
  say('');

  // Keys
  say('## The touch keys'); say('');
  say('| Way | Asked | Pressed | Held (ms) | Where the finger came down (raw) |'); say('|---|---|---|---|---|');
  for (const s of steps.filter(s => s.kind === 5)) {
    const d = s.K.find(k => k.down), u = s.K.find(k => !k.down), r = s.L.filter(l => /on the keys/.test(l)).map(rawOf).filter(Boolean)[0];
    say(`| ${WAY[s.way]} | ${s.say.toLowerCase()} | ${d ? d.key : '-'} | ${d && u ? u.t - d.t : '-'} | ${r ? r.join(',') : '-'} |`);
  }
  say('');
  const endKeys = steps.filter(s => s.kind === 6).flatMap(s => s.K.filter(k => k.down).map(k => k.key));
  if (endKeys.length) { say(`At ALL DONE (TAP TO GO HOME) he pressed ${endKeys.join(', ')} first: a key there should go home too.`); say(''); }
  const kern = steps.flatMap(s => s.L).filter(l => /error|bus|fires|failed|looking/i.test(l));
  say('## The driver'); say('');
  say(kern.length ? kern.slice(0, 12).map(l => '- ' + l).join('\n') : 'Nothing went wrong on the bus or in the driver during the run.');
  return out.join('\n') + '\n';
}

const args = process.argv.slice(2);
let file = args.find(a => !a.startsWith('--') && a !== 'pull');
if (args[0] === 'pull') {
  let c; try { c = await open({}, { wait: 20 }); } catch (e) { console.error('NO PHONE: ' + e.message); process.exit(2); }
  let data; try { data = await pull(c, '/tmp/touch-train.log'); } catch (e) { console.error('NOTHING TO PULL: ' + e.message + ' (has the training been run since the phone started?)'); c.close(); process.exit(1); }
  c.close();
  fs.mkdirSync(KEEP, { recursive: true });
  const d = new Date(), stamp = d.toISOString().slice(0, 10) + '-' + d.toTimeString().slice(0, 8).replace(/:/g, '');
  file = path.join(KEEP, stamp + '.log'); fs.writeFileSync(file, data);
  console.log('pulled ' + data.length + ' bytes: ' + file);
}
if (!file || !fs.existsSync(file)) { console.error('node kernel/touch/train.mjs pull | <log file>'); process.exit(1); }
const r = read(fs.readFileSync(file, 'utf8'));
if (!r.steps.length) { console.error('no steps in ' + file); process.exit(1); }
const md = report(path.basename(file, '.log'), r);
const mdFile = file.replace(/\.log$/, '') + '.md'; fs.writeFileSync(mdFile, md);
console.log(md); console.log('kept: ' + mdFile);
