// romlook.mjs: look inside a module taken from the Mozart's Windows ROM, Node core only (7 Dec 2026).
// What the clock session did by hand on 6 Dec to learn how Windows' USB driver and the bootloader treat the USB PHY,
// made a tool so the next one is a command, not an afternoon. The input is a raw ARM code section as imgfs.mjs or
// nbh.mjs takes it out (kbuild\rom\<name>.text) and its load address (kbuild\rom\list).
//
//   node kernel/romlook.mjs strings <file> <base hex> [regex]
//       every text in it, plain (ASCII) and wide (UTF-16), with its address; HTC's drivers say what they do this way
//   node kernel/romlook.mjs words <file> <base hex> <hex> [<hex>...]
//       every place a 32 bit word sits (a register address, a string's address in a literal pool, a table)
//   node kernel/romlook.mjs calls <file> <base hex> <target hex> [<target hex>...]
//       every ARM bl to an address
//   node kernel/romlook.mjs imports <file> <base hex> [regex] [--image <hex>]
//       each function the module takes from another (DLL and name, or ordinal), its call stub, and every bl to that
//       stub: what a driver asks of clkregim.dll, ONCRPC.dll and the rest, and from where. The image base is taken as
//       the section's address less 0x1000 (true of the modules read so far); --image gives another
//
// ARM mode only (the Mozart's drivers are ARM; BT_Power's thumb half is not read). It reads, never writes.

import fs from 'node:fs';

const [cmd, file, baseHex, ...rest] = process.argv.slice(2);
const usage = () => {
  console.log('romlook.mjs strings|words|calls|imports <file> <base hex> ...  (see the head of the file)');
  process.exit(1);
};
if (!cmd || !file || !baseHex) usage();
const b = fs.readFileSync(file);
const base = parseInt(baseHex, 16) >>> 0;
const hex = (n) => (n >>> 0).toString(16).padStart(8, '0');
const word = (va) => {
  const o = va - base;
  return o >= 0 && o + 4 <= b.length ? b.readUInt32LE(o) : null;
};
const asciiAt = (va) => {
  let o = va - base, s = '';
  if (o < 0 || o >= b.length) return null;
  while (o < b.length && b[o] >= 0x20 && b[o] < 0x7f && s.length < 128) s += String.fromCharCode(b[o++]);
  return o < b.length && b[o] === 0 ? s : null;
};

// every bl in the section: Map target -> [caller addresses]
function bls() {
  const m = new Map();
  for (let o = 0; o + 4 <= b.length; o += 4) {
    const w = b.readUInt32LE(o);
    if ((w >>> 28) !== 0xf && ((w >>> 24) & 0xf) === 0xb) {
      const at = base + o;
      const t = (at + 8 + (((w & 0xffffff) << 8) >> 6)) >>> 0;
      if (!m.has(t)) m.set(t, []);
      m.get(t).push(at);
    }
  }
  return m;
}

if (cmd === 'strings') {
  const re = rest[0] ? new RegExp(rest[0], 'i') : null;
  const out = [];
  let s = '', at = 0;
  for (let i = 0; i <= b.length; i++) {
    const c = i < b.length ? b[i] : 0;
    if (c >= 0x20 && c < 0x7f) { if (!s) at = i; s += String.fromCharCode(c); }
    else { if (s.length >= 5) out.push([at, 'a', s]); s = ''; }
  }
  for (const off of [0, 1]) {
    s = '';
    for (let i = off; i + 1 <= b.length; i += 2) {
      const c = i + 1 < b.length ? b[i] | (b[i + 1] << 8) : 0;
      if (c >= 0x20 && c < 0x7f) { if (!s) at = i; s += String.fromCharCode(c); }
      else { if (s.length >= 4) out.push([at, 'w', s]); s = ''; }
    }
  }
  out.sort((x, y) => x[0] - y[0]);
  for (const [o, k, t] of out) if (!re || re.test(t)) console.log(hex(base + o), k, t);
} else if (cmd === 'words') {
  if (!rest.length) usage();
  for (const v of rest) {
    const want = parseInt(v, 16) >>> 0, hits = [];
    for (let o = 0; o + 4 <= b.length; o += 4) if (b.readUInt32LE(o) === want) hits.push(hex(base + o));
    console.log(hex(want), hits.join(' ') || '-');
  }
} else if (cmd === 'calls') {
  if (!rest.length) usage();
  const m = bls();
  for (const v of rest) {
    const t = parseInt(v, 16) >>> 0;
    console.log(hex(t), (m.get(t) || []).map(hex).join(' ') || '-');
  }
} else if (cmd === 'imports') {
  let image = (base - 0x1000) >>> 0, re = null;
  for (let i = 0; i < rest.length; i++) {
    if (rest[i] === '--image') image = parseInt(rest[++i], 16) >>> 0;
    else re = new RegExp(rest[i], 'i');
  }
  const rva = (r) => (image + r) >>> 0;
  // the import descriptors: five words (lookup list, time, chain, name, first thunk) whose name is a .dll inside
  const descs = [];
  for (let o = 0; o + 20 <= b.length; o += 4) {
    const oft = b.readUInt32LE(o), nameR = b.readUInt32LE(o + 12), ft = b.readUInt32LE(o + 16);
    if (!oft || !ft || nameR > 0x10000000) continue;
    const name = asciiAt(rva(nameR));
    if (!name || !/\.dll$/i.test(name)) continue;
    if (word(rva(oft)) === null) continue;
    descs.push({ at: base + o, name, oft, ft });
  }
  // the call stubs: ldr ip, [pc, #4]; ldr ip, [ip]; bx ip; .word <its slot in the import table>
  const stubOf = new Map();
  for (let o = 0; o + 16 <= b.length; o += 4) {
    if (b.readUInt32LE(o) === 0xe59fc004 && b.readUInt32LE(o + 4) === 0xe59cc000 && b.readUInt32LE(o + 8) === 0xe12fff1c) {
      stubOf.set(b.readUInt32LE(o + 12), base + o);
    }
  }
  const callers = bls();
  if (!descs.length) console.log('no import descriptors found (try --image <hex>)');
  for (const d of descs) {
    console.log(`== ${d.name} (descriptor at ${hex(d.at)}, table at ${hex(rva(d.ft))})`);
    for (let k = 0; ; k++) {
      const e = word(rva(d.oft) + 4 * k);
      if (!e) break;
      const fn = e & 0x80000000 ? `ordinal ${e & 0xffff}` : asciiAt(rva(e) + 2) || `rva ${hex(e)}`;
      if (re && !re.test(fn) && !re.test(d.name)) continue;
      const slot = (rva(d.ft) + 4 * k) >>> 0;
      const stub = stubOf.get(slot);
      const from = stub !== undefined ? (callers.get(stub) || []) : [];
      const lits = [];
      for (let o = 0; o + 4 <= b.length; o += 4) if (b.readUInt32LE(o) === slot && base + o !== (stub ?? -1) + 12) lits.push(hex(base + o));
      console.log(`  ${fn}: slot ${hex(slot)}, stub ${stub !== undefined ? hex(stub) : '-'}, ` +
        `${from.length} call${from.length === 1 ? '' : 's'}${from.length ? ' from ' + from.map(hex).join(' ') : ''}` +
        `${lits.length ? '; slot also named at ' + lits.join(' ') : ''}`);
    }
  }
} else usage();
