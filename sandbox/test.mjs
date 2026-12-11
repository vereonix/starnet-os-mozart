// Starnet OS tested through the sandbox (1 Dec 2026), by its keys and touch alone. Starts its own
// sandbox on 8981 with the stand-in station; nothing real is asked. Exit 0 all passed.
//   node sandbox/test.mjs [folder for pictures]
import fs from 'node:fs';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
const here = path.dirname(fileURLToPath(import.meta.url)), PORT = 8981, U = 'http://localhost:' + PORT, pics = process.argv[2];
const sleep = t => new Promise(r => setTimeout(r, t));
const post = (p, o) => fetch(U + p, { method: 'POST', headers: { origin: U }, body: JSON.stringify(o) }).then(r => r.json());
const state = () => fetch(U + '/state').then(r => r.json());
let pass = 0, bad = 0;
const check = (n, ok, extra) => { ok ? pass++ : bad++; console.log((ok ? 'ok    ' : 'FAIL  ') + n + (ok || !extra ? '' : '  ' + extra)); };
const pic = async n => { const b = Buffer.from(await (await fetch(U + '/screen.png?' + Math.random())).arrayBuffer()); const w = b.readUInt32BE(16), h = b.readUInt32BE(20); if (w !== 480 || h !== 800) check('the screen is lit at ' + n, false, w + ' x ' + h); if (pics) fs.writeFileSync(path.join(pics, n + '.png'), b); return b; };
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
try {
  let on = false; for (let i = 0; i < 400 && !on; i++) { await sleep(500); on = await state().then(s => s.log.some(l => l.startsWith('READY'))).catch(() => false); }
  check('it boots', on); if (!on) throw new Error('no boot');
  check('no tilt sensor here, and the screen starts as it came', await said('TILT none') && await said('SCREENTURN auto=1 upright=0'));
  await sleep(1500); await pic('1-lock');
  await tap(240, 650); check('touch opens it', await said('PAGE 1')); await sleep(700); await pic('2-home');
  await shade(); check('pulling down from the top opens the bar', await said('SHADE 1')); await pic('2b-shade');
  await tap(350, 570); check('no tilt sensor: UPRIGHT on the bar turns the screen upside down at once', await said('TURN UPSIDE DOWN, no tilt sensor')); await sleep(300); await pic('2b2-upside-down');
  await tap(129, 285); check('touched where UPRIGHT now is, it turns back', await said('TURN AS IT CAME, no tilt sensor')); await tap(350, 380); check('BUTTONS on the bar opens what each button does', await said('PAGE 12')); await sleep(300); await pic('2c-keymap'); await tap(120, 100); check('TEST THEM opens the test page', await said('PAGE 5'));
  for (const [k, n] of [['volup', 'VOLUME UP'], ['voldown', 'VOLUME DOWN'], ['half', 'CAMERA HALF'], ['camera', 'CAMERA FULL'], ['back', 'BACK'], ['start', 'START'], ['search', 'SEARCH'], ['power', 'POWER / LOCK']]) {
    await press(k); check(n + ' is read, down and up', await said('KEY ' + n + ' down') && await said('KEY ' + n + ' up')); }
  check('the three touch keys buzz', (await state()).buzzes >= 3); await pic('3-buttons');
  await tap(240, 96); check('DONE leaves the test page', await onPage(12)); await press('start'); check('START from there goes home', await onPage(1));
  await press('camera'); check('CAMERA opens the computers', await said('PAGE 3')); await pic('4-computers');
  await press('back'); check('BACK goes back', await onPage(1));
  await tap(350, 690); check('the JOBS widget opens jobs', await said('PAGE 4')); await pic('5-jobs');
  await press('start'); check('START goes home', await onPage(1));
  await press('volup'); await pic('6-volume');
  await tap(240, 290); check('the GENERATOR widget opens its full page', await said('VIEW gen') && await said('PAGE 13')); await sleep(2500); const g1 = await pic('6b-generator'); await drag(240, 600, 200); const g2 = await pic('6c-generator-down'); check('and it scrolls', !g1.equals(g2));
  await press('back'); await tap(240, 430); check('the SAGA widget opens the sagas', await said('VIEW saga')); await sleep(2500); await pic('6d-saga'); await press('start');
  await swipe(1); check('a swipe goes sideways to TASKS', await said('HP 1')); await sleep(300); await pic('6e-tasks'); await swipe(1); check('then STATION', await said('HP 2')); const anim = (await (await fetch(U + '/state?lines=500')).json()).log.filter(l => l.startsWith('ANIM ')); check('a slide says how its frames ran', anim.some(l => l.startsWith('ANIM PAGE'))); console.log(anim.join('\n')); await sleep(300); await pic('6f-station');
  await tap(240, 220); check('a wing opens', await said('VIEW wing:generator')); await sleep(2500); await pic('6g-wing'); await press('back');
  await tap(240, 315); check('a crew member opens, under their wing', await said('VIEW crew:scotty')); await sleep(2500); await pic('6i-crew-member'); await press('back');
  await swipe(1); check('and round to COMMAND again', await said('HP 0')); await swipe(-1); check('the other way goes to STATION', await said('HP 2', 2)); await press('start'); check('START comes home', await said('HP 0', 2));
  await tap(400, 76); check('a touch on a tab opens it', await said('HP 2', 3)); await sleep(400); await tap(80, 76); check('and the COMMAND tab back', await said('HP 0', 3)); await sleep(400);
  await press('search'); check('SEARCH opens Odin', await said('PAGE 2')); await pic('7-odin');
  await type('hello odin'); await pic('8-typed'); await tap(420, 262); await sleep(1200); await pic('9-sent');
  await sleep(7500); const long = await pic('10-answer');
  for (let i = 0; i < 2; i++) { await tap(240, 82); await sleep(200); await type('again and again'); await tap(420, 262); await sleep(7500); }
  const a = await pic('11-full'); await drag(240, 200, 600); const b = await pic('12-scrolled'); check('the conversation scrolls', !a.equals(b) && !long.equals(a));
  await post('/standdown', { down: true }); await tap(240, 82); await type('lost'); await tap(420, 262); await sleep(3500); await pic('13-station-down'); check('a message that fails is kept', await said('KEPT lost'));
  await press('start'); await sleep(4000); await pic('14-home-not-linked'); await post('/standdown', { down: false }); await sleep(7500); await pic('15-home-linked');
  await shade(); await tap(120, 470); check('ABOUT on the bar opens this phone', await said('PAGE 6')); await sleep(600); await pic('16-this-phone');
  const offs = (await state()).log.filter(l => l === 'SCREEN OFF').length; await press('power'); check('POWER turns the screen off', await said('SCREEN OFF', offs + 1)); await pic('17-off');
  await sleep(6500); const q0 = (await state()).standAsks; await sleep(9000); const q1 = (await state()).standAsks; check('screen off: the station is not asked at all', q1 === q0, q0 + ' then ' + q1);
  const odins = (await state()).log.filter(l => l === 'PAGE 2').length; await press('search'); await sleep(400); check('screen off: the touch keys are dead', (await state()).log.filter(l => l === 'PAGE 2').length === odins);
  await press('power'); check('POWER wakes it', await said('SCREEN ON')); await press('search'); check('SEARCH opens Odin straight from the lock screen', await said('PAGE 2', odins + 1));
  await press('back'); await press('back'); await post('/key', { k: 'power', down: true }); await sleep(2300); await post('/key', { k: 'power', down: false }); check('holding POWER offers switch off', await said('PAGE 7')); await pic('18-power');
  await tap(240, 430); await sleep(3000); check('SWITCH OFF switches it off', !(await state()).on);
} catch (e) { bad++; console.log('FAIL  ' + e.message); } finally { p.kill(); }
console.log(pass + ' passed, ' + bad + ' failed'); process.exit(bad ? 1 : 0);
