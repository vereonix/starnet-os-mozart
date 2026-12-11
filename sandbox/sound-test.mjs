// Starnet OS's sound and light tested (1 Dec 2026): what its speaker played is read back and its notes
// measured, the microphone is given a steady note, and the light is read from the board's own pins,
// never from what the phone says of it. Its own sandbox on 8951; nothing is heard on this PC and its
// microphone is not touched. About six minutes. Exit 0 all passed.
//   node sandbox/sound-test.mjs [folder for pictures]
import fs from 'node:fs';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { OUT } from './build.mjs';
const here = path.dirname(fileURLToPath(import.meta.url)), PORT = 8951, U = 'http://localhost:' + PORT, pics = process.argv[2], RATE = 44100;
const OUTF = path.join(OUT, 'sound-test-out.wav').replace(/\\/g, '/'), MICF = path.join(OUT, 'sound-test-mic.raw').replace(/\\/g, '/');
const sleep = t => new Promise(r => setTimeout(r, t));
const post = (p, o) => fetch(U + p, { method: 'POST', headers: { origin: U }, body: JSON.stringify(o) }).then(r => r.json());
const get = p => fetch(U + p).then(r => r.json());
let pass = 0, bad = 0, lines = [], from = 0;
const check = (n, ok, extra) => { ok ? pass++ : bad++; console.log((ok ? 'ok    ' : 'FAIL  ') + n + (ok || extra === undefined ? '' : '  ' + extra)); return ok; };
const pic = async n => { const b = Buffer.from(await (await fetch(U + '/screen.png?' + Math.random())).arrayBuffer()); if (b.readUInt32BE(16) !== 480 || b.readUInt32BE(20) !== 800) check('the screen is lit at ' + n, false); if (pics) fs.writeFileSync(path.join(pics, n + '.png'), b); };
const press = async (k, hold = 60) => { await post('/key', { k, down: true }); await sleep(hold); await post('/key', { k, down: false }); await sleep(300); };
const tap = async (x, y) => { await post('/touch', { x, y, down: true }); await sleep(40); await post('/touch', { x, y, down: false }); await sleep(120); };
const said = async (re, ms = 15000) => { const t = Date.now(); while (Date.now() - t < ms) { if (lines.slice(from).some(l => re.test(l))) return true; await sleep(100); } return false; };
const mark = () => { from = lines.length; };
const shade = async () => { await post('/touch', { x: 240, y: 20, down: true }); for (let i = 1; i <= 6; i++) { await post('/touch', { x: 240, y: 20 + i * 50 }); await sleep(30); } await post('/touch', { x: 240, y: 320, down: false }); await sleep(350); };
const swipe = async dir => { const a = dir > 0 ? 400 : 80, b = dir > 0 ? 80 : 400; await post('/touch', { x: a, y: 500, down: true }); for (let i = 1; i <= 6; i++) { await post('/touch', { x: a + (b - a) * i / 6, y: 500 }); await sleep(30); } await post('/touch', { x: b, y: 500, down: false }); await sleep(350); };
const soundPage = async () => { await shade(); await tap(120, 380); };
const ROW = ['qwertyuiop', 'asdfghjkl', 'zxcvbnm'];
const type = async t => { let sym = false; for (const c of t) { const d = '1234567890'.indexOf(c); if ((d >= 0) !== sym) { await tap(36, 767); sym = d >= 0; } if (d >= 0) { await tap(d * 48 + 24, 569); continue; } for (let r = 0; r < 3; r++) { const i = ROW[r].indexOf(c); if (i >= 0) await tap([0, 24, 72][r] + i * 48 + 24, 536 + r * 66 + 33); } } if (sym) await tap(36, 767); };
// What the speaker played since a place in the file: the loud enough pieces of 1024 samples, each with the nearest of some notes.
const size = () => { try { return fs.statSync(OUTF).size; } catch { return 0; } };
function heard(at, notes) {
  const from = Math.max(44, at - (at - 44) % 4), n = Math.max(0, Math.floor((size() - from) / 4)), b = Buffer.alloc(n * 4), f = fs.openSync(OUTF, 'r'); fs.readSync(f, b, 0, b.length, from); fs.closeSync(f);
  const out = [], secs = {}; let peak = 0;
  for (let i = 0; i + 1024 <= n; i += 1024) {
    let sum = 0; const x = []; for (let j = 0; j < 1024; j++) { const s = b.readInt16LE((i + j) * 4); x.push(s); sum += s * s; if (Math.abs(s) > peak) peak = Math.abs(s); }
    if (Math.sqrt(sum / 1024) < 60) continue;
    let best = 0, bp = 0; for (const hz of notes) { let re = 0, im = 0; for (let j = 0; j < 1024; j++) { const a = 2 * Math.PI * hz * j / RATE; re += x[j] * Math.cos(a); im += x[j] * Math.sin(a); } const p = re * re + im * im; if (p > bp) { bp = p; best = hz; } }
    secs[best] = (secs[best] || 0) + 1024 / RATE; if (out[out.length - 1] !== best) out.push(best);
  }
  return { notes: out, peak, secs };
}
// The emulator's recorder runs behind, so what was played is looked for over some seconds.
async function hears(at, notes, ok, ms = 9000) { const t = Date.now(); for (;;) { const h = heard(at, notes); if (ok(h) || Date.now() - t > ms) return h; await sleep(400); } }
const hasRun = (a, want) => a.some((_, i) => want.every((w, k) => a[i + k] === w));
// The light over a stretch: how long each lamp was lit, how often it came on, whether both were ever lit at once.
async function watch(ms) {
  const t0 = Date.now(), first = (await get('/lamps')).now; await sleep(ms); const t1 = Date.now(), log = (await get('/lamps')).log.filter(x => x.t > t0 && x.t <= t1);
  const r = { red: 0, green: 0, redOn: 0, greenOn: 0, both: 0 }; let now = first, t = t0;
  for (const e of [...log, { t: t1, ...now, end: 1 }]) { const d = e.t - t; if (now.red) r.red += d; if (now.green) r.green += d; if (now.red && now.green) r.both += d; if (!e.end) { if (e.red && !now.red) r.redOn++; if (e.green && !now.green) r.greenOn++; now = e; } t = e.t; }
  r.ms = t1 - t0; r.redShare = r.red / r.ms; r.greenShare = r.green / r.ms; return r;
}
const LOOKS = {
  off: w => w.red + w.green === 0, red: w => w.redShare > .97 && !w.green, green: w => w.greenShare > .97 && !w.red,
  redFast: w => w.redOn >= 2.4 * w.ms / 1000 && !w.green, greenFast: w => w.greenOn >= 2.4 * w.ms / 1000 && !w.red,
  greenSlow: w => Math.abs(w.greenOn - w.ms / 2000) < 1.2 && w.greenShare < .35 && w.greenShare > .05 && !w.red,
  yellow: w => w.redShare > .8 && w.greenShare > .8,
  flicker: w => w.redShare > .9 && w.greenOn > w.ms / 400 && w.greenShare > .2 && w.greenShare < .8,
  alert: w => w.greenShare > .9 && w.redShare > .25 && w.redShare < .75,
  turns: w => w.redOn >= w.ms / 1000 - 1.5 && w.greenOn >= w.ms / 1000 - 1.5 && w.redShare > .25 && w.greenShare > .25 && w.both === 0 };
const look = async (n, l, ms = 4000) => { const w = await watch(ms); check(n, LOOKS[l](w), JSON.stringify(w)); };
const settings = path.join(OUT, 'settings-' + PORT + '.img'); for (const f of [settings, OUTF]) fs.rmSync(f, { force: true });
{ const n = RATE * 900, b = Buffer.alloc(n * 4); for (let i = 0; i < n; i++) { const s = Math.round(9000 * Math.sin(i * 2 * Math.PI * 500 / RATE)); b.writeInt16LE(s, i * 4); b.writeInt16LE(s, i * 4 + 2); } fs.writeFileSync(MICF, b); }
const p = spawn('node', [path.join(here, 'sandbox.mjs'), '--wifi', ...(process.env.NO_BUILD ? ['--no-build'] : [])], { env: { ...process.env, SANDBOX_PORT: String(PORT), SANDBOX_AUDIO: OUTF, SANDBOX_MIC: MICF } });
let rest = ''; p.stdout.on('data', d => { rest += d; const a = rest.split(/\r?\n/); rest = a.pop(); for (const l of a) lines.push((process.env.STOP ? (l.includes('DBG') || l.includes('MIC ') ? '' : '') : '') + l.replace(/^ {2}phone: /, '')), process.env.STOP && /DBG|MIC/.test(l) && console.log(Date.now() % 1000000, size(), l); });
const row = () => { const l = lines.map(x => x.match(/^NET (\d+) \d Starnet Test$/)).filter(Boolean).pop(); return l ? 196 + l[1] * 88 + 40 : -1; };
try {
  check('it boots, with a speaker, a microphone, a light and a battery', await said(/^READY/, 200000) && lines.some(l => /speaker yes, microphone yes/.test(l)) && lines.some(l => /LIGHT yes, BATTERY 72/.test(l)));
  let h = await hears(0, [523, 659, 784, 1047], h => hasRun(h.notes, [523, 659, 784, 1047]), 15000); check('its hello is heard, four notes rising', hasRun(h.notes, [523, 659, 784, 1047]), JSON.stringify(h)); await look('no light with nothing to say', 'off');
  await tap(240, 650); await sleep(500);
  // volume
  const blip = async k => { await sleep(700); const at = size(); await press(k); await sleep(1100); return heard(at, [880, 440, 1500]); };
  let a = await blip('volup'); check('VOLUME UP plays a note', a.notes.includes(880), JSON.stringify(a)); for (let i = 0; i < 4; i++) a = await blip('volup'); const loud = a.peak; for (let i = 0; i < 8; i++) a = await blip('voldown'); const soft = a.peak;
  check('louder is louder: 10 against 2', loud > soft * 5 && soft > 0, loud + ' against ' + soft); check('10 does not overdrive', loud < 32767, loud);
  for (let i = 0; i < 2; i++) a = await blip('voldown'); check('0 is silent', lines.some(l => l === 'VOLUME 0') && a.peak < 60, JSON.stringify(a)); await pic('s1-silent');
  for (let i = 0; i < 6; i++) await press('volup');
  mark(); await soundPage(); check('SOUND on the bar opens', await said(/^PAGE 10/)); await sleep(1500); await pic('s2-sound');
  const at1 = size(); for (let i = 0; i < 8; i++) { await tap(240, 420); await sleep(1500); } const four = h => hasRun(h.notes, [784, 1047, 1319]) && hasRun(h.notes, [988, 1319]) && hasRun(h.notes, [440, 330]) && hasRun(h.notes, [330, 233]); h = await hears(at1, [1500, 880, 660, 990, 784, 1047, 1319, 988, 440, 330, 233, 523], four);
  check('TRY THE SOUNDS: answered, alert, low and wrong are four different tunes', four(h), JSON.stringify(h.notes));
  mark(); await tap(240, 334); check('SILENT', await said(/^VOLUME 0/)); await pic('s3-silent'); await tap(240, 334); check('and back to what it was', await said(/^VOLUME 6/));
  // microphone
  mark(); await sleep(1500); const at2 = size(); await tap(240, 530); check('the microphone comes on', await said(/^MIC ON/)); await sleep(400); await pic('s4-mic'); await look('RED, FAST while it listens', 'redFast', 2400);
  check('it stops by itself', await said(/^MIC OFF/, 9000)); const off = lines.slice(from).find(l => /^MIC OFF/.test(l)); check('it heard the note', /^MIC OFF 4000 ms, loudest (2[0-9]|3[0-9])$/.test(off || ''), off);
  check('and plays it back', await said(/^MIC PLAYED/, 12000)); h = await hears(at2, [233, 330, 500, 700, 1000, 1500], h => h.secs[500] > 3.6); check('what it plays back is the note it was given, all four seconds of it', h.secs[500] > 3.6 && h.secs[500] < 4.3, JSON.stringify(h)); await look('the light goes out after', 'off', 2000);
  if (process.env.STOP) throw new Error('stopped');
  mark(); await tap(240, 530); await said(/^MIC ON/); await sleep(500); await press('power'); check('screen off shuts the microphone at once', await said(/^MIC OFF/, 1500)); await sleep(2500); check('and it is not played', !lines.slice(from).some(l => /MIC PLAYED/.test(l))); await look('no light', 'off', 1500);
  await press('power'); await tap(240, 650); await soundPage(); mark(); await tap(240, 530); await said(/^MIC ON/); await press('back'); check('leaving the page shuts it too', await said(/^MIC OFF/, 1500));
  // the light's looks
  await sleep(600); await soundPage(); mark(); await tap(240, 636); check('THE LIGHT opens', await said(/^PAGE 11/));
  for (const [i, l] of [[1, 'green'], [2, 'yellow'], [3, 'red'], [4, 'greenFast'], [5, 'greenSlow'], [6, 'alert'], [7, 'redFast']]) { await tap(240, 66 + (i - 1) * 104 + 40); await sleep(700); if (i === 5) await pic('s5-light'); await look('the light, look ' + i + ': ' + l, l, l === 'greenSlow' ? 6500 : 4000); }
  await sleep(9000); await look('a try ends by itself', 'off', 1500);
  // battery
  mark(); await post('/air', { c: 'b' }); check('battery low is noticed and sounded', await said(/^BATTERY LOW 9/, 8000)); await sleep(500); await look('RED, STEADY: low', 'red'); await press('power'); await look('and with the screen off', 'red'); await press('power'); await pic('s6-low');
  await post('/air', { c: 'p' }); await sleep(6500); await look('no light while charging above 25%', 'off', 2500); await pic('s7-charging'); await post('/air', { c: 'q' }); await sleep(6500); await look('GREEN, STEADY: full', 'green', 2500); await pic('s7-full'); await post('/air', { c: 'n' }); await sleep(6500); await look('off again on battery', 'off', 1500);
  // Odin and the alerts, over the WiFi
  await tap(240, 650); await sleep(300); await shade(); await tap(350, 290); for (let i = 0; i < 80 && row() < 0; i++) await sleep(250); await sleep(4000);
  mark(); await tap(240, row()); await said(/^PAGE 9/); await type('starnet123'); await tap(420, 767); check('joined', await said(/^WIFI 5 /, 25000)); await said(/^LINK up/, 10000); await sleep(1500);
  await press('search'); await type('hello'); mark(); const at3 = size(); await tap(420, 767); check('the message goes', await said(/^SOUND SENT/, 8000)); await press('start'); await look('GREEN, FAST while Odin thinks', 'greenFast', 1800);
  check('his answer is noticed away from his page', await said(/^REPLY 1/, 12000)); h = await hears(at3, [660, 990, 784, 1047, 1319, 1500], h => hasRun(h.notes, [784, 1047, 1319])); check('and heard', hasRun(h.notes, [784, 1047, 1319]), JSON.stringify(h.notes)); await look('GREEN, SLOW: Odin answered', 'greenSlow', 6500); await pic('s8-answered'); await press('search'); await sleep(500); await look('reading it puts the light out', 'off', 1500);
  await tap(240, 750); await type('again'); await tap(420, 767); await sleep(800); mark(); await press('power'); check('with the screen off his answer still comes', await said(/^REPLY 1/, 20000)); await look('GREEN, SLOW, screen off', 'greenSlow', 6500); await press('power'); await pic('s9-lock'); await press('search'); await sleep(400); await look('and SEARCH puts it out', 'off', 1500);
  mark(); await press('start'); await post('/alert', { text: 'Penny: 1 new mail needs you soon. A made up alert, long enough to need more than one line.' }); check('an alert is noticed', await said(/^ALERT 101/, 12000) && await said(/^SOUND ALERT/, 500)); await look('an alert: YELLOW/GREEN', 'alert', 5000); await pic('s10-alert');
  await swipe(1); await sleep(700); await pic('s11-alerts'); await look('looking at it puts the light out', 'off', 1500); await press('start');
  mark(); await press('power'); await sleep(1500); await post('/alert', { text: 'A second made up alert' }); check('screen off: noticed within a minute or so', await said(/^ALERT 102/, 80000)); await look('an alert, screen off', 'alert', 5000);
  mark(); await press('power'); await sleep(300); await pic('s12-lock-alert'); await tap(240, 650); await post('/key', { k: 'power', down: true }); await sleep(2300); await post('/key', { k: 'power', down: false }); await said(/^PAGE 7/); await tap(240, 410); await said(/^READY/, 30000);
  check('restarted, the one he has not looked at is still new', await said(/^ALERT 102/, 60000)); check('and the one he has is not', !lines.slice(from).some(l => /ALERT 101/.test(l))); check('its volume was kept', fs.readFileSync(settings).readInt32LE(512 + 12) === 6, fs.readFileSync(settings).readInt32LE(512 + 12));
  await tap(240, 650); await swipe(1); await sleep(800); await press('start'); await soundPage(); mark(); await tap(240, 730); check('ALERTS WHILE OFF: NO', await said(/^OFFCHECK 0/)); await pic('s13-no'); await press('power'); await sleep(8000); const q0 = (await get('/state')).standAsks; mark(); await post('/alert', { text: 'A third' }); await sleep(70000);
  const q1 = (await get('/state')).standAsks; check('then nothing is asked with the screen off', q1 === q0 && !lines.slice(from).some(l => /^ALERT/.test(l)), q0 + ' then ' + q1);
  await press('power'); check('and it is told on waking', await said(/^ALERT 103/, 8000));
  check('the sound never broke', !lines.some(l => /^SOUND (lost|no speaker)/.test(l)), lines.filter(l => /^SOUND (lost|no)/.test(l)).join(' | '));
} catch (e) { bad++; console.log('FAIL  ' + e.stack); } finally { if (bad) console.log(lines.slice(-50).join('\n')); p.kill(); await sleep(800); for (const f of [MICF, OUTF, settings]) try { fs.rmSync(f, { force: true }); } catch { /* still held: the next run clears it */ } }
console.log(pass + ' passed, ' + bad + ' failed'); process.exit(bad ? 1 : 0);
