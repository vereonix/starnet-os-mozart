// Starnet OS's WiFi tested (1 Dec 2026): a pretend radio, a real access point program (hostapd), the
// stand-in station reachable only over that WiFi. Its own sandbox on 8971. Exit 0 all passed.
//   node sandbox/wifi-test.mjs [folder for pictures]
import fs from 'node:fs';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { OUT } from './build.mjs';
const here = path.dirname(fileURLToPath(import.meta.url)), PORT = 8971, U = 'http://localhost:' + PORT, pics = process.argv[2];
const sleep = t => new Promise(r => setTimeout(r, t));
const post = (p, o) => fetch(U + p, { method: 'POST', headers: { origin: U }, body: JSON.stringify(o) }).then(r => r.json());
const state = () => fetch(U + '/state').then(r => r.json());
let pass = 0, bad = 0;
const check = (n, ok, extra) => { ok ? pass++ : bad++; console.log((ok ? 'ok    ' : 'FAIL  ') + n + (ok || !extra ? '' : '  ' + extra)); return ok; };
const pic = async n => { const b = Buffer.from(await (await fetch(U + '/screen.png?' + Math.random())).arrayBuffer()); const w = b.readUInt32BE(16), h = b.readUInt32BE(20); if (w !== 480 || h !== 800) check('the screen is lit at ' + n, false, w + ' x ' + h); if (pics) fs.writeFileSync(path.join(pics, n + '.png'), b); };
const press = async (k, hold = 60) => { await post('/key', { k, down: true }); await sleep(hold); await post('/key', { k, down: false }); await sleep(250); };
const tap = async (x, y) => { await post('/touch', { x, y, down: true }); await sleep(40); await post('/touch', { x, y, down: false }); await sleep(90); };
const shade = async () => { await post('/touch', { x: 240, y: 20, down: true }); for (let i = 1; i <= 6; i++) { await post('/touch', { x: 240, y: 20 + i * 50 }); await sleep(30); } await post('/touch', { x: 240, y: 320, down: false }); await sleep(350); };
const swipe = async dir => { const a = dir > 0 ? 400 : 80, b = dir > 0 ? 80 : 400; await post('/touch', { x: a, y: 500, down: true }); for (let i = 1; i <= 6; i++) { await post('/touch', { x: a + (b - a) * i / 6, y: 500 }); await sleep(30); } await post('/touch', { x: b, y: 500, down: false }); await sleep(350); };
const wifiPage = async () => { await shade(); await tap(350, 290); };
const ROW = ['qwertyuiop', 'asdfghjkl', 'zxcvbnm'];
const type = async t => { let sym = false; for (const c of t) { const d = '1234567890'.indexOf(c); if ((d >= 0) !== sym) { await tap(36, 767); sym = d >= 0; } if (d >= 0) { await tap(d * 48 + 24, 569); continue; } for (let r = 0; r < 3; r++) { const i = ROW[r].indexOf(c); if (i >= 0) await tap([0, 24, 72][r] + i * 48 + 24, 536 + r * 66 + 33); } } if (sym) await tap(36, 767); };
let lines = [], from = 0;
// Waits for a line the phone says after the last mark.
const said = async (re, ms = 15000) => { const t = Date.now(); while (Date.now() - t < ms) { if (lines.slice(from).some(l => re.test(l))) return true; await sleep(150); } return false; };
const mark = () => { from = lines.length; };
const place = ssid => { const l = lines.filter(x => /^NET /.test(x)).map(x => x.match(/^NET (\d+) (\d) (.*)$/)); for (let i = l.length - 1; i >= 0; i--) if (l[i] && l[i][3] === ssid) return 196 + Number(l[i][1]) * 88 + 40; return -1; };
fs.rmSync(path.join(OUT, 'settings-' + PORT + '.img'), { force: true });
const p = spawn('node', [path.join(here, 'sandbox.mjs'), '--wifi', '--quiet', ...(process.env.NO_BUILD ? ['--no-build'] : [])], { env: { ...process.env, SANDBOX_PORT: String(PORT) } });
const T0 = Date.now(); let rest = ''; p.stdout.on('data', d => { rest += d; const a = rest.split(/\r?\n/); rest = a.pop(); for (const l of a) { lines.push(l.replace(/^ {2}phone: /, '')); if (process.env.TIMES) console.log((Date.now() - T0) / 1000 + ' ' + l); } });
try {
  check('it boots with a radio', await said(/^READY/, 200000)); check('it looks for networks by itself', await said(/^NET \d/, 30000)); await sleep(1500);
  await tap(240, 650); await wifiPage(); check('WIFI on the bar opens', await said(/^PAGE 8/)); for (let i = 0; i < 80 && !['Starnet Test', 'Open Cafe', 'New Router'].every(s => place(s) > 0); i++) await sleep(250); await pic('w1-networks');
  check('it finds all three', ['Starnet Test', 'Open Cafe', 'New Router'].every(s => place(s) > 0)); check('the station cannot be reached yet', (await state()).standAsks === 0);
  mark(); await tap(240, place('New Router')); await sleep(600); check('a WPA3 only network is not offered', !lines.slice(from).some(l => /^(PAGE|WIFI 3)/.test(l)));
  mark(); await tap(240, place('Starnet Test')); check('a locked one asks its password', await said(/^PAGE 9/)); await type('wrong999x'); await pic('w2-password'); await tap(420, 767);
  check('a wrong password is said to be wrong', await said(/^WIFI 6 /, 25000)); await sleep(500); await pic('w3-wrong');
  mark(); await tap(240, place('Starnet Test')); await said(/^PAGE 9/); await type('starnet123'); await pic('w4-right'); await tap(420, 767);
  check('the right one joins and gets an address', await said(/^WIFI 5 192\.168\.77\.50/, 25000)); await sleep(4000); check('the station answers over WiFi', (await state()).standAsks > 0); await pic('w5-joined');
  await press('start'); await sleep(700); await pic('w6-home'); await press('search'); await sleep(400); await type('over wifi'); await tap(420, 767); await sleep(8500); await pic('w7-odin');
  mark(); check('the network changes its key and the link holds', await said(/^WIFI shared key changed/, 35000)); const a0 = (await state()).standAsks; await sleep(9000); check('still talking after it', (await state()).standAsks > a0);
  mark(); await post('/air', { c: 'd' }); check('the access point gone is noticed', await said(/^WIFI 7 /, 30000)); await press('start'); await sleep(500); await pic('w8-lost');
  mark(); await post('/air', { c: 'u' }); check('it joins again by itself', await said(/^WIFI 5 /, 60000)); const a1 = (await state()).standAsks; await sleep(9000); check('and the station answers', (await state()).standAsks > a1);
  mark(); await post('/key', { k: 'power', down: true }); await sleep(2300); await post('/key', { k: 'power', down: false }); await said(/^PAGE 7/); await tap(240, 410);
  check('restarted, it remembers and joins untouched', await said(/^STARNET OS starting/, 20000) && await said(/^WIFI 5 /, 30000)); await pic('w9-restarted');
  mark(); await tap(240, 650); await wifiPage(); await sleep(3500); await tap(350, 745); check('FORGET leaves it', await said(/^WIFI 1 /)); await sleep(9000); const a2 = (await state()).standAsks; await sleep(7000); check('and nothing reaches the station', (await state()).standAsks === a2);
  mark(); from = lines.length; await tap(120, 745); await said(/^NET /); await sleep(1500); await tap(240, place('Open Cafe')); check('an open network joins with no password', await said(/^WIFI 4 /, 15000)); check('one that gives no address is said so', await said(/^WIFI 7 It gave no address/, 25000)); await sleep(300); await pic('w10-no-address');
  mark(); await tap(350, 745); await said(/^WIFI 1 /); await press('power'); mark(); await sleep(12000); check('screen off: the radio is left alone', !lines.slice(from).some(l => /^(WIFI|NET)/.test(l)));
} catch (e) { bad++; console.log('FAIL  ' + e.stack); } finally { if (bad) { console.log(lines.slice(-60).join('\n')); try { console.log((await post('/air', { c: 'l' })).text); } catch { /* gone */ } } p.kill(); }
console.log(pass + ' passed, ' + bad + ' failed'); process.exit(bad ? 1 : 0);
