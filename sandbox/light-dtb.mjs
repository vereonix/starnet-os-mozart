// The sandbox's pretend light (1 Dec 2026): adds two lamps (red on pin 5, green on pin 6 of the
// board's GPIO chip) to QEMU's own description of its board (a flattened device tree), so the
// kernel drives them with its real LED driver. Node core only.
const pad4 = n => (n + 3) & ~3;
export function addLight(b) {
  const u = o => b.readUInt32BE(o); if (u(0) !== 0xd00dfeed) throw new Error('not a board description');
  const st = u(8), strs = u(12), rsv = u(16), strLen = u(32), stLen = u(36);
  const name = o => b.toString('latin1', strs + o, b.indexOf(0, strs + o));
  let o = st, depth = 0, path = [], gpio = 0, end = 0;
  for (;;) {
    const t = u(o); o += 4;
    if (t === 1) { const e = b.indexOf(0, o); path.push(b.toString('latin1', o, e)); depth++; o = pad4(e + 1); }
    else if (t === 2) { if (--depth === 0) { end = o - 4; break; } path.pop(); }
    else if (t === 3) { const l = u(o), n = name(u(o + 4)); if (n === 'phandle' && /^pl061@9030000$/.test(path[path.length - 1])) gpio = u(o + 8); o = pad4(o + 8 + l); }
    else if (t !== 4) throw new Error('a board description it cannot read');
  }
  if (!gpio) throw new Error('no GPIO chip on this board');
  let extra = ''; const str = s => { const at = strLen + extra.length; extra += s + '\0'; return at; };
  const w = (...n) => { const r = Buffer.alloc(n.length * 4); n.forEach((x, i) => r.writeUInt32BE(x >>> 0, i * 4)); return r; };
  const text = s => { const r = Buffer.alloc(pad4(s.length + 1)); r.write(s, 'latin1'); return r; };
  const prop = (n, v, len) => Buffer.concat([w(3, len, str(n)), v]), words = (n, s) => prop(n, text(s), s.length + 1);
  const lamp = (n, pin) => Buffer.concat([w(1), text(n), words('label', n + ':indicator'), prop('gpios', w(gpio, pin, 0), 12), words('default-state', 'off'), w(2)]);
  const node = Buffer.concat([w(1), text('leds'), words('compatible', 'gpio-leds'), lamp('red', 5), lamp('green', 6), w(2)]);
  const body = Buffer.concat([b.subarray(st, end), node, b.subarray(end, st + stLen)]), strings = Buffer.concat([b.subarray(strs, strs + strLen), Buffer.from(extra, 'latin1')]);
  let rl = rsv; while (u(rl) || u(rl + 4) || u(rl + 8) || u(rl + 12)) rl += 16; const res = b.subarray(rsv, rl + 16);
  const head = Buffer.from(b.subarray(0, 40)), oR = 40, oS = oR + res.length, oT = oS + body.length, total = oT + strings.length;
  head.writeUInt32BE(total, 4); head.writeUInt32BE(oS, 8); head.writeUInt32BE(oT, 12); head.writeUInt32BE(oR, 16); head.writeUInt32BE(strings.length, 32); head.writeUInt32BE(body.length, 36);
  return Buffer.concat([head, res, body, strings]);
}
