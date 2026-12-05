// Windows Phone 7's IMGFS, read from an HTC ROM's OS section, Node core only (3 Dec 2026).
// To learn what the Mozart's Windows drivers say about its chips: the touch chip, the WiFi
// chip's settings (nvram.txt), the keys. Read only: nothing here writes a ROM.
//
//   node imgfs.mjs list <os.bin>
//   node imgfs.mjs extract <os.bin> <folder> [part of a name]
//
// Worked out from the Orange UK 1.30 ROM:
// - The IMGFS partition's blocks, as the OS section has them, joined in order; a block the
//   section leaves out (774 on this ROM) is skipped, as the flash's bad block skipping does.
// - The file system starts at its GUID (three blocks in). Offsets in it count from there.
// - Directory blocks of 4096 bytes: u32 0x2F5314CE, u32 the next one, then 52 byte entries:
//     0xFFFFFEFE a module (a DLL or EXE), 0xFFFFF6FE a file, 0xFFFFF6FD a module's section,
//     0xFFFFFEFB a long name. A module or file entry: +8 its first section, +12 u16 name length,
//     +16 the name (4 UTF-16 characters, or a hash and +20 the offset of its name entry, or
//     of the bare string when it is longer than 24),
//     +24 size, +28 attributes, +32 FILETIME, +44 its chunk table, +48 the table's size.
//     A section entry: +8 the next section, +12 name length, +16 its name ("S000"),
//     +24 size, +28 its chunk table, +32 the table's size.
// - A chunk table: u16 stored size, u16 real size, u32 offset, a chunk a row, 4096 bytes at most.
//   A chunk whose sizes match is stored as it is; else it is LZ77+Huffman ([MS-XCA] 2.2,
//   "XPH" in the boot sector).
// A module's sections are written one after the other: good for reading strings and constants,
// not a DLL Windows could load.

import fs from 'node:fs';
import path from 'node:path';
import { osParse, PAGE, SPARE, PPB } from './nbh.mjs';

const GUID = Buffer.from('f8ac2c9de3d42b4dbd30916ed84f31dc', 'hex');

// [MS-XCA] LZ77+Huffman, one chunk.
export function xph(input, size) {
  if (input.length < 256 + 4) throw new Error('chunk too short');
  const lens = new Uint8Array(512);
  for (let i = 0; i < 256; i++) { lens[2 * i] = input[i] & 15; lens[2 * i + 1] = input[i] >> 4; }
  const table = new Int32Array(1 << 15).fill(-1);
  let code = 0;
  for (let l = 1; l <= 15; l++) {
    for (let s = 0; s < 512; s++) {
      if (lens[s] !== l) continue;
      const from = code << (15 - l), to = (code + 1) << (15 - l);
      if (to > table.length) throw new Error('bad Huffman table');
      for (let i = from; i < to; i++) table[i] = s;
      code++;
    }
    code <<= 1;
  }
  const out = Buffer.alloc(size);
  const r16 = p => (p + 1 < input.length ? input[p] | (input[p + 1] << 8) : 0);
  let pos = 256, bits = ((r16(pos) << 16) | r16(pos + 2)) >>> 0, extra = 16, o = 0;
  pos += 4;
  const take = n => {
    if (!n) return;
    bits = (bits << n) >>> 0;
    extra -= n;
    if (extra < 0) { bits = (bits | (r16(pos) << -extra)) >>> 0; extra += 16; pos += 2; }
  };
  while (o < size) {
    const sym = table[bits >>> 17];
    if (sym < 0) throw new Error(`no symbol at output ${o}`);
    take(lens[sym]);
    if (sym < 256) { out[o++] = sym; continue; }
    const s = sym - 256;
    let len = s & 15;
    const ob = s >> 4;
    if (len === 15) {
      len = input[pos++];
      if (len === 255) {
        len = r16(pos); pos += 2;
        if (len < 15) throw new Error('bad match length');
        len -= 15;
      }
      len += 15;
    }
    len += 3;
    const off = (ob ? bits >>> (32 - ob) : 0) + (1 << ob);
    take(ob);
    if (off > o) throw new Error(`match before the start at ${o}`);
    for (let i = 0; i < len && o < size; i++, o++) out[o] = out[o - off];
  }
  return out;
}

export function open(osBin) {
  const o = osParse(osBin);
  const p = o.parts.find(q => q.type === 0x25);
  const pages = [];
  let last = -1;
  for (let k = p.start; k < p.start + p.size; k++) if (o.blocks.has(k)) last = k;
  for (let k = p.start; k <= last; k++) {
    const b = o.blocks.get(k);
    if (!b) continue;
    for (let i = 0; i < PPB; i++) pages.push(b.subarray(i * (PAGE + SPARE), i * (PAGE + SPARE) + PAGE));
  }
  const all = Buffer.concat(pages), base = all.indexOf(GUID);
  if (base < 0) throw new Error('no IMGFS GUID');
  const fsb = all.subarray(base);
  if (fsb.toString('latin1', 0x2c, 0x2f) !== 'XPH') throw new Error(`compression ${fsb.toString('latin1', 0x2c, 0x30)}`);
  const u32 = a => fsb.readUInt32LE(a);
  const name = e => {
    const n = fsb.readUInt16LE(e + 12);
    if (n <= 4) return fsb.toString('utf16le', e + 16, e + 16 + n * 2);
    // A name of up to 24 characters has an entry of its own (0xFFFFFEFB, flags 2); a longer
    // one (flags 0) is the bare string at the offset.
    const at = u32(e + 20), from = u32(at) === 0xfffffefb ? at + 4 : at;
    return fsb.toString('utf16le', from, from + n * 2);
  };
  const data = (table, tsize, size) => {
    const parts = [];
    let got = 0;
    for (let t = table; t < table + tsize && got < size; t += 8) {
      const cs = fsb.readUInt16LE(t), us = fsb.readUInt16LE(t + 2), at = u32(t + 4);
      if (!us) break;
      const c = fsb.subarray(at, at + cs);
      parts.push(cs === us ? c : xph(c, us));
      got += us;
    }
    if (got !== size) throw new Error(`read ${got} of ${size}`);
    return Buffer.concat(parts);
  };
  const files = [];
  const seen = new Set();
  for (let blk = 0x1000; blk && !seen.has(blk); blk = u32(blk + 4)) {
    seen.add(blk);
    if (u32(blk) !== 0x2f5314ce) throw new Error(`directory block at ${blk}`);
    for (let e = blk + 8; e + 52 <= blk + 4096; e += 52) {
      const t = u32(e);
      if (t !== 0xfffffefe && t !== 0xfffff6fe) continue;
      const f = { name: name(e), module: t === 0xfffffefe, size: u32(e + 24), attr: u32(e + 28), e };
      if (f.module) {
        f.sections = [];
        for (let s = u32(e + 8); s; s = u32(s + 8)) f.sections.push({ name: name(s), size: u32(s + 24), table: u32(s + 28), tsize: u32(s + 32) });
        f.size = f.sections.reduce((a, s) => a + s.size, 0);
      }
      files.push(f);
    }
  }
  const read = f => f.module
    ? Buffer.concat([data(u32(f.e + 44), u32(f.e + 48), fsb.readUInt32LE(f.e + 24)), ...f.sections.map(s => data(s.table, s.tsize, s.size))])
    : data(u32(f.e + 44), u32(f.e + 48), f.size);
  const section = (f, i) => { const s = f.sections[i]; return data(s.table, s.tsize, s.size); };
  // A module's own header (e32_rom then its o32_rom rows): where each section loads.
  const header = f => {
    const h = data(u32(f.e + 44), u32(f.e + 48), fsb.readUInt32LE(f.e + 24)), n = h.readUInt16LE(0), vbase = h.readUInt32LE(8);
    return { vbase, entry: h.readUInt32LE(4), objs: Array.from({ length: n }, (_, i) => { const o = h.length - n * 24 + i * 24; return { vsize: h.readUInt32LE(o), rva: h.readUInt32LE(o + 4), flags: h.readUInt32LE(o + 20) }; }) };
  };
  return { files, read, section, header, dirBlocks: seen.size };
}

if (process.argv[1] && path.resolve(process.argv[1]) === path.resolve(new URL(import.meta.url).pathname.replace(/^\/([A-Za-z]:)/, '$1'))) {
  const [cmd, file, out, match] = process.argv.slice(2);
  if (!cmd || !file) { console.log('node imgfs.mjs list <os.bin>\nnode imgfs.mjs extract <os.bin> <folder> [part of a name]'); process.exit(1); }
  const fsys = open(fs.readFileSync(file));
  const pick = fsys.files.filter(f => !match || f.name.toLowerCase().includes(match.toLowerCase()));
  console.log(`${fsys.files.length} files in ${fsys.dirBlocks} directory blocks; ${pick.length} picked`);
  let bad = 0;
  for (const f of pick) {
    if (cmd === 'list') { console.log(`${f.module ? 'M' : 'F'} ${String(f.size).padStart(9)} ${f.name}`); continue; }
    try {
      const b = fsys.read(f);
      fs.mkdirSync(out, { recursive: true });
      fs.writeFileSync(path.join(out, f.name), b);
    } catch (err) { bad++; console.log(`FAILED ${f.name}: ${err.message}`); }
  }
  if (cmd === 'extract') console.log(`written to ${out}, ${bad} failed`);
}
