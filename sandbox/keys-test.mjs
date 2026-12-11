// Starnet OS's buttons and motor tested (2 Dec 2026, Vereonix: "don't hard code any buttons to do anything, have the camera
// button do the locking was an example", and "fix buzz"). Its own sandbox on 8941, with the pretend air, whose stand-in
// motor (air.c) says each rumble it is told to play. Jobs are given by touch on the BUTTONS page, as Vereonix would; the
// camera's two levels, the rule that something must wake it, a restart, and AS THEY CAME. Exit 0 all passed.
//   node sandbox/keys-test.mjs [folder for pictures]
import fs from 'node:fs';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { OUT } from './build.mjs';
const here = path.dirname(fileURLToPath(import.meta.url)), PORT = 8941, U = 'http://localhost:' + PORT, pics = process.argv[2];
const sleep = t => new Promise(r => setTimeout(r, t));
const post = (p, o) => fetch(U + p, { method: 'POST', headers: { origin: U }, body: JSON.stringify(o) }).then(r => r.json());
let pass = 0, bad = 0, lines = [], from = 0;
const check = (n, ok, extra) => { ok ? pass++ : bad++; console.log((ok ? 'ok    ' : 'FAIL  ') + n + (ok || !extra ? '' : '  ' + extra)); return ok; };
const pic = async n => { const b = Buffer.from(await (await fetch(U + '/screen.png?' + Math.random())).arrayBuffer()); if (b.readUInt32BE(16) !== 480 || b.readUInt32BE(20) !== 800) check('the screen is lit at ' + n, false); if (pics) fs.writeFileSync(path.join(pics, n + '.png'), b); };
const key = (k, down) => post('/key', { k, down });
const press = async (k, hold = 60) => { await key(k, true); await sleep(hold); await key(k, false); await sleep(300); };
const tap = async (x, y) => { await post('/touch', { x, y, down: true }); await sleep(40); await post('/touch', { x, y, down: false }); await sleep(250); };
const shade = async () => { await post('/touch', { x: 240, y: 20, down: true }); for (let i = 1; i <= 6; i++) { await post('/touch', { x: 240, y: 20 + i * 50 }); await sleep(30); } await post('/touch', { x: 240, y: 320, down: false }); await sleep(350); };
const said = async (re, ms = 8000) => { const t = Date.now(); while (Date.now() - t < ms) { if (lines.slice(from).some(l => re.test(l))) return true; await sleep(100); } return false; };
const quiet = (re, ms) => sleep(ms).then(() => !lines.slice(from).some(l => re.test(l)));
const mark = () => { from = lines.length; };
// Where things are on the screen: the BUTTONS page's rows (a key a row, PRESSED on the left, HELD on the right) and the list of jobs.
const ROW = k => 150 + k * 112 + 70, PRESSED = 120, HELD = 360, JOB = a => 94 + a * 54 + 25;
const K = { POWER: 2, HALF: 3, FULL: 4 }, A = { NOTHING: 0, SCREEN: 1, COMPUTERS: 8, JOBS: 9 };
const buttons = async () => { await shade(); mark(); await tap(350, 380); return said(/^PAGE 12$/); };
const give = async (k, held, a) => { mark(); await tap(held ? HELD : PRESSED, ROW(k)); await said(/^PAGE 14$/); await tap(240, JOB(a)); };
// It starts from settings an older Starnet OS saved, if Vereonix's sandbox phone has any: they must still read, keys as they came.
const settings = path.join(OUT, 'settings-' + PORT + '.img'), toms = path.join(OUT, 'settings-8961.img');
let old = false; fs.rmSync(settings, { force: true }); try { fs.copyFileSync(toms, settings); old = true; } catch { /* a fresh one */ }
const p = spawn('node', [path.join(here, 'sandbox.mjs'), '--wifi', '--quiet', ...(process.env.NO_BUILD ? ['--no-build'] : [])], { env: { ...process.env, SANDBOX_PORT: String(PORT) } });
let rest = ''; p.stdout.on('data', d => { rest += d; const a = rest.split(/\r?\n/); rest = a.pop(); for (const l of a) lines.push(l.replace(/^ {2}phone: /, '')); });
const AS_CAME = 'KEYMAP p=5,6,1,0,8,3,2,4 h=0,0,12,0,0,0,0,0';
try {
  check('it boots', await said(/^READY/, 200000)); await sleep(1500);
  check('it finds the motor', lines.includes('MOTOR yes'), lines.find(l => /^MOTOR/.test(l)));
  check('the buttons start as they came' + (old ? ', from settings an older Starnet OS saved' : ''), lines.includes(AS_CAME), lines.find(l => /^KEYMAP/.test(l)));
  // the motor
  await tap(240, 650); mark(); await press('start'); check('a touch key buzzes the motor, 40 ms', await said(/^AIR MOTOR 40 ms$/));
  check('BUTTONS on the bar opens what each button does', await buttons()); check('and a touch on the screen buzzes it too', await said(/^AIR MOTOR 40 ms$/)); await sleep(300); await pic('k1-buttons');
  // the camera as the lock
  mark(); await tap(PRESSED, ROW(K.FULL)); check('a job opens the list of jobs', await said(/^PAGE 14$/)); await sleep(300); await pic('k2-jobs');
  await tap(240, JOB(A.SCREEN)); check('CAMERA FULL is given the screen', await said(/^KEYMAP CAMERA FULL press SCREEN OFF AND ON$/) && await said(/^PAGE 12$/)); await sleep(300); await pic('k3-given');
  await press('start'); mark(); await press('camera'); check('CAMERA now turns the screen off', await said(/^SCREEN OFF$/)); mark(); await press('camera'); check('and on again', await said(/^SCREEN ON$/));
  // the two levels
  await tap(240, 650); await buttons(); await give(K.HALF, 0, A.JOBS); check('CAMERA HALF is given the jobs', await said(/^KEYMAP CAMERA HALF press JOBS$/));
  await press('start'); mark(); await press('half'); check('a half press does its own job', await said(/^PAGE 4$/)); await press('start');
  mark(); await key('half', true); await sleep(120); await key('camera', true); await sleep(120); await key('camera', false); await sleep(80); await key('half', false);
  check('a full press goes through the half and does only the full job', await said(/^SCREEN OFF$/) && await quiet(/^PAGE 4$/, 1200)); mark(); await press('camera'); await said(/^SCREEN ON$/);
  // something must wake it
  await tap(240, 650); await buttons(); await give(K.POWER, 0, A.NOTHING); check('POWER pressed can be given nothing', await said(/^KEYMAP POWER \/ LOCK press NOTHING$/));
  await give(K.POWER, 1, A.NOTHING); check('and POWER held too, while CAMERA still wakes it', await said(/^KEYMAP POWER \/ LOCK hold NOTHING$/));
  await give(K.FULL, 0, A.COMPUTERS); check('taking the last way to wake it is refused', await said(/^KEYMAP refused$/)); await sleep(300); await pic('k4-refused');
  check('and it is not taken', await quiet(/^KEYMAP CAMERA FULL/, 300)); await press('back');
  // kept over a restart
  await shade(); mark(); await tap(350, 470); await said(/^PAGE 7$/); mark(); await tap(240, 285);
  check('restarted, the buttons keep their jobs', await said(/^STARNET OS starting/, 30000) && await said(/^KEYMAP p=5,6,0,9,1,3,2,4 h=0,0,0,0,0,0,0,0$/, 5000), lines.slice(from).find(l => /^KEYMAP/.test(l)));
  await said(/^READY/, 60000); await sleep(1500);
  mark(); await press('power'); check('POWER, given nothing, does nothing', await quiet(/^SCREEN /, 1500));
  mark(); await key('power', true); await sleep(2000); await key('power', false); check('held, nothing either', await quiet(/^(SCREEN |PAGE 7)/, 1200));
  mark(); await press('camera'); check('CAMERA turns it off after the restart', await said(/^SCREEN OFF$/)); mark(); await press('camera'); check('and on', await said(/^SCREEN ON$/));
  // the touch keys with the screen off
  mark(); await press('camera'); await said(/^SCREEN OFF$/); mark(); await press('search'); check('screen off: the touch keys stay still, no buzz and no job', await quiet(/^(AIR MOTOR|BUZZ|PAGE|SCREEN)/, 1200)); mark(); await press('camera'); await said(/^SCREEN ON$/);
  // as they came
  await tap(240, 650); await buttons(); mark(); await tap(360, 100); check('AS THEY CAME puts them back', await said(/^KEYMAP as they came$/)); await sleep(300); await pic('k5-as-they-came');
  await press('start'); mark(); await press('power'); check('POWER turns the screen off again', await said(/^SCREEN OFF$/)); mark(); await press('power'); check('and on', await said(/^SCREEN ON$/));
  await tap(240, 650); mark(); await press('camera'); check('and CAMERA opens the computers again', await said(/^PAGE 3$/));
} catch (e) { bad++; console.log('FAIL  ' + e.stack); } finally { if (bad) console.log(lines.slice(-50).join('\n')); p.kill(); }
console.log(pass + ' passed, ' + bad + ' failed'); process.exit(bad ? 1 : 0);
