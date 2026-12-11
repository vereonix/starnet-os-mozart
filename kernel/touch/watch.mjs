// The touch driver watched on the phone over the cable (9 Dec 2026), while Vereonix uses it: the driver's counts
// (/sys/bus/i2c/devices/0-0067/state), the interrupt's own count from /proc/interrupts, every new kernel line about
// touch or the I2C bus, and Starnet OS's own new lines (PAGE, HP, SHADE, BUZZ: what a touch did on the screen).
// Vereonix, 9 Dec: "touch screen isi not working, work with other session takeover to ofix if you need to".
//   node kernel/touch/watch.mjs [seconds, default 90] [--every <s>, default 0.5] [--raw] [phone.mjs's --com/--wifi]
// --raw: the chip's first three registers too (host mode, mode, finger count) by i2cx, each time they change: what the
// chip itself says, beside what the driver made of it. Read only but for that i2cx, which writes only the register
// number, as the driver's own reads do.
// One connection for the whole watch (the first version started phone.mjs for each look, about 10 s a round, so a tap
// could come and go between two). One cable user at a time: agree it with the other sessions.
// Node core only. Exit 0 when it ran to the end, 2 when the phone did not answer at all.
import { open } from '../../cable/phone.mjs';

const args = process.argv.slice(2);
const take = n => { const i = args.indexOf('--' + n); if (i < 0) return null; const v = args[i + 1]; args.splice(i, 2); return v; };
const flag = n => { const i = args.indexOf('--' + n); if (i < 0) return false; args.splice(i, 1); return true; };
const every = Number(take('every') || 0.5) * 1000;
const raw = flag('raw');
const secs = Number(args.find(a => /^\d+$/.test(a)) || 90);
const stamp = () => { const d = new Date(); return d.toTimeString().slice(0, 8) + '.' + String(Math.floor(d.getMilliseconds() / 100)); };
const say = (what, l) => console.log(`${stamp()}  ${what.padEnd(6)} ${l}`);
const sleep = ms => new Promise(ok => setTimeout(ok, ms));
const WANT = /touch:|0-0067|i2c-qsd8250|bus error|not-busy|gsensor|tilt sensor|motor/i;

let c = null, answered = false;
async function ask(line) {
  for (let tries = 0; tries < 2; tries++) {
    try {
      if (!c || c.closed) { c = await open({}, { wait: 20 }); say('CABLE', 'on ' + c.where); }
      const r = await c.cmd(line, { ms: 15000 });
      answered = true;
      return r.ok ? r.rows : null;
    } catch (e) { say('CABLE', e.message); if (c) c.close(); c = null; }
  }
  return null;
}

const seen = new Set();
let lastState = '', lastIrq = '', lastRaw = '', osPrev = null, n = 0;
const end = Date.now() + secs * 1000;
console.log(`watching touch for ${secs} s, every ${every / 1000} s${raw ? ', the chip\'s registers too' : ''}. Use the screen now.`);
while (Date.now() < end) {
  const t0 = Date.now();
  const st = await ask('cat /sys/bus/i2c/devices/0-0067/state');
  if (st) { const s = st.join(' ').trim(); if (s !== lastState) { say('STATE', s); lastState = s; } }
  if (raw) {
    const r = await ask('i2cx 0 0x67 0x00 r3');
    if (r) { const s = r.join(' ').trim(); if (s !== lastRaw) { say('CHIP', s); lastRaw = s; } }
  }
  if (n++ % Math.max(1, Math.round(3000 / every)) === 0) {
    const irq = await ask('cat /proc/interrupts');
    if (irq) { const l = (irq.find(x => /cy8c/.test(x)) || 'no cy8c-touch line').trim().replace(/\s+/g, ' '); if (l !== lastIrq) { say('IRQ', l); lastIrq = l; } }
    const lg = await ask('log 300');
    if (lg) for (const l of lg) { const k = l.trim(); if (!WANT.test(k) || seen.has(k)) continue; seen.add(k); say('KERNEL', k); }
    const os = await ask('oslog');
    if (os) {
      const lines = os.map(l => l.trim()).filter(Boolean);
      if (osPrev) {
        // the new lines are those after where the last three of the previous read are found again
        const tail = osPrev.slice(-3).join('\n');
        let from = 0;
        for (let i = lines.length - 3; i >= 0; i--) if (lines.slice(i, i + 3).join('\n') === tail) { from = i + 3; break; }
        for (const l of lines.slice(from)) say('OS', l);
      }
      osPrev = lines;
    }
  }
  const wait = every - (Date.now() - t0);
  if (wait > 0) await sleep(wait);
}
if (c) c.close();
console.log(answered ? `done. Last state: ${lastState}` : 'THE PHONE DID NOT ANSWER: is it on the cable, and is another session holding the port?');
process.exit(answered ? 0 : 2);
