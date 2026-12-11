// The Mozart's light shown one look at a time over the cable (10 Dec 2026), so Vereonix's eyes can say what each one is.
// Vereonix, 10 Dec: "get the phones led indictor working". The command is the one Windows uses, read from the phone's own
// ROM (AllLedMgr.dll): MicroP (I2C bus 0, 0x66) command 0x53, then 3, green look, its off timer (2 bytes), amber look,
// its off timer (2 bytes). A timer of ffff stays until told otherwise. It changes the light and nothing else.
//   node kernel/lightlooks.mjs                 the seven looks in turn, 8 s each, then off
//   node kernel/lightlooks.mjs <green> <amber> one look, left on (0 0 turns it off)
// phone.mjs's --com or --wifi work too. One cable user at a time: agree it with the other sessions.
// Node core only. Exit 0 sent, 1 the chip refused, 2 the phone did not answer.
import { open } from '../cable/phone.mjs';

const args = process.argv.slice(2);
const take = n => { const i = args.indexOf('--' + n); if (i < 0) return null; const v = args[i + 1]; args.splice(i, 2); return v; };
const com = take('com'), wifi = take('wifi'), secs = Number(take('secs') || 8);
const where = { ...(com ? { com } : {}), ...(wifi ? { wifi } : {}) };
const sleep = ms => new Promise(ok => setTimeout(ok, ms));
// the looks Windows itself sends: green 1, 2, 3 and amber 1, 2, 4, 5
const LOOKS = [[1, 0], [2, 0], [3, 0], [0, 1], [0, 2], [0, 4], [0, 5]];

let c;
try { c = await open(where, { wait: 20 }); }
catch (e) { console.log('THE PHONE DID NOT ANSWER: ' + e.message); process.exit(2); }

async function look(g, a) {
  const t = v => (v ? '0xff 0xff' : '0 0');
  const r = await c.cmd(`i2cx 0 0x66 0x53 3 ${g} ${t(g)} ${a} ${t(a)}`, { ms: 15000 });
  if (!r.ok) console.log(`THE CHIP REFUSED green ${g} amber ${a}: ${r.said || r.rows.join(' ')}`);
  return r.ok;
}

let ok = true;
if (args.length === 2) {
  ok = await look(Number(args[0]), Number(args[1]));
  if (ok) console.log(`sent: green ${args[0]}, amber ${args[1]}`);
} else {
  console.log(`WATCH THE LIGHT: ${LOOKS.length} looks, ${secs} seconds each, 3 seconds dark between.`);
  for (let i = 0; i < LOOKS.length && ok; i++) {
    const [g, a] = LOOKS[i];
    ok = await look(g, a);
    if (!ok) break;
    console.log(`NUMBER ${i + 1}  (${g ? 'green ' + g : 'amber ' + a})`);
    await sleep(secs * 1000);
    ok = await look(0, 0);
    await sleep(3000);
  }
  if (ok) console.log('done, the light is off');
}
c.close();
process.exit(ok ? 0 : 1);
