// nandio.c: the phone's own flash memory (NAND) read and written from Linux, as its bootloader does (9 Dec 2026).
//
// Vereonix, 9 Dec: "point of wifi/usb is to push changes to the device permanently, unless some changes need flashing",
// then "I want the latest kernel/OS on the device via USB permanently, and then for temp and permanent updates over
// WIFI". A kernel started by kload (kload.c) is gone at the next start; a lasting one has to be in the flash's NK
// partition, where HTC's bootloader loads it from. Our kernel has no driver for this flash, so this does what the
// bootloader (SPL) itself does, read from the command lists it left in memory on the phone: the NAND controller at
// 0xA0A00000 driven only through the data mover (DMOV) at 0xA9700000, channel 7, in the apps processor's domain
// (0xC00 up), each operation one list whose first command blocks the other channels (OCB) and whose last unblocks
// them (OCU), so the radio side, which uses the same flash, never meets a half-done operation of ours; the ECC
// buffer setting saved first and put back last, as the SPL does. Erase and program are as Android's msm_nand did them
// on this chip family (the old drivers/mtd/devices/msm_nand.c).
//
// Where NK is comes from the phone's own partition table (FLPART10 records, a page each, block 256 and its copy 257;
// the partitions follow block 257 in the table's order, each its second size long): on the Mozart NK is blocks 360
// to 386 (27). nbh.mjs counts the same blocks from the OS area's start, 256, so its "NK 104" is block 360 here.
//
// Its scratch memory is 64 KB at 0x2E700000: above the RAM Linux knows (it ends at 0x2E6FFFFF) and below the screen
// Windows left (0x2E744000), mapped uncached through /dev/mem, so the data mover and the processor always agree.
//
//   nandio regs                        the controller's and channel 7's registers, read by the processor
//   nandio probe                       the data mover copies the ID register to memory: nothing on the flash
//   nandio nk                          the partition table read, and where NK is
//   nandio read <page> [n] [file]      n pages read as the bootloader reads them (error corrected): each page in the
//                                      file is 64 bytes of status, then 8 pieces of 528 (512 data, the rest spare)
//   nandio raw <page> [n] [file]       the same with no error correction: the bytes exactly as on the flash
//   nandio scan <from> <to>            each block's first page: erased, or its first bytes
//   nandio erase <block> sure          one block of NK erased
//   nandio copy <from> <to> sure       block <from> read and written into the erased NK block <to> by this program,
//                                      then both read raw and compared byte for byte: the proof that a page written
//                                      here is what the bootloader would have written
//   nandio flash <image> sure          the image written into NK from its first block, every page read back and
//                                      compared, NK's other blocks erased; runs on by itself (the cable may go),
//                                      its lines in /tmp/nandio-flash.log, the last FLASHED or NOT FLASHED
//
// It refuses to erase or write outside NK, and refuses any write at all unless the partition table reads clean and
// puts NK at 360 to 386 with type 0x23.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define NANDC 0xA0A00000u
#define DMOV 0xA9700000u
#define CH 7
#define SDA 0xC00u // the apps processor's security domain
#define R_CMDPTR (SDA + 0x000 + CH * 4)
#define R_RSLT (SDA + 0x040 + CH * 4)
#define R_FLUSH0 (SDA + 0x080 + CH * 4)
#define R_STATUS (SDA + 0x200 + CH * 4)
#define R_CONFIG (SDA + 0x300 + CH * 4)
#define WORK 0x2E700000u
#define WORKSZ 0x10000u

#define N_CMD 0x00
#define N_ADDR0 0x04
#define N_CHIPSEL 0x0C
#define N_EXEC 0x10
#define N_STATUS 0x14
#define N_CFG0 0x20
#define N_CFG1 0x24
#define N_READID 0x40
#define N_READST 0x44
#define N_ECCBUF 0xF0
#define N_BUF 0x100

#define C_LC (1u << 31)
#define C_OCU (1u << 21)
#define C_OCB (1u << 20)
#define SRC_CRCI(n) ((uint32_t)(n) << 3)
#define DST_CRCI(n) ((uint32_t)(n) << 7)
#define CRCI_CMD 5
#define CRCI_DATA 4

// as the bootloader left them (CFG0 0xAA5401C0: 8 pieces a page, 512 bytes each, 10 parity, 4 spare, 5 address
// cycles; CFG1 0x0006646A: 16 bit wide, the bad block mark at byte 401 of the last piece; ECC over 512 bytes)
#define CFG0 0xAA5401C0u
#define CFG1 0x0006646Au
#define ECCBUF 0x1FFu
#define CFG0_RAW ((1u << 31) | (5u << 27) | (528u << 9) | (7u << 6))
#define CFG1_RAW (CFG1 | 1u)
#define OP_READ_RAW 0x32
#define OP_READ_ECC 0x34 // with the spare bytes, as the bootloader reads
#define OP_PROGRAM 0x36
#define OP_ERASE 0x3A

#define PAGES 64
#define PIECE 528
#define PAGEBUF (8 * PIECE)
#define PAGE 4096
#define BLOCKS 2048
#define TABLE 256 // the partition table's block (257 its copy)
#define NK_WANT_FIRST 360
#define NK_WANT_SIZE 27

// the scratch memory: pointer, values, commands, status, data
#define W_PTR 0x0000
#define W_VAL 0x0040
#define W_CMD 0x0200
#define W_ST 0x1000
#define W_BUF 0x2000

static volatile uint32_t *nc, *dm;
static volatile uint8_t *wk;
static int ncmd;
static uint32_t nkFirst, nkLast, nkMin, userFirst, userLast;
// a block this program may erase or write: NK, or the User partition (Windows Phone's old store, erased, unused by
// Starnet OS), the one part the radio lets the apps processor write while an OS runs (see the head of the file)
static int writable(uint32_t b) { return nkFirst && ((b >= nkFirst && b <= nkLast) || (userFirst && b >= userFirst && b <= userLast)); }

static void say(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); putchar('\n'); fflush(stdout); }
static void die(const char *f, ...) { va_list a; va_start(a, f); printf("NO: "); vprintf(f, a); va_end(a); putchar('\n'); fflush(stdout); exit(1); }

static volatile uint32_t *maps(uint32_t at, uint32_t len) {
  static int fd = -1;
  if (fd < 0 && (fd = open("/dev/mem", O_RDWR | O_SYNC | O_CLOEXEC)) < 0) die("/dev/mem: %s", strerror(errno));
  void *p = mmap(0, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, at);
  if (p == MAP_FAILED) die("map %08x: %s", at, strerror(errno));
  return p;
}

static void wput(uint32_t off, uint32_t v) { *(volatile uint32_t *)(wk + off) = v; }
static uint32_t wget(uint32_t off) { return *(volatile uint32_t *)(wk + off); }
#define V(i) (WORK + W_VAL + 4 * (i))
enum { V_CMD, V_ADDR0, V_ADDR1, V_CHIPSEL, V_CFG0, V_CFG1, V_ECC, V_EXEC, V_CLRF, V_CLRR, V_SAVE };

static void add(uint32_t cmd, uint32_t src, uint32_t dst, uint32_t len) {
  if (W_CMD + (ncmd + 1) * 16 > W_ST) die("too many commands");
  uint32_t o = W_CMD + ncmd++ * 16;
  wput(o, cmd); wput(o + 4, src); wput(o + 8, dst); wput(o + 12, len);
}

static void inStep(void);
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

// a list begins by keeping the ECC buffer setting, as the bootloader's do
static void begin(void) { ncmd = 0; add(0, NANDC + N_ECCBUF, V(V_SAVE), 4); }

// the setting put back, the first command marked OCB and the last LC and OCU, the pointer to it given to channel 7
static uint32_t run(void) {
  add(0, V(V_SAVE), NANDC + N_ECCBUF, 4);
  uint32_t last = W_CMD + (ncmd - 1) * 16;
  wput(last, wget(last) | C_LC | C_OCU);
  wput(W_CMD, wget(W_CMD) | C_OCB);
  wput(W_PTR, ((WORK + W_CMD) >> 3) | (1u << 31));
  uint32_t st = dm[R_STATUS / 4];
  while (st & 2) { say("  an old result was waiting: %08x (taken)", dm[R_RSLT / 4]); st = dm[R_STATUS / 4]; }
  if (!(st & 1)) die("channel %d is not ready for a command (status %08x)", CH, st);
  __sync_synchronize();
  dm[R_CMDPTR / 4] = (WORK + W_PTR) >> 3;
  double t0 = now();
  while (!(dm[R_STATUS / 4] & 2)) {
    if (now() - t0 > 3) {
      say("  TIMEOUT: channel %d status %08x; flushing it", CH, dm[R_STATUS / 4]);
      dm[R_FLUSH0 / 4] = 1u << 31;
      usleep(100000);
      if (!(dm[R_STATUS / 4] & 2)) { dm[R_FLUSH0 / 4] = 0; usleep(100000); }
      uint32_t r = dm[R_STATUS / 4] & 2 ? dm[R_RSLT / 4] : 0;
      say("  the data mover did not finish (result after the flush %08x, the controller's status %08x)", r, nc[N_STATUS / 4]);
      static int mending;
      if (!mending) { mending = 1; inStep(); }
      die("the data mover did not finish: nothing more done");
    }
  }
  uint32_t r = dm[R_RSLT / 4];
  __sync_synchronize();
  if (r & (1u << 3)) die("the data mover said error: result %08x, flush words %08x %08x", r, dm[(R_FLUSH0) / 4], dm[(R_FLUSH0 + 0x40) / 4]);
  return r;
}

static void values(uint32_t cmd, uint32_t addr0, uint32_t addr1, uint32_t cfg0, uint32_t cfg1) {
  wput(W_VAL + 4 * V_CMD, cmd); wput(W_VAL + 4 * V_ADDR0, addr0); wput(W_VAL + 4 * V_ADDR1, addr1);
  wput(W_VAL + 4 * V_CHIPSEL, 4); // chip 0, through the data mover
  wput(W_VAL + 4 * V_CFG0, cfg0); wput(W_VAL + 4 * V_CFG1, cfg1); wput(W_VAL + 4 * V_ECC, ECCBUF);
  wput(W_VAL + 4 * V_EXEC, 1); wput(W_VAL + 4 * V_CLRF, 0x20); wput(W_VAL + 4 * V_CLRR, 0xC0);
}

// one page into W_BUF (8 pieces of 528), its 8 status pairs into W_ST: the bootloader's own read
static void readPage(uint32_t page, int raw) {
  values(raw ? OP_READ_RAW : OP_READ_ECC, page << 16, page >> 16, raw ? CFG0_RAW : CFG0, raw ? CFG1_RAW : CFG1);
  for (int i = 0; i < 16; i++) wput(W_ST + 4 * i, 0xEEEEEEEE);
  begin();
  add(0, V(V_CFG0), NANDC + N_CFG0, 8);
  add(0, V(V_ECC), NANDC + N_ECCBUF, 4);
  add(0, V(V_CHIPSEL), NANDC + N_CHIPSEL, 4);
  add(0, V(V_ADDR0), NANDC + N_ADDR0, 8);
  for (int n = 0; n < 8; n++) {
    add(DST_CRCI(CRCI_CMD), V(V_CMD), NANDC + N_CMD, 4);
    add(0, V(V_EXEC), NANDC + N_EXEC, 4);
    add(SRC_CRCI(CRCI_DATA), NANDC + N_STATUS, WORK + W_ST + 8 * n, 8);
    add(0, NANDC + N_BUF, WORK + W_BUF + PIECE * n, PIECE);
  }
  run();
}

// A page read as the bootloader reads it: 0 clean, 1 erased, 2 failed. An erased page fails the ECC check, and the
// controller "mends" byte 243 of each piece to 0x76 on the way (seen 9 Dec), so erased is judged on a raw read: all
// 4224 bytes 0xFF. For an erased page W_BUF then holds the raw read (all 0xFF).
static int allFF(const volatile uint8_t *p, int n) { for (int i = 0; i < n; i++) if (p[i] != 0xFF) return 0; return 1; }
static int readState(uint32_t page, char *why, size_t whyLen) {
  readPage(page, 0);
  int bad = 0;
  for (int n = 0; n < 8; n++) {
    uint32_t s = wget(W_ST + 8 * n);
    if (s == 0xEEEEEEEE) { snprintf(why, whyLen, "piece %d: no status came back", n); return 2; }
    if (s & 0x110) { if (!bad) snprintf(why, whyLen, "piece %d: status %08x", n, s); bad++; }
  }
  if (!bad) return 0;
  readPage(page, 1);
  return allFF(wk + W_BUF, PAGEBUF) ? 1 : 2;
}

// The controller counts the pieces of a page down from 7 in each status word (bits 12 to 14), starting a page at 7.
// On 9 Dec a write that hung and was flushed left it part way through a page, so every read after began at the
// wrong piece (zeros, and "FLPART10" in piece 5). Each run checks first, with a raw read of the table's page, and
// steps it on with read EXECs (they only move data out of the chip) until a page starts at piece 0 again.
static void stepOn(uint32_t n) {
  values(OP_READ_RAW, 0, 0, CFG0_RAW, CFG1_RAW);
  begin();
  add(0, V(V_CFG0), NANDC + N_CFG0, 8);
  add(0, V(V_ECC), NANDC + N_ECCBUF, 4);
  add(0, V(V_CHIPSEL), NANDC + N_CHIPSEL, 4);
  for (uint32_t k = 0; k < n; k++) {
    add(DST_CRCI(CRCI_CMD), V(V_CMD), NANDC + N_CMD, 4);
    add(0, V(V_EXEC), NANDC + N_EXEC, 4);
    add(SRC_CRCI(CRCI_DATA), NANDC + N_STATUS, WORK + W_ST + 8 * k, 8);
    add(0, NANDC + N_BUF, WORK + W_BUF + PIECE * k, PIECE);
  }
  run();
}
static void inStep(void) {
  for (int tries = 0; tries < 3; tries++) {
    readPage(TABLE * PAGES, 1);
    int at = -1;
    for (int n = 0; n < 8; n++) if (((wget(W_ST + 8 * n) >> 12) & 7) == 7) { at = n; break; }
    if (at == 0) { if (tries) say("  the controller is in step again"); return; }
    if (at < 0) die("the controller's piece count makes no sense (status %08x): stopped", wget(W_ST));
    say("  the controller was %d pieces out of step: stepping it on", at);
    stepOn(at);
  }
  die("the controller would not come back in step");
}

// one page written from W_BUF (8 pieces of 528: 512 data, then the spare, 0xFF; the controller makes the ECC):
// msm_nand's write exactly, each piece waiting for the controller's command ready, then its command (the first with
// the address and chip), the settings once, the piece, its EXEC, and its status once the data mover is told it is done
static int progPage(uint32_t page) {
  values(OP_PROGRAM, page << 16, page >> 16, CFG0, CFG1);
  for (int i = 0; i < 8; i++) wput(W_ST + 4 * i, 0xEEEEEEEE);
  begin();
  for (int n = 0; n < 8; n++) {
    add(DST_CRCI(CRCI_CMD), V(V_CMD), NANDC + N_CMD, n ? 4 : 16); // command, and the first time ADDR0, ADDR1, CHIPSEL
    if (!n) { add(0, V(V_CFG0), NANDC + N_CFG0, 8); add(0, V(V_ECC), NANDC + N_ECCBUF, 4); }
    add(0, WORK + W_BUF + PIECE * n, NANDC + N_BUF, PIECE);
    add(0, V(V_EXEC), NANDC + N_EXEC, 4);
    add(SRC_CRCI(CRCI_DATA), NANDC + N_STATUS, WORK + W_ST + 4 * n, 4);
  }
  add(0, V(V_CLRF), NANDC + N_STATUS, 4);
  add(0, V(V_CLRR), NANDC + N_READST, 4);
  run();
  for (int n = 0; n < 8; n++) { uint32_t s = wget(W_ST + 4 * n); if ((s & 0x110) || (n == 7 && !(s & 0x80))) return 0; }
  return 1;
}

static int eraseBlock(uint32_t block) {
  if (!writable(block)) die("block %u is not in NK or User: refused", block);
  values(OP_ERASE, block * PAGES, 0, CFG0 & ~(7u << 6), CFG1);
  wput(W_ST, 0xEEEEEEEE);
  begin();
  add(DST_CRCI(CRCI_CMD), V(V_CMD), NANDC + N_CMD, 16);
  add(0, V(V_CFG0), NANDC + N_CFG0, 8);
  add(0, V(V_EXEC), NANDC + N_EXEC, 4);
  add(SRC_CRCI(CRCI_DATA), NANDC + N_STATUS, WORK + W_ST, 4);
  add(0, V(V_CLRF), NANDC + N_STATUS, 4);
  add(0, V(V_CLRR), NANDC + N_READST, 4);
  run();
  uint32_t s = wget(W_ST);
  if ((s & 0x110) || !(s & 0x80)) { say("  erase of block %u: status %08x", block, s); return 0; }
  return 1;
}

static void setPage(const uint8_t *data, int len) { // len of 4096 data bytes from data, the rest 0xFF; spare 0xFF
  for (int n = 0; n < 8; n++)
    for (int i = 0; i < PIECE; i++) { int at = n * 512 + i; wk[W_BUF + PIECE * n + i] = i < 512 && at < len ? data[at] : 0xFF; }
}
static int samePage(const uint8_t *data, int len) {
  for (int n = 0; n < 8; n++)
    for (int i = 0; i < 512; i++) { int at = n * 512 + i; if (wk[W_BUF + PIECE * n + i] != (at < len ? data[at] : 0xFF)) return 0; }
  return 1;
}

// the partition table, as osParse in nbh.mjs reads it; any write needs NK where it has always been
static void table(int loud) {
  uint32_t next = TABLE + 2;
  nkFirst = nkLast = userFirst = userLast = 0;
  for (int p = 0; p < PAGES; p++) {
    char why[96] = "";
    if (readState(TABLE * PAGES + p, why, sizeof why)) break;
    volatile uint8_t *r = wk + W_BUF;
    if (memcmp((const void *)r, "FLPART10", 8)) break;
    char name[17] = {0};
    for (int i = 0; i < 16; i++) name[i] = (char)r[0x10 + 2 * i];
    uint32_t min = r[0x50] | r[0x51] << 8 | r[0x52] << 16 | (uint32_t)r[0x53] << 24;
    uint32_t size = r[0x58] | r[0x59] << 8 | r[0x5a] << 16 | (uint32_t)r[0x5b] << 24;
    uint32_t type = r[0x6c] | r[0x6d] << 8 | r[0x6e] << 16 | (uint32_t)r[0x6f] << 24;
    if (loud) say("  %-6s type 0x%02x blocks %u to %u (%u, at least %u)", name, type, next, next + size - 1, size, min);
    if (!strcmp(name, "NK") && type == 0x23) { nkFirst = next; nkLast = next + size - 1; nkMin = min; }
    if (!strcmp(name, "User") && type == 0x04) { userFirst = next; userLast = next + size - 1; }
    next += size;
    if (next > BLOCKS) break;
  }
  if (nkFirst != NK_WANT_FIRST || nkLast != NK_WANT_FIRST + NK_WANT_SIZE - 1) {
    uint32_t f = nkFirst; nkFirst = nkLast = 0;
    die("the partition table does not put NK at %d to %d (it says %u): nothing written", NK_WANT_FIRST, NK_WANT_FIRST + NK_WANT_SIZE - 1, f);
  }
}

static uint8_t *readFile(const char *path, long *len) {
  FILE *f = fopen(path, "rb");
  if (!f) die("%s: %s", path, strerror(errno));
  fseek(f, 0, SEEK_END); *len = ftell(f); fseek(f, 0, SEEK_SET);
  uint8_t *b = malloc(*len + 1);
  if (!b || fread(b, 1, *len, f) != (size_t)*len) die("%s: could not read", path);
  fclose(f);
  return b;
}
static uint32_t fnv(const uint8_t *b, long n) { uint32_t h = 0x811c9dc5; for (long i = 0; i < n; i++) { h ^= b[i]; h *= 0x01000193; } return h; }

int main(int argc, char **argv) {
  if (argc < 2) die("nandio regs | probe | nk | read <page> [n] [file] | raw <page> [n] [file] | scan <from> <to> | erase <block> sure | copy <from> <to> sure | flash <image> sure");
  nc = maps(NANDC, 0x1000);
  dm = maps(DMOV, 0x1000);
  wk = (volatile uint8_t *)maps(WORK, WORKSZ);
  const char *w = argv[1];

  if (!strcmp(w, "regs")) {
    say("NAND: status %08x buffer %08x cfg0 %08x cfg1 %08x id %08x read-status %08x ecc %08x chipsel %08x",
        nc[N_STATUS / 4], nc[0x18 / 4], nc[N_CFG0 / 4], nc[N_CFG1 / 4], nc[N_READID / 4], nc[N_READST / 4], nc[N_ECCBUF / 4], nc[N_CHIPSEL / 4]);
    say("DMOV channel %d: status %08x config %08x last pointer %08x", CH, dm[R_STATUS / 4], dm[R_CONFIG / 4], dm[R_CMDPTR / 4]);
    return 0;
  }

  if (!strcmp(w, "probe")) {
    uint32_t id = nc[N_READID / 4];
    wput(W_ST, 0xEEEEEEEE); wput(W_ST + 4, 0x12345678); wput(W_ST + 8, 0);
    begin();
    add(0, NANDC + N_READID, WORK + W_ST, 4);
    add(0, WORK + W_ST + 4, WORK + W_ST + 8, 4);
    uint32_t r = run();
    say("result %08x; the ID register by the processor %08x, by the data mover %08x; a word copied in memory %08x", r, id, wget(W_ST), wget(W_ST + 8));
    if (wget(W_ST) != id || wget(W_ST + 8) != 0x12345678) die("the data mover did not copy as asked");
    say("PROBED: the data mover works on channel %d", CH);
    return 0;
  }

  if (!strcmp(w, "reset")) { // the flash chip's own reset (0x0D) through the controller: nothing on the flash changes
    values(0x0D, 0, 0, CFG0, CFG1);
    wput(W_ST, 0xEEEEEEEE);
    begin();
    add(DST_CRCI(CRCI_CMD), V(V_CMD), NANDC + N_CMD, 4);
    add(0, V(V_EXEC), NANDC + N_EXEC, 4);
    add(SRC_CRCI(CRCI_DATA), NANDC + N_STATUS, WORK + W_ST, 4);
    add(0, V(V_CLRF), NANDC + N_STATUS, 4);
    add(0, V(V_CLRR), NANDC + N_READST, 4);
    run();
    say("RESET: status %08x, now %08x", wget(W_ST), nc[N_STATUS / 4]);
    return 0;
  }

  if (strcmp(w, "step") && strcmp(w, "reset")) inStep();

  if (!strcmp(w, "step")) { // n read EXECs with no page asked: puts the controller's codeword count back in step (9 Dec:
    // a refused write left it part way through a page, so every page read after began at the wrong piece)
    uint32_t n = argc > 2 ? strtoul(argv[2], 0, 0) : 0;
    if (n < 1 || n > 7) die("step <1 to 7>");
    values(OP_READ_RAW, 0, 0, CFG0_RAW, CFG1_RAW);
    for (int i = 0; i < 16; i++) wput(W_ST + 4 * i, 0xEEEEEEEE);
    begin();
    add(0, V(V_CFG0), NANDC + N_CFG0, 8);
    add(0, V(V_ECC), NANDC + N_ECCBUF, 4);
    add(0, V(V_CHIPSEL), NANDC + N_CHIPSEL, 4);
    for (uint32_t k = 0; k < n; k++) {
      add(DST_CRCI(CRCI_CMD), V(V_CMD), NANDC + N_CMD, 4);
      add(0, V(V_EXEC), NANDC + N_EXEC, 4);
      add(SRC_CRCI(CRCI_DATA), NANDC + N_STATUS, WORK + W_ST + 8 * k, 8);
      add(0, NANDC + N_BUF, WORK + W_BUF + PIECE * k, PIECE);
    }
    run();
    for (uint32_t k = 0; k < n; k++) say("  step %u: status %08x %08x", k, wget(W_ST + 8 * k), wget(W_ST + 8 * k + 4));
    say("STEPPED %u", n);
    return 0;
  }

  if (!strcmp(w, "nk")) { table(1); say("NK: blocks %u to %u, at least %u good; User: blocks %u to %u", nkFirst, nkLast, nkMin, userFirst, userLast); return 0; }

  if (!strcmp(w, "read") || !strcmp(w, "raw")) {
    int raw = !strcmp(w, "raw");
    if (argc < 3) die("which page");
    uint32_t page = strtoul(argv[2], 0, 0), n = argc > 3 ? strtoul(argv[3], 0, 0) : 1;
    FILE *out = argc > 4 ? fopen(argv[4], "wb") : 0;
    if (argc > 4 && !out) die("%s: %s", argv[4], strerror(errno));
    static uint8_t rec[64 + PAGEBUF];
    int bad = 0, erased = 0;
    for (uint32_t i = 0; i < n; i++) {
      char why[128] = "";
      int st = 0;
      if (raw) readPage(page + i, 1); else st = readState(page + i, why, sizeof why);
      for (int k = 0; k < 16; k++) ((uint32_t *)rec)[k] = wget(W_ST + 4 * k);
      for (int k = 0; k < PAGEBUF; k++) rec[64 + k] = wk[W_BUF + k];
      if (out && fwrite(rec, sizeof rec, 1, out) != 1) die("write: %s", strerror(errno));
      if (st == 2) bad++;
      if (st == 1) erased++;
      if (n <= 4 || st == 2)
        say("page %u (block %u page %u): %s%s; status %08x %08x; first bytes %02x %02x %02x %02x, at 0x40 %02x %02x %02x %02x",
            page + i, (page + i) / PAGES, (page + i) % PAGES, st == 1 ? "ERASED" : st ? "FAILED " : "read", st == 2 ? why : "",
            wget(W_ST), wget(W_ST + 4), rec[64], rec[65], rec[66], rec[67], rec[64 + 0x40], rec[65 + 0x40], rec[66 + 0x40], rec[67 + 0x40]);
    }
    if (out) fclose(out);
    say("%s %u pages from %u: %d erased, %d failed", raw ? "RAW" : "READ", n, page, erased, bad);
    return bad ? 1 : 0;
  }

  if (!strcmp(w, "scan")) { // the first page of each block from..to: erased, or its first bytes
    if (argc < 4) die("scan <from block> <to block>");
    uint32_t from = strtoul(argv[2], 0, 0), to = strtoul(argv[3], 0, 0);
    for (uint32_t b = from; b <= to && b < BLOCKS; b++) {
      char why[96];
      int st = readState(b * PAGES, why, sizeof why);
      const volatile uint8_t *d = wk + W_BUF;
      if (st == 1) { say("block %4u: erased", b); continue; }
      say("block %4u: %02x%02x%02x%02x %02x%02x%02x%02x  @40 %02x%02x%02x%02x  status %08x%s", b, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7],
          d[0x40], d[0x41], d[0x42], d[0x43], wget(W_ST), st ? "  FAILED" : "");
    }
    return 0;
  }

  if (!strcmp(w, "erase")) {
    if (argc < 4 || strcmp(argv[3], "sure")) die("erase <block> sure");
    uint32_t block = strtoul(argv[2], 0, 0);
    table(0);
    int ok = eraseBlock(block);
    say("%s block %u: status %08x", ok ? "ERASED" : "ERASE FAILED", block, wget(W_ST));
    return ok ? 0 : 1;
  }

  if (!strcmp(w, "copy")) {
    if (argc < 5 || strcmp(argv[4], "sure")) die("copy <from block> <to block> sure");
    uint32_t from = strtoul(argv[2], 0, 0), to = strtoul(argv[3], 0, 0);
    table(0);
    if (!writable(to) || from == to || from >= BLOCKS) die("block %u is not in NK or User, or the same as %u: refused", to, from);
    static uint8_t data[PAGES][PAGE];
    static int kind[PAGES]; // 0 written, 1 erased
    for (int p = 0; p < PAGES; p++) { // the target must be erased: every page raw all 0xFF
      readPage(to * PAGES + p, 1);
      if (!allFF(wk + W_BUF, PAGEBUF)) die("block %u page %d is not erased (raw): erase it first", to, p);
    }
    for (int p = 0; p < PAGES; p++) {
      char why[96] = "";
      int st = readState(from * PAGES + p, why, sizeof why);
      if (st == 2) die("block %u page %d does not read clean: %s", from, p, why);
      kind[p] = st;
      for (int n = 0; n < 8; n++) for (int i = 0; i < 512; i++) data[p][n * 512 + i] = wk[W_BUF + PIECE * n + i];
    }
    int wrote = 0, same = 0, differ = 0;
    for (int p = 0; p < PAGES; p++) {
      if (kind[p] == 1) continue; // left erased, as the bootloader left it
      setPage(data[p], PAGE);
      if (!progPage(to * PAGES + p)) die("WRITE FAILED: block %u page %d, status %08x %08x %08x %08x %08x %08x %08x %08x", to, p,
                                         wget(W_ST), wget(W_ST + 4), wget(W_ST + 8), wget(W_ST + 12), wget(W_ST + 16), wget(W_ST + 20), wget(W_ST + 24), wget(W_ST + 28));
      wrote++;
    }
    static uint8_t a[PAGEBUF];
    for (int p = 0; p < PAGES; p++) {
      readPage(from * PAGES + p, 1);
      for (int i = 0; i < PAGEBUF; i++) a[i] = wk[W_BUF + i];
      readPage(to * PAGES + p, 1);
      int d = 0, firstAt = -1;
      for (int i = 0; i < PAGEBUF; i++) if (a[i] != wk[W_BUF + i]) { if (firstAt < 0) firstAt = i; d++; }
      if (!d) { same++; continue; }
      differ++;
      if (differ <= 6) say("  page %d: %d raw bytes differ, the first at piece %d byte %d (%02x there, %02x here)", p, d, firstAt / PIECE, firstAt % PIECE, a[firstAt], wk[W_BUF + firstAt]);
    }
    int clean = 0;
    for (int p = 0; p < PAGES; p++) {
      char why[96];
      if (readState(to * PAGES + p, why, sizeof why) == kind[p]) clean++;
    }
    say("%s: block %u into %u, %d pages written, %d of %d the same raw as the bootloader's, %d of %d read back as they were",
        !differ && clean == PAGES ? "COPIED THE SAME" : "COPIED, NOT THE SAME", from, to, wrote, same, PAGES, clean, PAGES);
    return differ || clean != PAGES;
  }

  if (!strcmp(w, "flash")) {
    if (argc < 4 || strcmp(argv[3], "sure")) die("flash <image> sure");
    long len; uint8_t *img = readFile(argv[2], &len);
    if (len < 0x2000 || img[3] != 0xEA || memcmp(img + 0x40, "ECEC", 4)) die("%s is not a kernel image with Starnet's loader in front", argv[2]);
    table(0);
    uint32_t pages = (len + PAGE - 1) / PAGE, blocks = (pages + PAGES - 1) / PAGES;
    if (blocks > nkMin) die("the image takes %u blocks; NK is sure of %u", blocks, nkMin);
    say("the image: %ld bytes, %u pages, %u blocks from %u; sum %08x", len, pages, blocks, nkFirst, fnv(img, len));
    // from here on it runs by itself: the cable may close, a USB pull or a WiFi drop changes nothing
    const char *logPath = "/tmp/nandio-flash.log";
    pid_t c = fork();
    if (c < 0) die("fork: %s", strerror(errno));
    if (c) { say("STARTED: process %d, its lines in %s", c, logPath); return 0; }
    setsid();
    signal(SIGHUP, SIG_IGN); signal(SIGPIPE, SIG_IGN); signal(SIGTERM, SIG_IGN);
    int lf = open(logPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (lf < 0) _exit(1);
    dup2(lf, 1); dup2(lf, 2); close(lf);
    int nul = open("/dev/null", O_RDONLY); if (nul >= 0) { dup2(nul, 0); close(nul); }
    for (int fd = 3; fd < 256; fd++) close(fd);
    double t0 = now();
    say("FLASHING %ld bytes into NK, blocks %u to %u; NK's other blocks to be erased", len, nkFirst, nkFirst + blocks - 1);
    uint32_t written = 0;
    for (uint32_t b = 0; b < blocks; b++) {
      uint32_t block = nkFirst + b, done = 0;
      int tries = 0;
    again:
      done = 0;
      if (!eraseBlock(block)) { say("NOT FLASHED: block %u would not erase (status %08x); NK is now part written", block, wget(W_ST)); return 1; }
      for (uint32_t p = 0; p < PAGES; p++) {
        long at = (long)(b * PAGES + p) * PAGE;
        if (at >= len) break; // past the image: left erased
        setPage(img + at, len - at > PAGE ? PAGE : (int)(len - at));
        if (!progPage(block * PAGES + p)) {
          say("  block %u page %u would not write: status %08x %08x %08x %08x %08x %08x %08x %08x", block, p,
              wget(W_ST), wget(W_ST + 4), wget(W_ST + 8), wget(W_ST + 12), wget(W_ST + 16), wget(W_ST + 20), wget(W_ST + 24), wget(W_ST + 28));
          if (++tries < 2) goto again;
          say("NOT FLASHED: block %u twice; NK is now part written", block); return 1;
        }
      }
      for (uint32_t p = 0; p < PAGES; p++) {
        long at = (long)(b * PAGES + p) * PAGE;
        char why[96] = "";
        int st = readState(block * PAGES + p, why, sizeof why);
        int ok = at >= len ? st == 1 : st == 0 && samePage(img + at, len - at > PAGE ? PAGE : (int)(len - at));
        if (!ok) {
          say("  block %u page %u did not read back as written (%s)", block, p, st == 1 ? "erased" : st ? why : "other bytes");
          if (++tries < 2) goto again;
          say("NOT FLASHED: block %u twice; NK is now part written", block); return 1;
        }
        if (at < len) done++;
      }
      written += done;
      say("  block %u written and read back (%u of %u pages)", block, written, pages);
    }
    for (uint32_t block = nkFirst + blocks; block <= nkLast; block++)
      if (!eraseBlock(block)) say("  block %u (past the image) would not erase: left as it was", block);
    // the whole image read again from the flash, its sum against the file's
    uint32_t h = 0x811c9dc5;
    for (uint32_t i = 0; i < pages; i++) {
      char why[96];
      if (readState(nkFirst * PAGES + i, why, sizeof why)) { say("NOT FLASHED: page %u of the image no longer reads (%s)", i, why); return 1; }
      long at = (long)i * PAGE, n = len - at > PAGE ? PAGE : len - at;
      for (long k = 0; k < n; k++) { h ^= wk[W_BUF + PIECE * (k / 512) + k % 512]; h *= 0x01000193; }
    }
    if (h != fnv(img, len)) { say("NOT FLASHED: the flash's sum %08x is not the file's %08x", h, fnv(img, len)); return 1; }
    say("FLASHED: %ld bytes, %u pages in blocks %u to %u, read back whole, sum %08x, in %.1f s", len, written, nkFirst, nkFirst + blocks - 1, h, now() - t0);
    return 0;
  }
  die("unknown: %s", w);
}
