// Starnet OS sideways tested (9 Dec 2026, Vereonix: "For landscape the ui controls should be on whichever side the face buttons are and still
// 1/3 of the screen"). Its own sandbox on 8921 with the pretend air, whose stand-in tilt sensor (air.c) is turned on its side from here:
// "1" with the face buttons on the right, "3" on the left. A page sideways is a control band (267 wide, the third) on the face-button side and
// the content in the rest; touch is given in the picture's own terms (800 x 480) and turned to the panel here, as the glass would.
// Exit 0 all passed.   node sandbox/land-test.mjs [folder for pictures]
import fs from 'node:fs';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { OUT } from './build.mjs';
const here = path.dirname(fileURLToPath(import.meta.url)), PORT = 8921, U = 'http://localhost:' + PORT, pics = process.argv[2];
const sleep = t => new Promise(r => setTimeout(r, t));
const post = (p, o) => fetch(U + p, { method: 'POST', headers: { origin: U }, body: JSON.stringify(o) }).then(r => r.json());
let pass = 0, bad = 0, lines = [], from = 0, orient = 0;      // orient: how the screen should be now: 0 as it came, 2 buttons left, 3 buttons right
const check = (n, ok, extra) => { ok ? pass++ : bad++; console.log((ok ? 'ok    ' : 'FAIL  ') + n + (ok ? '' : '  ' + (extra || lines.slice(from).slice(-6).join(' | ')))); return ok; };
const pic = async n => { const b = Buffer.from(await (await fetch(U + '/screen.png?' + Math.random())).arrayBuffer()); if (b.readUInt32BE(16) !== 480 || b.readUInt32BE(20) !== 800) check('the screen is lit at ' + n, false); if (pics) fs.writeFileSync(path.join(pics, n + '.png'), b); return b; };
// the picture's (x, y) to the panel: 2 (buttons left) panel x = y, panel y = 799 - x; 3 (buttons right) panel x = 479 - y, panel y = x
const at = (x, y) => orient === 2 ? { x: y, y: 799 - x } : orient === 3 ? { x: 479 - y, y: x } : { x, y };
const tap = async (x, y) => { await post('/touch', { ...at(x, y), down: true }); await sleep(40); await post('/touch', { ...at(x, y), down: false }); await sleep(250); };
const drag = async (x, y, x2, y2) => { await post('/touch', { ...at(x, y), down: true }); for (let i = 1; i <= 6; i++) { await post('/touch', at(x + (x2 - x) * i / 6, y + (y2 - y) * i / 6)); await sleep(30); } await post('/touch', { ...at(x2, y2), down: false }); await sleep(350); };
const key = (k, down) => post('/key', { k, down });
const press = async (k, hold = 60) => { await key(k, true); await sleep(hold); await key(k, false); await sleep(300); };
const tilt = c => post('/air', { c });
const said = async (re, ms = 8000) => { const t = Date.now(); while (Date.now() - t < ms) { if (lines.slice(from).some(l => re.test(l))) return true; await sleep(100); } return false; };
const quiet = (re, ms) => sleep(ms).then(() => !lines.slice(from).some(l => re.test(l)));
const mark = () => { from = lines.length; };
const BR = 533, BW = 267;      // the band's left edge with the buttons on the right; its width
fs.rmSync(path.join(OUT, 'settings-' + PORT + '.img'), { force: true });
const p = spawn('node', [path.join(here, 'sandbox.mjs'), '--wifi', '--quiet', ...(process.env.NO_BUILD ? ['--no-build'] : [])], { env: { ...process.env, SANDBOX_PORT: String(PORT) } });
let rest = ''; p.stdout.on('data', d => { rest += d; const a = rest.split(/\r?\n/); rest = a.pop(); for (const l of a) lines.push(l.replace(/^ {2}phone: /, '')); });
try {
  check('it boots', await said(/^READY/, 200000)); await sleep(1500);
  mark(); await tilt('1'); check('on its side, face buttons right: the screen turns', await said(/^TURN SIDEWAYS, BUTTONS RIGHT, tilted$/)); orient = 3; await sleep(700); await pic('l1-lock-right');
  mark(); await tap(100, 240); check('a touch in the content opens the lock screen too', await said(/^PAGE 1$/)); await sleep(800); await pic('l2-home-right');
  mark(); await tap(BR + 130, 8 + 118 + 55); check('HOME: NEEDS is a button in the band on the face-button side', await said(/^HP 1$/)); await sleep(500); await pic('l3-needs-right');
  mark(); await tap(BR + 130, 8 + 55); check('and HOME is the first button', await said(/^HP 0$/));
  mark(); await tap(BR - 100, 440); await sleep(300); check('a touch beside the band, in the content, is not the band\'s', await quiet(/^HP /, 600));
  mark(); await press('search'); check('SEARCH opens Odin', await said(/^PAGE 2$/)); await sleep(500); await pic('l4-odin-right');
  mark(); await tap(BR + 1 * 44 + 22, 68 + 62 + 30); await tap(BR + 2 * 44 + 22, 68 + 62 + 30); await sleep(300); await pic('l5-typed-right');
  check('the keyboard is in the band: two keys buzzed', lines.slice(from).filter(l => l === 'BUZZ').length === 2);
  mark(); await tilt('3'); check('turned the other way, buttons left: the screen turns again', await said(/^TURN SIDEWAYS, BUTTONS LEFT, tilted$/)); orient = 2; await sleep(700); await pic('l6-odin-left');
  mark(); await tap(1 * 44 + 22 + 44 * 3, 68 + 30); await sleep(300); check('and the band is now on the left', lines.slice(from).filter(l => l === 'BUZZ').length === 1);
  mark(); await press('back'); await press('back'); await said(/^PAGE 1$/); await sleep(300);
  mark(); await post('/key', { k: 'power', down: true }); await sleep(2300); await post('/key', { k: 'power', down: false }); check('holding POWER offers switch off', await said(/^PAGE 7$/)); await sleep(500); await pic('l7-power-left');
  mark(); await tap(100, 60); check('CANCEL is the top button of the band', await said(/^PAGE 1$/));
  mark(); await drag(500, 20, 500, 320); check('the bar is pulled from the top of the content', await said(/^SHADE 1$/)); await sleep(500); await pic('l8-shade-left');
  mark(); await tap(60, 390); check('in the bar, WIFI is in the band', await said(/^PAGE 8$/)); await sleep(800); await pic('l9-wifi-left');
  for (const [nm, x, y, pg] of [['sound', 367, 90, 10], ['keymap', 667, 90, 12], ['about', 367, 190, 6]]) {
    mark(); await press('start'); await sleep(300); await drag(500, 20, 500, 320); await said(/^SHADE 1$/); mark(); await tap(x, y); check('sideways, the bar opens ' + nm, await said(new RegExp('^PAGE ' + pg + '$'))); await sleep(700); await pic('l11-' + nm + '-left');
    if (nm === 'keymap') { mark(); await tap(100, 60); check('TEST THEM is in the band', await said(/^PAGE 5$/)); await sleep(500); await pic('l12-keys-left'); mark(); await tap(100, 60); check('and DONE', await said(/^PAGE 12$/)); mark(); await tap(500, 125); check('a key row in the content opens its jobs', await said(/^PAGE 14$/)); await sleep(500); await pic('l13-pick-left'); }
  }
  mark(); await press('start'); await sleep(300); mark(); await tap(130, 8 + 118 + 55); check('the last touch sideways in the band: NEEDS', await said(/^HP 1$/));
  mark(); await tilt('0'); check('stood up, it turns back', await said(/^TURN AS IT CAME, tilted$/)); orient = 0; await sleep(500); await pic('l10-home-portrait');
  // 10 Dec, Vereonix on SOS 8.0: "can tap screen options to open them, but cant swipe scroll, or swipe for pages": a last touch in the band
  // sideways had left every touch standing up the band's, so taps went through and swipes did not
  mark(); await drag(400, 500, 100, 500); check('stood up after a touch in the band, a sideways swipe still turns the home page', await said(/^HP 2$/));
  mark(); await drag(240, 20, 240, 320); check('and the bar is still pulled from the top', await said(/^SHADE 1$/));
} catch (e) { bad++; console.log('FAIL  ' + e.message); } finally { p.kill(); }
console.log(pass + ' passed, ' + bad + ' failed'); process.exit(bad ? 1 : 0);
