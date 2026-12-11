// HTC's NBH files, read and (later) written, Node core only.
//
// The signed ("R000FF") form, worked out from the Mozart's Orange UK 1.30 ROM on 3 Dec 2026:
//   "R000FF\n", 16 bytes of zeros,
//   then records: block length (u32), signature length (u32), flag (u8: 1 more, 2 last),
//   the block (64 KB but the last), then its signature (128 bytes).
//   The last record has no block: length 0, flag 2, and a signature over the whole.
// Joined, the blocks are the inner image:
//   0x000 "HTCIMAGE", one character a u32 (32 bytes)
//   0x020 device (32 bytes, "PD6710000")
//   0x040 section types (32 x u32), 0x0c0 their offsets, 0x140 their lengths
//   0x1e0 version (16), 0x1f0 language (16), 0x200 CID (32)
//   the sections themselves from 0x2200 on.
// Section types seen: 0x300 radio, 0x200 bootloader (SPL), 0x400 the OS, 0x380 the radio's text.

import fs from 'node:fs';
import path from 'node:path';

export const MAGIC = 'R000FF\n';
export const NAMES = { 0x100: 'ipl', 0x200: 'spl', 0x300: 'radio', 0x380: 'radio-info', 0x400: 'os', 0x600: 'splash', 0x601: 'splash2' };

const str = (b, at, n) => b.subarray(at, at + n).toString('latin1').replace(/\0.*$/s, '');

// The OS section (type 0x400) is itself a sparse copy of the whole OS flash ("D000FF"):
//   "D000FF\n", u32 how many blocks follow, u32 blocks in the flash (2048: 512 MB),
//   then each block: u32 where it goes (in the raw image), u32 its length, the block.
// A block is 64 pages, a page 4096 bytes and 6 spare bytes (4102), so 262528 bytes;
// "where it goes" is the block number times that. Blocks not there are left erased.
// Block 0 (and its copy, block 1) is the partition table: one FLPART10 record a page,
//   +0x08 u32 checksum, +0x0c u32, +0x10 name (UTF-16, 16 characters),
//   +0x50 u64 and +0x58 u64 sizes in blocks (the second is what the partition takes),
//   +0x60 u32, +0x64 FILETIME, +0x6c u32 type (0x23 the kernel, NK; 0x25 IMGFS; 0x04 the user store).
// The partitions follow block 1 in the table's order, each the second size long:
//   on the Mozart LOGO 2, BLDR 7, BSP 13, DPP 16, USP 19, SLDR1 52, SLDR2 78, NK 104, IMGFS 131, User 1624.
export const PAGE = 4096, SPARE = 6, PPB = 64, BLOCK = PPB * (PAGE + SPARE);

export function osParse(os) {
  if (os.toString('latin1', 0, 7) !== 'D000FF\n') throw new Error('OS section is not D000FF');
  const count = os.readUInt32LE(7), total = os.readUInt32LE(11), blocks = new Map();
  let at = 15;
  for (let i = 0; i < count; i++) {
    const where = os.readUInt32LE(at), len = os.readUInt32LE(at + 4);
    if (len !== BLOCK || where % BLOCK) throw new Error(`block record ${i}: length ${len}, at ${where}`);
    blocks.set(where / BLOCK, os.subarray(at + 8, at + 8 + len));
    at += 8 + len;
  }
  if (at !== os.length) throw new Error(`${os.length - at} bytes after the last block`);
  const table = blocks.get(0), parts = [];
  let next = 2;
  for (let p = 0; p < PPB; p++) {
    const r = table.subarray(p * (PAGE + SPARE), p * (PAGE + SPARE) + PAGE);
    if (r.toString('latin1', 0, 8) !== 'FLPART10') break;
    const name = r.subarray(0x10, 0x50).toString('utf16le').replace(/\0.*$/s, '');
    const min = Number(r.readBigUInt64LE(0x50)), size = Number(r.readBigUInt64LE(0x58));
    parts.push({ name, type: r.readUInt32LE(0x6c), min, size, start: next, sum: r.readUInt32LE(8) });
    next += size;
  }
  return { count, total, blocks, parts };
}

// A partition's pages joined, spare bytes left out, up to its last block that is there.
export function partData(o, part) {
  const out = [];
  let last = -1;
  for (let k = part.start; k < part.start + part.size; k++) if (o.blocks.has(k)) last = k;
  for (let k = part.start; k <= last; k++) {
    const b = o.blocks.get(k);
    for (let p = 0; p < PPB; p++) out.push(b ? b.subarray(p * (PAGE + SPARE), p * (PAGE + SPARE) + PAGE) : Buffer.alloc(PAGE, 0xff));
  }
  return Buffer.concat(out);
}

// The signed file to its inner image, checking every record's shape on the way.
export function unwrap(file) {
  const b = Buffer.isBuffer(file) ? file : fs.readFileSync(file);
  if (b.toString('latin1', 0, 7) !== MAGIC) throw new Error('not an R000FF NBH');
  const parts = [];
  let at = 23, blocks = 0, last = null;
  for (;;) {
    if (at + 9 > b.length) throw new Error(`record header past the end at ${at}`);
    const len = b.readUInt32LE(at), sig = b.readUInt32LE(at + 4), flag = b[at + 8];
    at += 9;
    if (at + len + sig > b.length) throw new Error(`record at ${at - 9} runs past the end`);
    if (len) { parts.push(b.subarray(at, at + len)); blocks++; }
    at += len + sig;
    if (flag === 2) { last = { len, sig }; break; }
    if (flag !== 1) throw new Error(`record flag ${flag} at ${at}`);
  }
  if (at !== b.length) throw new Error(`${b.length - at} bytes after the last record`);
  return { inner: Buffer.concat(parts), blocks, blockSize: parts[0]?.length, sigLen: last.sig, head16: b.subarray(7, 23) };
}

export function parse(inner) {
  let sig = '';
  for (let i = 0; i < 8; i++) sig += String.fromCharCode(inner.readUInt32LE(i * 4));
  if (sig !== 'HTCIMAGE') throw new Error('inner image is not HTCIMAGE');
  const sections = [];
  for (let i = 0; i < 32; i++) {
    const type = inner.readUInt32LE(0x40 + i * 4);
    if (!type) continue;
    const offset = inner.readUInt32LE(0xc0 + i * 4), length = inner.readUInt32LE(0x140 + i * 4);
    sections.push({ slot: i, type, name: NAMES[type] || `type-${type.toString(16)}`, offset, length });
  }
  return { device: str(inner, 0x20, 32), version: str(inner, 0x1e0, 16), language: str(inner, 0x1f0, 16), cid: str(inner, 0x200, 32), sections };
}

// ---- writing -------------------------------------------------------------------------------------
// A new OS section from the ROM's: its partition table and the partitions before NK as they are (the logo,
// the boot loaders, the update loaders), `image` in NK from its first block, and nothing after (IMGFS and the
// user store left erased, as the HD7 project's makenbh does). The image must fit NK's "at least" count, so a
// bad block in NK still leaves it room.
//
// NK is the last partition in the table (9 Dec; Vereonix: "point of wifi/usb is to push changes to the device
// permanently, unless some changes need flashing"). At every start the bootloader tells the radio side
// "mpu_nand_acpu_rw <start of the table's LAST partition, hex> 800" (read in its mailbox in shared memory,
// 0x1F0200 on, over the cable), and the radio's MPU then lets Linux write that partition and the blocks after it,
// and nothing before. With the ROM's table that is User (block 1880 on) and NK stays read only: a write from
// Linux comes back with the controller's MPU error. So the records after NK's (IMGFS, User) are left erased in
// both copies of the table: each record is a page of its own with its own sum, no count or link between them,
// and the table ends at the first page that is not FLPART10. NK is then the last partition, the bootloader
// opens NK on, and Linux writes each later kernel into NK itself (cable/nandio.c flash). `nkLast` false
// keeps the ROM's table as it is.
export const KEEP = ['LOGO', 'BLDR', 'BSP', 'DPP', 'USP', 'SLDR1', 'SLDR2'];
export function osBuild(o, image, { nkLast = true } = {}) {
  const nk = o.parts.find(p => p.type === 0x23), per = PPB * PAGE, need = Math.ceil(image.length / per);
  if (!nk) throw new Error('no NK partition in the table');
  if (need > nk.min) throw new Error(`the image takes ${need} blocks; NK has ${nk.size}, and only ${nk.min} are sure to be good`);
  const out = new Map(), nkAt = o.parts.indexOf(nk);
  for (const k of [0, 1]) if (o.blocks.has(k)) {
    const t = Buffer.from(o.blocks.get(k));
    if (nkLast) t.fill(0xff, (nkAt + 1) * (PAGE + SPARE));
    out.set(k, t);
  }
  for (const name of KEEP) {
    const p = o.parts.find(q => q.name === name);
    if (!p) throw new Error(`no ${name} partition`);
    for (let k = p.start; k < p.start + p.size; k++) if (o.blocks.has(k)) out.set(k, o.blocks.get(k));
  }
  for (let i = 0; i < need; i++) {
    const b = Buffer.alloc(BLOCK, 0xff);      // erased: data and spare bytes 0xFF, as the ROM's own NK pages
    for (let p = 0; p < PPB; p++) {
      const from = (i * PPB + p) * PAGE;
      if (from < image.length) image.copy(b, p * (PAGE + SPARE), from, Math.min(from + PAGE, image.length));
    }
    out.set(nk.start + i, b);
  }
  const ks = [...out.keys()].sort((a, b) => a - b), head = Buffer.alloc(15);
  head.write('D000FF\n', 0, 'latin1'); head.writeUInt32LE(ks.length, 7); head.writeUInt32LE(o.total, 11);
  const parts = [head];
  for (const k of ks) { const h = Buffer.alloc(8); h.writeUInt32LE(k * BLOCK, 0); h.writeUInt32LE(BLOCK, 4); parts.push(h, out.get(k)); }
  return { os: Buffer.concat(parts), blocks: ks, nkBlocks: need, nk, nkLast };
}

// The inner HTCIMAGE and the signed form around it, signatures left blank: HSPL does not check them (the HD7
// project's unsigned NBHs, made by nbhTool with SignLen 80, are flashed the same way).
export function wrap({ device, version, language, cid, sections }) {
  const head = Buffer.alloc(0x2200);
  [...'HTCIMAGE'].forEach((c, i) => head.writeUInt32LE(c.charCodeAt(0), i * 4));
  head.write(device, 0x20, 'latin1'); head.write(version, 0x1e0, 'latin1'); head.write(language, 0x1f0, 'latin1'); head.write(cid, 0x200, 'latin1');
  let at = head.length;
  sections.forEach((s, i) => { head.writeUInt32LE(s.type, 0x40 + i * 4); head.writeUInt32LE(at, 0xc0 + i * 4); head.writeUInt32LE(s.data.length, 0x140 + i * 4); at += s.data.length; });
  const inner = Buffer.concat([head, ...sections.map(s => s.data)]), recs = [Buffer.concat([Buffer.from(MAGIC, 'latin1'), Buffer.alloc(16)])];
  const rec = (len, flag) => { const h = Buffer.alloc(9); h.writeUInt32LE(len, 0); h.writeUInt32LE(128, 4); h[8] = flag; return h; };
  for (let o = 0; o < inner.length; o += 0x10000) { const blk = inner.subarray(o, o + 0x10000); recs.push(rec(blk.length, 1), blk, Buffer.alloc(128)); }
  recs.push(rec(0, 2), Buffer.alloc(128));
  return { nbh: Buffer.concat(recs), inner };
}

if (process.argv[1] && path.resolve(process.argv[1]) === path.resolve(new URL(import.meta.url).pathname.replace(/^\/([A-Za-z]:)/, '$1'))) {
  if (process.argv[2] === 'selftest') {
    // The ROM's own sections wrapped again must give its inner image byte for byte.
    const u = unwrap(process.argv[3]), h = parse(u.inner);
    const again = wrap({ ...h, sections: h.sections.map(s => ({ type: s.type, data: u.inner.subarray(s.offset, s.offset + s.length) })) });
    const same = again.inner.equals(u.inner), back = unwrap(again.nbh);
    console.log(`inner image the same as the ROM's: ${same ? 'yes' : 'NO'}; read back: ${back.inner.equals(u.inner) ? 'yes' : 'NO'}; outer ${again.nbh.length} bytes against ${fs.statSync(process.argv[3]).size}`);
    process.exit(same ? 0 : 1);
  }
  if (process.argv[2] === 'pack') {
    const stockTable = process.argv.includes('--stock-table'), [rom, img, outFile] = process.argv.slice(3).filter(a => a !== '--stock-table');
    if (!rom || !img || !outFile) { console.log('node nbh.mjs pack <rom RUU_signed.nbh> <starnet-mozart.bin> <out.nbh> [--stock-table]\n  NK is made the last partition, so Linux can write later kernels into it; --stock-table keeps the ROM\'s table (NK then read only to Linux)'); process.exit(1); }
    const u = unwrap(rom), h = parse(u.inner), s = h.sections.find(x => x.type === 0x400);
    const o = osParse(u.inner.subarray(s.offset, s.offset + s.length)), image = fs.readFileSync(img);
    const b = osBuild(o, image, { nkLast: !stockTable }), w = wrap({ device: h.device, version: h.version, language: h.language, cid: h.cid, sections: [{ type: 0x400, data: b.os }] });
    fs.writeFileSync(outFile, w.nbh);
    // Read it back as the phone would, and check every block.
    const u2 = unwrap(outFile), h2 = parse(u2.inner), s2 = h2.sections[0], o2 = osParse(u2.inner.subarray(s2.offset, s2.offset + s2.length));
    const nk2 = o2.parts.find(p => p.type === 0x23), got = partData(o2, nk2);
    const fails = [];
    if (h2.sections.length !== 1 || s2.type !== 0x400) fails.push('sections');
    if (!got.subarray(0, image.length).equals(image)) fails.push('NK is not the image');
    if (got.subarray(image.length).some(x => x !== 0xff)) fails.push('NK not erased after the image');
    // the table: the ROM's records as they are, up to NK's (and every one, with --stock-table), the rest erased
    const keepTo = b.nkLast ? (o.parts.indexOf(b.nk) + 1) * (PAGE + SPARE) : BLOCK;
    for (const k of b.blocks) if (k < 2) {
      const t = o2.blocks.get(k);
      if (!t.subarray(0, keepTo).equals(o.blocks.get(k).subarray(0, keepTo)) || t.subarray(keepTo).some(x => x !== 0xff)) fails.push(`table block ${k}`);
    } else if (k < nk2.start && !o2.blocks.get(k).equals(o.blocks.get(k))) fails.push(`block ${k}`);
    const want = b.nkLast ? o.parts.slice(0, o.parts.indexOf(b.nk) + 1) : o.parts;
    if (o2.parts.map(p => p.name + p.start + p.size).join() !== want.map(p => p.name + p.start + p.size).join()) fails.push('partition table');
    if (b.nkLast && o2.parts[o2.parts.length - 1]?.type !== 0x23) fails.push('NK is not the last partition');
    const { createHash } = await import('node:crypto'), nbhSha = createHash('sha256').update(w.nbh).digest('hex');
    console.log(`${path.basename(outFile)}: ${w.nbh.length} bytes, sha256 ${nbhSha}`);
    // which version it holds (8 Dec, the lock screen's SOS <n>): kbuild.mjs kept each kernel's number with the sha256 of its
    // Mozart image; the NBH is added to that number, so sdcard.mjs can name it. Nothing is numbered here
    try {
      const vf = new URL('./versions.json', import.meta.url), v = fs.existsSync(vf) ? JSON.parse(fs.readFileSync(vf, 'utf8')) : null, imgSha = createHash('sha256').update(image).digest('hex');
      const e = v?.versions?.find(x => x.mozart === imgSha);
      if (e && !fails.length) { const d = new Date(), p2 = x => String(x).padStart(2, '0');
        (e.nbh ||= []).push({ file: path.basename(outFile), sha256: nbhSha, made: d.getFullYear() + '-' + p2(d.getMonth() + 1) + '-' + p2(d.getDate()) + ' ' + p2(d.getHours()) + ':' + p2(d.getMinutes()) });
        fs.writeFileSync(vf, JSON.stringify(v, null, 1) + '\n'); }
      console.log(e ? `  THIS FILE IS SOS ${e.n}.0 (its kernel made ${e.made}): the lock screen will say so` : '  its version: none known (a kernel built before 8 Dec 19:15, or not by kbuild.mjs)');
    } catch (err) { console.log('  its version could not be looked up: ' + err.message); }
    console.log(`  device ${h2.device}, version ${h2.version}, CID ${h2.cid}; one section, the OS, ${b.blocks.length} of ${o.total} blocks`);
    console.log(`  NK: the image (${image.length} bytes) in ${b.nkBlocks} of its ${b.nk.size} blocks (${b.nk.min} sure to be good), from block ${b.nk.start}; ${KEEP.join(', ')} as the ROM has them; IMGFS and User left erased`);
    console.log(b.nkLast ? `  THE TABLE ENDS AT NK (${o2.parts.map(p => p.name).join(', ')}): the bootloader opens NK to Linux, so later kernels go on over the cable with no flash`
      : `  the ROM's table as it is (--stock-table): NK stays read only to Linux`);
    console.log(fails.length ? `  READ BACK FAILED: ${fails.join(', ')}` : '  read back: every block as meant');
    process.exit(fails.length ? 1 : 0);
  }
  const [cmd, file, out] = process.argv.slice(2);
  if (!cmd || !file) { console.log('node nbh.mjs info <file.nbh>\nnode nbh.mjs extract <file.nbh> <folder>\nnode nbh.mjs os <os.bin> [folder]   (the OS section: its partitions, and each written out without spare bytes)'); process.exit(1); }
  if (cmd === 'os') {
    const o = osParse(fs.readFileSync(file));
    console.log(`${o.count} of ${o.total} blocks present`);
    for (const p of o.parts) {
      const have = [...o.blocks.keys()].filter(k => k >= p.start && k < p.start + p.size).length;
      console.log(`  ${p.name.padEnd(6)} type 0x${p.type.toString(16).padStart(2, '0')} blocks ${p.start} to ${p.start + p.size - 1} (${p.size}, at least ${p.min}), ${have} present, sum ${p.sum.toString(16)}`);
      if (out && have) { fs.mkdirSync(out, { recursive: true }); fs.writeFileSync(path.join(out, `${p.name}.raw`), partData(o, p)); }
    }
    const spare = new Map();
    for (const [k, b] of o.blocks) for (let p = 0; p < PPB; p++) {
      const s = b.subarray(p * (PAGE + SPARE) + PAGE, (p + 1) * (PAGE + SPARE)).toString('hex');
      const part = o.parts.find(q => k >= q.start && k < q.start + q.size)?.name || (k < 2 ? 'table' : '?');
      const key = `${part} ${s === 'ffffffffffff' ? 'ff' : s.slice(4)}`;
      spare.set(key, (spare.get(key) || 0) + 1);
    }
    console.log('spare bytes (by partition, the last four bytes):', [...spare].slice(0, 30).map(([k, n]) => `${k} x${n}`).join(', '));
    process.exit(0);
  }
  const u = unwrap(file), h = parse(u.inner);
  console.log(`${path.basename(file)}: ${u.blocks} blocks of ${u.blockSize}, signatures ${u.sigLen} bytes, inner ${u.inner.length} bytes`);
  console.log(`device ${h.device}, version ${h.version}, language ${h.language}, CID ${h.cid}`);
  for (const s of h.sections) console.log(`  ${s.name.padEnd(11)} type 0x${s.type.toString(16)} at 0x${s.offset.toString(16)}, ${s.length} bytes`);
  if (cmd === 'extract') {
    fs.mkdirSync(out, { recursive: true });
    for (const s of h.sections) {
      const p = path.join(out, `${s.name}.bin`);
      fs.writeFileSync(p, u.inner.subarray(s.offset, s.offset + s.length));
      console.log(`wrote ${p}`);
    }
  }
}
