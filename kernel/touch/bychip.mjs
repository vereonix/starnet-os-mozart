// The touch chip read by hand over the cable, with our driver set aside (9 Dec 2026), to see what the chip itself does
// while Vereonix touches the screen, and which way of sending its handshake keeps the fingers coming. Vereonix, 9 Dec: "touch
// screen isi not working, work with other session takeover to ofix if you need to".
//   node kernel/touch/bychip.mjs [seconds, default 30] [--hs never|lift|second|every] [--every <s>, 0.2]
//        [--keep] [phone.mjs's --com/--wifi]
// What it does: unbinds starnet-cy8c from 0-0067 (the chip stays powered, as it was), then reads the chip's first
// 8 registers by i2cx every 0.2 s and prints each change, decoded (host mode, mode, fingers, the first finger's x,y).
// The handshake (bit 7 of register 0 turned and written back) by --hs:
//   never   none at all: does the chip stop after its first frame with no finger, and does a finger still come?
//   lift    Windows' way: on the first frame with no finger after one with a finger, and once at the start
//   second  our 9 Dec driver's look: on a frame with no finger whenever none was sent for 1 s, finger or not before
//   every   Linux's cyttsp way: after every frame read that changed
// At the end it binds the driver again (the chip switched on and out of its bootloader by the driver's probe) and
// restarts Starnet OS in place (`exec /init`), since it looks for its inputs only at its start; --keep leaves the
// driver unbound and Starnet OS as it is. Nothing is flashed; a restart of the phone undoes all of it anyway.
// One cable user at a time: agree it with the other sessions. Node core only.
import { open } from '../../cable/phone.mjs';

const args = process.argv.slice(2);
const take = n => { const i = args.indexOf('--' + n); if (i < 0) return null; const v = args[i + 1]; args.splice(i, 2); return v; };
const flag = n => { const i = args.indexOf('--' + n); if (i < 0) return false; args.splice(i, 1); return true; };
const hs = take('hs') || 'lift', every = Number(take('every') || 0.2) * 1000, keep = flag('keep');
const secs = Number(args.find(a => /^\d+$/.test(a)) || 30);
if (!['never', 'lift', 'second', 'every'].includes(hs)) { console.error('--hs never|lift|second|every'); process.exit(1); }
const DRV = '/sys/bus/i2c/drivers/starnet-cy8c', DEV = '0-0067';
const t00 = Date.now();
const stamp = () => ((Date.now() - t00) / 1000).toFixed(1).padStart(6) + ' s';
const say = l => console.log(`${stamp()}  ${l}`);
const sleep = ms => new Promise(ok => setTimeout(ok, ms));

let c;
try { c = await open({}, { wait: 20 }); } catch (e) { console.error('NO PHONE: ' + e.message); process.exit(2); }
const cmd = async l => { const r = await c.cmd(l, { ms: 15000 }); return r; };
say(`on ${c.where}; handshake: ${hs}; ${secs} s`);

const before = await cmd('cat /sys/bus/i2c/devices/0-0067/state');
say('the driver before: ' + (before.ok ? before.rows.join(' ') : before.end));
const bound = before.ok;
if (bound) {
  const u = await cmd(`write ${DRV}/unbind ${DEV}`);
  say('unbind: ' + (u.ok ? 'done' : u.end));
  if (!u.ok) { c.close(); process.exit(1); }
}

const read = async () => { const r = await cmd(`i2cx 0 0x67 0x00 r8`); return r.ok ? r.rows.join(' ').trim().split(/\s+/).map(h => parseInt(h, 16)) : null; };
const hand = async b0 => { const v = '0x' + (b0 ^ 0x80).toString(16).padStart(2, '0'); const r = await cmd(`i2cx 0 0x67 0x00 ${v}`); return r.ok ? v : 'FAILED ' + r.end; };
const show = b => { const n = b[2] & 0x0f; return b.map(x => x.toString(16).padStart(2, '0')).join(' ') + `   host ${b[0].toString(16)} mode ${b[1].toString(16)} fingers ${n}` + (n && n < 15 ? ` at ${b[3] << 8 | b[4]},${b[5] << 8 | b[6]}` : ''); };

let last = '', lastN = -1, hsAt = 0, reads = 0, fails = 0, changes = 0, withFinger = 0, sent = 0, firstFinger = null;
const end = Date.now() + secs * 1000;
while (Date.now() < end) {
  const t0 = Date.now();
  const b = await read();
  reads++;
  if (!b) { if (!(fails++ % 10)) say('read failed (' + fails + ')'); }
  else {
    const s = b.join(','), n = b[2] & 0x0f, changed = s !== last;
    if (changed) { changes++; say(show(b)); last = s; }
    if (n && n < 15) { withFinger++; if (firstFinger === null) { firstFinger = stamp(); say('A FINGER'); } }
    let send = false;
    if (hs === 'lift') send = !n && (lastN !== 0);                       // the first no-finger frame after a finger, or at the start
    else if (hs === 'second') send = !n && Date.now() - hsAt >= 1000;
    else if (hs === 'every') send = changed;
    if (send) { const r = await hand(b[0]); hsAt = Date.now(); sent++; say('handshake ' + r); }
    lastN = n;
  }
  const wait = every - (Date.now() - t0);
  if (wait > 0) await sleep(wait);
}
say(`${reads} reads, ${fails} failed, ${changes} changes, a finger in ${withFinger}${firstFinger ? ' (first at ' + firstFinger.trim() + ')' : ''}, ${sent} handshakes sent`);

if (bound && !keep) {
  const b = await cmd(`write ${DRV}/bind ${DEV}`);
  say('bind: ' + (b.ok ? 'done' : b.end));
  await sleep(2500);
  const st = await cmd('cat /sys/bus/i2c/devices/0-0067/state');
  say('the driver after: ' + (st.ok ? st.rows.join(' ') : st.end));
  const lg = await cmd('log 40');
  for (const l of (lg.rows || []).filter(l => /touch:/.test(l)).slice(-4)) say('kernel: ' + l.trim());
  say('Starnet OS restarted in place, to find the touch input again');
  c.send('exec /init');
  await sleep(1500);
} else if (bound) say('KEPT UNBOUND: bind again with  phone.mjs write ' + DRV + '/bind ' + DEV + '  and restart Starnet OS (exec /init)');
c.close();
process.exit(0);
