// Starnet OS's cable link (5 Dec 2026). Vereonix: "the ideal way of working would be I connect phone via USB and you can
// just diagnose see all info etc", and "a goal for the OS is to be able to full control the device via USB/WIFI".
// the build PC sends one command a line; the phone answers with lines that start "|", then one line "= OK ..." or
// "= ERR ...". Bytes that are not text go as base64, a line each, each line whole on its own. The line is
// /dev/ttyGS1 on the phone (the kernel's USB serial gadget, its second port; the first is the kernel's console) and
// /dev/hvc0 in the sandbox; the kernel line's starnet.cable= names it. the build PC's side: cable/phone.mjs.
// Since 6 Dec the same commands also come over WiFi (TCP 8795), for whoever proves it holds the image's key (below).
// Whoever holds the cable has the whole phone, as whoever holds the phone has its buttons.
// Anything that can fault (a register that is not there, or whose clock is off) is done in a child process, so
// Starnet OS, the system's one process, is never the one that dies.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <linux/fb.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/random.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include "cable.h"
#include "sound.h"
#include "wifi.h"

static char dev[64]; static long long bornMs;
// Each way in (the USB line, and since 6 Dec the WiFi one) is a thread with its own line and buffers; one command runs
// at a time, whichever way it came (cm), so the commands' own static buffers are never shared.
static __thread int fd = -1, dead; static __thread char line_[64];
static pthread_mutex_t cm = PTHREAD_MUTEX_INITIALIZER;
static long long nowMs(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }

// ---- Starnet OS's own lines, kept for "oslog" ---------------------------------------------------
static char ring[32768], ringCopy[32768]; static unsigned ringAt; static int ringFull; static pthread_mutex_t rm = PTHREAD_MUTEX_INITIALIZER;
void cable_note(const char *s, int n) {
  pthread_mutex_lock(&rm);
  for (int i = 0; i < n; i++) { ring[ringAt++] = s[i]; if (ringAt == sizeof ring) { ringAt = 0; ringFull = 1; } }
  pthread_mutex_unlock(&rm);
}
static void say(const char *f, ...) {        // as os.c's logf_: the console, and the ring
  char b[256]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a);
  if (n < 0) return; if (n >= (int)sizeof b) n = sizeof b - 1; (void)!write(2, b, n); cable_note(b, n);
}

// ---- answers ------------------------------------------------------------------------------------
static void wall(const void *p, size_t n) {
  const char *c = p;
  while (n && !dead) {
    ssize_t w = write(fd, c, n);
    if (w > 0) { c += w; n -= w; }
    else if (w < 0 && errno == EINTR) continue;
    else if (w < 0 && errno == EAGAIN) { struct pollfd q = { fd, POLLOUT, 0 }; poll(&q, 1, 1000); }
    else dead = 1;
  }
}
static void row(const char *s, size_t n) {
  char b[1100]; b[0] = '|';
  do { size_t k = n > 1024 ? 1024 : n; memcpy(b + 1, s, k); b[k + 1] = '\n'; wall(b, k + 2); s += k; n -= k; } while (n);
}
static void rowf(const char *f, ...) {
  char b[1024]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a);
  if (n < 0) n = 0; if (n >= (int)sizeof b) n = sizeof b - 1; row(b, n);
}
static void end(const char *how, const char *f, va_list a) {
  char b[600]; int n = snprintf(b, sizeof b, "= %s ", how), k = vsnprintf(b + n, sizeof b - n - 1, f, a);
  if (k < 0) k = 0; n += k; if (n > (int)sizeof b - 2) n = sizeof b - 2; for (int i = 0; i < n; i++) if (b[i] == '\n') b[i] = ' ';
  b[n++] = '\n'; wall(b, n);
}
static void ok(const char *f, ...) { va_list a; va_start(a, f); end("OK", f, a); va_end(a); }
static void err(const char *f, ...) { va_list a; va_start(a, f); end("ERR", f, a); va_end(a); }
// text of many lines, each its own row; last says the text has ended
static __thread char carry[1024]; static __thread size_t carryN;
static void textRows(const char *s, size_t n, int last) {
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if (c == '\n') { row(carry, carryN); carryN = 0; }
    else if (c != '\r') { if (carryN == sizeof carry) { row(carry, carryN); carryN = 0; } carry[carryN++] = c; }
  }
  if (last && carryN) { row(carry, carryN); carryN = 0; }
}
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static size_t b64enc(const unsigned char *in, size_t n, char *o) {
  size_t k = 0;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    o[k++] = B64[v >> 18 & 63]; o[k++] = B64[v >> 12 & 63]; o[k++] = i + 1 < n ? B64[v >> 6 & 63] : '='; o[k++] = i + 2 < n ? B64[v & 63] : '=';
  }
  return k;
}
static size_t b64dec(const char *in, size_t n, unsigned char *o) {
  uint32_t v = 0; int bits = 0; size_t k = 0;
  for (size_t i = 0; i < n; i++) {
    int c = in[i], d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (d < 0) continue;
    v = v << 6 | d; bits += 6; if (bits >= 8) { bits -= 8; o[k++] = v >> bits & 255; }
  }
  return k;
}
static uint32_t fnv(uint32_t h, const unsigned char *p, size_t n) { for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; } return h; }

// ---- reading commands ---------------------------------------------------------------------------
static __thread char ib[16384]; static __thread size_t ibN;
static int readLine(char *out, int max) {    // one line without its end, or -1 when the line has gone
  for (;;) {
    char *nl = memchr(ib, '\n', ibN);
    if (nl) {
      size_t n = nl - ib, k = n < (size_t)max - 1 ? n : (size_t)max - 1;
      memcpy(out, ib, k); out[k] = 0; if (k && out[k - 1] == '\r') out[--k] = 0;
      memmove(ib, nl + 1, ibN - n - 1); ibN -= n + 1; return (int)k;
    }
    if (ibN == sizeof ib) ibN = 0;              // a line longer than any command: dropped
    ssize_t r = read(fd, ib + ibN, sizeof ib - ibN);
    if (r > 0) ibN += r; else if (r < 0 && errno == EINTR) continue; else return -1;
  }
}

// ---- the commands -------------------------------------------------------------------------------
static void cmdHello(void) {
  struct utsname u; uname(&u); char up[64] = "?"; int f = open("/proc/uptime", O_RDONLY | O_CLOEXEC);
  if (f >= 0) { ssize_t r = read(f, up, sizeof up - 1); up[r > 0 ? r : 0] = 0; char *s = strchr(up, ' '); if (s) *s = 0; close(f); }
  rowf("starnet-os cable 1");
  { int e = open("/proc/self/exe", O_RDONLY | O_CLOEXEC); uint32_t h = 2166136261u; long long n = 0; static unsigned char x[4096]; ssize_t r;   // which build: its size and sum,
    if (e >= 0) { while ((r = read(e, x, sizeof x)) > 0) { h = fnv(h, x, r); n += r; } close(e); }                                             // as phone.mjs sums the file on the build PC
    rowf("build %lld bytes, sum %08x", n, h); }
  { static char v[200]; os_version(v, sizeof v); rowf("version %s", v); }      // as the lock screen says it (8 Dec, os.c versionLook)
  rowf("os-up %lld s", (nowMs() - bornMs) / 1000);
  rowf("kernel-up %s s", up); rowf("kernel %s %s", u.release, u.version); rowf("machine %s", u.machine); rowf("line %s", line_);
  ok("hello");
}
static void cmdHelp(void) {
  static const char *h[] = {
    "hello                       who and what: Starnet OS's build, how long up, the kernel",
    "state                       what Starnet OS is doing: page, screen, battery, WiFi, the station",
    "log [n]                     the kernel's log (the last n lines); ! a warning, !! an error",
    "oslog                       Starnet OS's own lines",
    "cat <file>                  a file as text (/proc, /sys, /sys/kernel/debug too)",
    "get <file>                  a file as base64, a line each, then its size and FNV-1a sum",
    "ls <dir>                    type, size, name; links with where they point",
    "put <file> <size> <fnv>     then base64 lines: a file onto the phone (written whole, or not at all)",
    "write <file> <text>         text into a file, one write (sysfs: bind, unbind, settings)",
    "mkdir <dir>  rm <file>",
    "peek <addr> [n]             n words of the chip's memory or registers (in a child: a fault is reported, not fatal)",
    "poke <addr> <value>         one word written, then read back",
    "i2c <bus> <addr> <reg> [v]  a chip's register read, or written",
    "i2cscan <bus>               which addresses answer on a bus",
    "i2cx <bus> <addr> <byte>... [rN]   bytes written as they are, then N read in the same transfer",
    "run <prog> [args]           a program run, its output, its exit (60 s at most)",
    "exec <prog> [args]          Starnet OS replaced by another build of itself, until the next start",
    "screen                      what is on the screen: fb w h bits stride, then base64",
    "key <name> [press|down|up|hold]   search back start power volup voldown half camera",
    "tap <x> <y>  swipe <x> <y> <x2> <y2>   on the page as it stands, 480 x 800",
    "light [number|auto]         the front light by hand: the list, one look held, or back to the phone",
    "train                       the touch training started (9 Dec): its log is /tmp/touch-train.log",
    "reboot                      the phone restarted",
    "poweroff                    the phone switched off (the cable goes with it)",
    "sync <word>                answered with the same word: for finding the start of an answer",
  };
  for (unsigned i = 0; i < sizeof h / sizeof *h; i++) row(h[i], strlen(h[i]));
  ok("help");
}
static void cmdState(void) { static char b[4096]; int n = os_status(b, sizeof b); carryN = 0; textRows(b, n > 0 ? n : 0, 1); ok("state"); }
static void cmdLog(long last) {
  static char b[8192]; long total = 0, skip = 0, i = 0, n = 0;
  if (last > 0) {
    int k = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (k >= 0) { for (;;) { ssize_t r = read(k, b, sizeof b - 1); if (r < 0 && errno == EPIPE) continue; if (r <= 0) break; total++; } close(k); }
    skip = total > last ? total - last : 0;
  }
  int k = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (k < 0) { err("/dev/kmsg: %s", strerror(errno)); return; }
  for (;;) {
    ssize_t r = read(k, b, sizeof b - 1);
    if (r < 0 && errno == EPIPE) continue;     // a line written over while reading: go on
    if (r <= 0) break;
    if (i++ < skip) continue;
    b[r] = 0; char *semi = strchr(b, ';'); if (!semi) continue;
    unsigned long long us = 0; int lvl = atoi(b) & 7; char *f = strchr(b, ','); if (f) f = strchr(f + 1, ','); if (f) us = strtoull(f + 1, 0, 10);
    char *msg = semi + 1, *nl = strchr(msg, '\n'); if (nl) *nl = 0;
    rowf("[%5llu.%06llu] %s%s", us / 1000000, us % 1000000, lvl <= 3 ? "!! " : lvl == 4 ? "! " : "", msg); n++;
  }
  close(k); ok("%ld lines", n);
}
static void cmdOslog(void) {
  size_t n;
  pthread_mutex_lock(&rm);
  if (ringFull) { n = sizeof ring; memcpy(ringCopy, ring + ringAt, sizeof ring - ringAt); memcpy(ringCopy + sizeof ring - ringAt, ring, ringAt); }
  else { n = ringAt; memcpy(ringCopy, ring, n); }
  pthread_mutex_unlock(&rm);
  carryN = 0; textRows(ringCopy, n, 1); ok("%zu bytes", n);
}
static void cmdCat(const char *p) {
  int f = open(p, O_RDONLY | O_CLOEXEC); if (f < 0) { err("%s: %s", p, strerror(errno)); return; }
  static char b[4096]; ssize_t r; size_t total = 0; carryN = 0;
  while (total < (8u << 20) && (r = read(f, b, sizeof b)) > 0) { textRows(b, r, 0); total += r; }
  int e = r < 0 ? errno : 0; textRows("", 0, 1); close(f);
  if (e && !total) err("%s: %s", p, strerror(e)); else ok("%zu bytes", total);
}
static void cmdGet(const char *p) {
  int f = open(p, O_RDONLY | O_CLOEXEC); if (f < 0) { err("%s: %s", p, strerror(errno)); return; }
  static unsigned char b[768]; static char o[1028]; uint32_t h = 2166136261u; size_t total = 0; ssize_t r;
  while ((r = read(f, b, sizeof b)) > 0) { h = fnv(h, b, r); total += r; row(o, b64enc(b, r, o)); if (dead) break; }
  int e = r < 0 ? errno : 0; close(f);
  if (e) err("%s: %s after %zu bytes", p, strerror(e), total); else ok("%zu %08x", total, h);
}
static void cmdLs(const char *p) {
  DIR *d = opendir(p); if (!d) { err("%s: %s", p, strerror(errno)); return; }
  struct dirent *e; int n = 0; char q[512];
  while ((e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    snprintf(q, sizeof q, "%s/%s", p, e->d_name); struct stat s; char t = '?'; long long sz = 0;
    if (!lstat(q, &s)) { t = S_ISDIR(s.st_mode) ? 'd' : S_ISLNK(s.st_mode) ? 'l' : S_ISCHR(s.st_mode) ? 'c' : S_ISBLK(s.st_mode) ? 'b' : S_ISREG(s.st_mode) ? 'f' : 'o'; sz = s.st_size; }
    if (t == 'l') { char l[256]; ssize_t k = readlink(q, l, sizeof l - 1); l[k > 0 ? k : 0] = 0; rowf("l %lld %s -> %s", sz, e->d_name, l); }
    else rowf("%c %lld %s", t, sz, e->d_name);
    n++;
  }
  closedir(d); ok("%d entries", n);
}
// A file or a new system coming in (10 Dec): the light says so. The main loop is woken to see it (os_input 5).
static volatile int taking; static volatile long long takenAt;
int cable_updating(void) { return taking > 0 || (takenAt && nowMs() - takenAt < 3000); }
static void takeStart(void) { __sync_add_and_fetch(&taking, 1); os_input(5, 0, 0, 0, 0); }
static void takeEnd(void) { takenAt = nowMs(); __sync_sub_and_fetch(&taking, 1); os_input(5, 0, 0, 0, 0); }
static void putFile(const char *p, long long size, uint32_t want);
static void cmdPut(const char *p, long long size, uint32_t want) { takeStart(); putFile(p, size, want); takeEnd(); }
static void putFile(const char *p, long long size, uint32_t want) {
  char tmp[300]; snprintf(tmp, sizeof tmp, "%s.part", p);
  int f = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0755), bad = f < 0 ? errno : 0;   // read the data all the same, to stay in step
  long long got = 0; uint32_t h = 2166136261u; static char in[8192]; static unsigned char out[6144];
  while (got < size) {
    int n = readLine(in, sizeof in);
    if (n < 0) { if (f >= 0) { close(f); unlink(tmp); } return; }
    if (n == 1 && in[0] == '.') break;           // the sender gave up
    size_t k = b64dec(in, n, out); h = fnv(h, out, k); got += k;
    if (f >= 0 && !bad && write(f, out, k) != (ssize_t)k) bad = errno ? errno : EIO;
  }
  if (f >= 0) { (void)!fsync(f); close(f); }
  if (bad) { unlink(tmp); err("%s: %s", p, strerror(bad)); return; }
  if (got != size || h != want) { unlink(tmp); err("got %lld of %lld bytes, sum %08x where %08x was sent", got, size, h, want); return; }
  if (rename(tmp, p)) { int e = errno; unlink(tmp); err("%s: %s", p, strerror(e)); return; }
  ok("%lld bytes, sum %08x", got, h);
}
static void cmdWrite(const char *p, const char *text) {
  struct stat s; int reg = !stat(p, &s) && S_ISREG(s.st_mode) && strncmp(p, "/sys/", 5) && strncmp(p, "/proc/", 6);
  int f = open(p, O_WRONLY | O_CLOEXEC | (reg ? O_TRUNC : 0)); if (f < 0 && errno == ENOENT) f = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (f < 0) { err("%s: %s", p, strerror(errno)); return; }
  static char b[4100]; int n = snprintf(b, sizeof b, "%s\n", text); if (n >= (int)sizeof b) n = sizeof b - 1;
  ssize_t w = write(f, b, n); int e = errno; close(f);      // one write: sysfs takes a value whole
  if (w != n) err("%s: %s", p, w < 0 ? strerror(e) : "written short"); else ok("%d bytes", n);
}
static void hex8(char *o, uint32_t v) { for (int i = 7; i >= 0; i--) { o[i] = "0123456789abcdef"[v & 15]; v >>= 4; } }
// A word of the chip read (and written) in a child: a register with its clock off, or not there at all, faults, and
// only the child dies of it.
static void cmdMem(unsigned long addr, int count, int poke, uint32_t val) {
  if (addr & 3) { err("the address must be a multiple of 4"); return; }
  if (count < 1) count = 1; if (count > 1024) count = 1024;
  if (poke) { int k = open("/dev/kmsg", O_WRONLY | O_CLOEXEC); if (k >= 0) { char b[96]; int n = snprintf(b, sizeof b, "starnet cable: poke 0x%08lx = 0x%08x\n", addr, val); (void)!write(k, b, n); close(k); } }
  int pp[2]; if (pipe2(pp, O_CLOEXEC)) { err("pipe: %s", strerror(errno)); return; }
  pid_t c = fork();
  if (c < 0) { close(pp[0]); close(pp[1]); err("fork: %s", strerror(errno)); return; }
  if (c == 0) {
    close(pp[0]);
    int m = open("/dev/mem", (poke ? O_RDWR : O_RDONLY) | O_SYNC);
    if (m < 0) { char e[16] = "E1 "; hex8(e + 3, errno); e[11] = '\n'; (void)!write(pp[1], e, 12); _exit(2); }
    unsigned long pg = addr & ~4095UL, len = ((addr + count * 4UL - pg) + 4095) & ~4095UL;
    volatile uint32_t *v = mmap(0, len, poke ? PROT_READ | PROT_WRITE : PROT_READ, MAP_SHARED, m, pg);
    if (v == MAP_FAILED) { char e[16] = "E2 "; hex8(e + 3, errno); e[11] = '\n'; (void)!write(pp[1], e, 12); _exit(3); }
    v += (addr - pg) / 4;
    if (poke) v[0] = val;
    for (int i = 0; i < count; i++) { char o[24] = "0x00000000 0x00000000\n"; hex8(o + 2, addr + i * 4); hex8(o + 13, v[i]); (void)!write(pp[1], o, 22); }
    _exit(0);
  }
  close(pp[1]);
  static char b[24 * 1024 + 64]; size_t n = 0; long long until = nowMs() + 5000;
  for (;;) {
    int left = (int)(until - nowMs()); if (left <= 0) { kill(c, SIGKILL); break; }
    struct pollfd q = { pp[0], POLLIN, 0 }; if (poll(&q, 1, left) <= 0) continue;
    ssize_t r = read(pp[0], b + n, sizeof b - 1 - n); if (r <= 0) break; n += r; if (n >= sizeof b - 1) break;
  }
  close(pp[0]); int st = 0; waitpid(c, &st, 0); b[n] = 0;
  if (n >= 12 && b[0] == 'E') { int e = (int)strtol(b + 3, 0, 16); err("%s: %s", b[1] == '1' ? "/dev/mem" : "mapping it", strerror(e)); return; }
  carryN = 0; textRows(b, n, 1);
  if (WIFSIGNALED(st)) err("the address faulted (signal %d): nothing answers there, or its clock is off", WTERMSIG(st));
  else ok("%s", poke ? "written, then read back" : "read");
}
static void cmdI2c(int bus, int addr, int reg, int val, int scan) {
  char p[32]; snprintf(p, sizeof p, "/dev/i2c-%d", bus); int f = open(p, O_RDWR | O_CLOEXEC);
  if (f < 0) { err("%s: %s", p, strerror(errno)); return; }
  union i2c_smbus_data d; int n = 0;
  if (scan) {
    for (int a = 0x03; a <= 0x77; a++) {
      struct i2c_smbus_ioctl_data q = { .read_write = I2C_SMBUS_READ, .command = 0, .size = I2C_SMBUS_BYTE, .data = &d };
      if (ioctl(f, I2C_SLAVE_FORCE, a) >= 0 && ioctl(f, I2C_SMBUS, &q) >= 0) { rowf("0x%02x answers", a); n++; }
    }
    close(f); ok("%d answered on bus %d", n, bus); return;
  }
  if (ioctl(f, I2C_SLAVE_FORCE, addr) < 0) { int e = errno; close(f); err("address 0x%02x: %s", addr, strerror(e)); return; }
  struct i2c_smbus_ioctl_data q = { .read_write = val < 0 ? I2C_SMBUS_READ : I2C_SMBUS_WRITE, .command = (uint8_t)reg, .size = I2C_SMBUS_BYTE_DATA, .data = &d };
  if (val >= 0) d.byte = (uint8_t)val;
  if (ioctl(f, I2C_SMBUS, &q) < 0) { int e = errno; close(f); err("bus %d, 0x%02x, register 0x%02x: %s", bus, addr, reg, strerror(e)); return; }
  close(f);
  if (val < 0) { rowf("0x%02x", d.byte); ok("read"); } else ok("written");
}
// 9 Dec, for the tilt sensor behind the MicroP: bytes written to a chip as they are, and, with rN last, N bytes read after
// them in the same transfer (a repeated start), as the kernel's own drivers do. i2cx <bus> <addr> <byte>... [rN]
static void cmdI2cx(int bus, int addr, char **v, int nv) {
  unsigned char wb[16], rb[64]; int nwb = 0, nr = 0;
  for (int i = 0; i < nv; i++) {
    if (v[i][0] == 'r') { nr = atoi(v[i] + 1); if (nr < 1 || nr > 64) { err("r<n>: 1 to 64"); return; } }
    else if (nwb < 16) wb[nwb++] = (unsigned char)strtol(v[i], 0, 0);
  }
  char p[32]; snprintf(p, sizeof p, "/dev/i2c-%d", bus); int f = open(p, O_RDWR | O_CLOEXEC);
  if (f < 0) { err("%s: %s", p, strerror(errno)); return; }
  struct i2c_msg m[2] = { { .addr = (uint16_t)addr, .flags = 0, .len = (uint16_t)nwb, .buf = wb }, { .addr = (uint16_t)addr, .flags = I2C_M_RD, .len = (uint16_t)nr, .buf = rb } };
  struct i2c_rdwr_ioctl_data q = { .msgs = m, .nmsgs = nr ? 2 : 1 };
  if (nwb == 0) { q.msgs = m + 1; q.nmsgs = 1; }
  if (ioctl(f, I2C_RDWR, &q) < 0) { int e = errno; close(f); err("bus %d, 0x%02x: %s", bus, addr, strerror(e)); return; }
  close(f);
  if (nr) { char o[200]; int k = 0; for (int i = 0; i < nr; i++) k += snprintf(o + k, sizeof o - k, "%02x ", rb[i]); rowf("%s", o); ok("read %d", nr); } else ok("written %d", nwb);
}
static void cmdRun(char **argv, int secs) {
  int pp[2]; if (pipe2(pp, O_CLOEXEC)) { err("pipe: %s", strerror(errno)); return; }
  pid_t c = fork();
  if (c < 0) { close(pp[0]); close(pp[1]); err("fork: %s", strerror(errno)); return; }
  if (c == 0) { dup2(pp[1], 1); dup2(pp[1], 2); int z = open("/dev/null", O_RDONLY); if (z >= 0) dup2(z, 0); execv(argv[0], argv); _exit(127); }
  close(pp[1]); carryN = 0; long long until = nowMs() + secs * 1000LL; static char b[4096]; int killed = 0;
  for (;;) {
    int left = (int)(until - nowMs()); if (left <= 0) { kill(c, SIGKILL); killed = 1; break; }
    struct pollfd q = { pp[0], POLLIN, 0 }; if (poll(&q, 1, left) <= 0) continue;
    ssize_t r = read(pp[0], b, sizeof b); if (r <= 0) break; textRows(b, r, 0);
  }
  textRows("", 0, 1); close(pp[0]); int st = 0; waitpid(c, &st, 0);
  if (killed) err("stopped after %d s", secs);
  else if (WIFEXITED(st) && WEXITSTATUS(st) == 127) err("%s would not start (or said 127)", argv[0]);
  else if (WIFEXITED(st)) ok("exit %d", WEXITSTATUS(st));
  else ok("ended by signal %d", WTERMSIG(st));
}
static void cmdExec(char **argv) {
  if (access(argv[0], X_OK)) { err("%s: %s", argv[0], strerror(errno)); return; }
  ok("replacing Starnet OS with %s: the cable comes back once it has started", argv[0]); tcdrain(fd);
  say("CABLE exec %s\n", argv[0]); sync(); usleep(200000);
  execv(argv[0], argv);
  err("exec %s: %s", argv[0], strerror(errno));     // only if it did not happen: a second answer, which phone.mjs looks for
}
static void cmdScreen(void) {
  int f = open("/dev/fb0", O_RDONLY | O_CLOEXEC); if (f < 0) { err("/dev/fb0: %s", strerror(errno)); return; }
  struct fb_var_screeninfo v; struct fb_fix_screeninfo x;
  if (ioctl(f, FBIOGET_VSCREENINFO, &v) || ioctl(f, FBIOGET_FSCREENINFO, &x)) { int e = errno; close(f); err("the screen's size: %s", strerror(e)); return; }
  size_t len = (size_t)x.line_length * v.yres, from = (size_t)x.line_length * v.yoffset, all = x.smem_len > from + len ? x.smem_len : from + len;   // the part shown, if the driver pans
  unsigned char *m0 = mmap(0, all, PROT_READ, MAP_SHARED, f, 0), *m = m0 + from;
  if (m0 == MAP_FAILED) { int e = errno; close(f); err("mapping the screen: %s", strerror(e)); return; }
  rowf("fb %u %u %u %u", v.xres, v.yres, v.bits_per_pixel, x.line_length);
  rowf("rgb %u %u %u %u %u %u", v.red.offset, v.red.length, v.green.offset, v.green.length, v.blue.offset, v.blue.length);
  static char o[1028];
  for (size_t i = 0; i < len && !dead; i += 768) { size_t k = len - i < 768 ? len - i : 768; row(o, b64enc(m + i, k, o)); }
  munmap(m0, all); close(f); ok("%zu bytes", len);
}

// ---- one command --------------------------------------------------------------------------------
static char orig[8192]; static char *w[24]; static int nw;
static const char *rest(int k) { return k < nw ? w[k] : ""; }       // the line from word k to its end
static void command(char *ln) {
  strcpy(orig, ln); char *s = ln; nw = 0;
  while (*s && nw < 23) { while (*s == ' ') s++; if (!*s) break; w[nw++] = s; while (*s && *s != ' ') s++; if (*s) *s++ = 0; }
  w[nw] = 0; if (!nw) return;
  for (int i = 0; i < nw; i++) w[i] = orig + (w[i] - ln);      // the words as pointers into the line kept whole
  static char cut[8192]; strcpy(cut, orig); char *v[24];          // and a copy cut into words, for the commands
  for (int i = 0; i < nw; i++) { v[i] = cut + (w[i] - orig); char *e = strchr(v[i], ' '); if (e) *e = 0; } v[nw] = 0;
  const char *c = v[0]; long n1 = nw > 1 ? strtol(v[1], 0, 0) : 0;
  if (!strcmp(c, "hello")) cmdHello();
  else if (!strcmp(c, "help")) cmdHelp();
  else if (!strcmp(c, "sync")) ok("%s", nw > 1 ? v[1] : "");
  else if (!strcmp(c, "state")) cmdState();
  else if (!strcmp(c, "log") || !strcmp(c, "dmesg")) cmdLog(nw > 1 ? n1 : 0);
  else if (!strcmp(c, "oslog")) cmdOslog();
  else if (nw < 2 && (!strcmp(c, "cat") || !strcmp(c, "get") || !strcmp(c, "ls") || !strcmp(c, "mkdir") || !strcmp(c, "rm") || !strcmp(c, "run") || !strcmp(c, "exec") || !strcmp(c, "peek") || !strcmp(c, "key") || !strcmp(c, "i2cscan"))) err("%s needs more: try help", c);
  else if (!strcmp(c, "cat")) cmdCat(v[1]);
  else if (!strcmp(c, "get")) cmdGet(v[1]);
  else if (!strcmp(c, "ls")) cmdLs(v[1]);
  else if (!strcmp(c, "mkdir")) { if (mkdir(v[1], 0755)) err("%s: %s", v[1], strerror(errno)); else ok("made"); }
  else if (!strcmp(c, "rm")) { if (unlink(v[1])) err("%s: %s", v[1], strerror(errno)); else ok("gone"); }
  else if (!strcmp(c, "put")) { if (nw < 4) err("put <file> <size> <fnv>"); else cmdPut(v[1], atoll(v[2]), (uint32_t)strtoul(v[3], 0, 16)); }
  else if (!strcmp(c, "write")) { if (nw < 3) err("write <file> <text>"); else cmdWrite(v[1], rest(2)); }
  else if (!strcmp(c, "peek")) cmdMem(strtoul(v[1], 0, 0), nw > 2 ? (int)strtol(v[2], 0, 0) : 1, 0, 0);
  else if (!strcmp(c, "poke")) { if (nw < 3) err("poke <addr> <value>"); else cmdMem(strtoul(v[1], 0, 0), 1, 1, (uint32_t)strtoul(v[2], 0, 0)); }
  else if (!strcmp(c, "i2c")) { if (nw < 4) err("i2c <bus> <addr> <reg> [value]"); else cmdI2c((int)n1, (int)strtol(v[2], 0, 0), (int)strtol(v[3], 0, 0), nw > 4 ? (int)strtol(v[4], 0, 0) : -1, 0); }
  else if (!strcmp(c, "i2cscan")) cmdI2c((int)n1, 0, 0, -1, 1);
  else if (!strcmp(c, "i2cx")) { if (nw < 4) err("i2cx <bus> <addr> <byte>... [rN]"); else cmdI2cx((int)n1, (int)strtol(v[2], 0, 0), v + 3, nw - 3); }
  else if (!strcmp(c, "run")) { int w = !strncmp(v[1], "/tmp/nandio", 11) || !strncmp(v[1], "/tmp/kload", 10); if (w) takeStart(); cmdRun(v + 1, 60); if (w) takeEnd(); }      // the flash being written
  else if (!strcmp(c, "exec")) cmdExec(v + 1);
  else if (!strcmp(c, "screen")) cmdScreen();
  else if (!strcmp(c, "light")) {      // the front light by hand (10 Dec): no word lists the looks, a number holds one, auto gives it back
    if (nw < 2) { for (int i = 0; i < L_N; i++) rowf("%d  %s: %s", i, LIGHT_NAME[i], LIGHT_LOOK[i]); ok("light <number>, or light auto"); }
    else if (!strcmp(v[1], "auto")) { light_hold(-1); os_input(5, 0, 0, 0, 0); ok("the light is the phone's again"); }
    else if (v[1][0] < '0' || v[1][0] > '9' || n1 >= L_N) err("light 0 to %d, or auto", L_N - 1);
    else { light_hold((int)n1); os_input(5, 0, 0, 0, 0); ok("%s: %s, for ten minutes or until light auto", LIGHT_NAME[n1], LIGHT_LOOK[n1]); }
  }
  else if (!strcmp(c, "train")) { os_input(3, 0, 0, 0, 0); ok("touch training started: its log is /tmp/touch-train.log"); }
  else if (!strcmp(c, "key")) {
    int k = os_key(v[1]); const char *how = nw > 2 ? v[2] : "press";
    if (k < 0) err("no key %s: search back start power volup voldown half camera", v[1]);
    else if (!strcmp(how, "hold")) { os_input(0, k, 1, 0, 0); usleep(1700000); os_input(0, k, 2, 0, 0); ok("held"); }
    else { os_input(0, k, !strcmp(how, "down") ? 1 : !strcmp(how, "up") ? 2 : 0, 0, 0); ok("%s", how); }
  }
  else if (!strcmp(c, "tap")) { if (nw < 3) err("tap <x> <y>"); else { os_input(1, (int)n1, atoi(v[2]), 0, 0); ok("tapped"); } }
  else if (!strcmp(c, "swipe")) { if (nw < 5) err("swipe <x> <y> <x2> <y2>"); else { os_input(2, (int)n1, atoi(v[2]), atoi(v[3]), atoi(v[4])); ok("swiped"); } }
  else if (!strcmp(c, "reboot")) { ok("restarting now"); tcdrain(fd); say("CABLE reboot\n"); sync(); usleep(300000); reboot(RB_AUTOBOOT); err("reboot: %s", strerror(errno)); }
  // 8 Dec, with the 10 s hold on the power key: the same switch off from the build PC. On the Mozart the kernel asks the
  // radio side over DEX, as Windows does (dex-battery.c); an answer after "= OK" means it refused
  else if (!strcmp(c, "poweroff")) { ok("switching off now"); tcdrain(fd); say("CABLE poweroff\n"); sync(); usleep(300000); reboot(RB_POWER_OFF); err("poweroff: %s", strerror(errno)); }
  else err("what is %s? try help", c);
}

static void *serve(void *x) {
  (void)x; int said = 0; static char ln[8192];
  for (;;) {
    fd = open(dev, O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) { if (!said) { say("CABLE waiting for %s\n", dev); said = 1; } sleep(2); continue; }
    struct termios t; if (!tcgetattr(fd, &t)) { cfmakeraw(&t); t.c_cc[VMIN] = 1; t.c_cc[VTIME] = 0; cfsetspeed(&t, B115200); tcsetattr(fd, TCSANOW, &t); }
    say("CABLE open %s\n", dev); dead = 0; ibN = 0; said = 0; snprintf(line_, sizeof line_, "%s", dev);
    for (;;) { int n = readLine(ln, sizeof ln); if (n < 0 || dead) break; if (n) { pthread_mutex_lock(&cm); command(ln); pthread_mutex_unlock(&cm); } if (dead) break; }
    close(fd); fd = -1; say("CABLE closed\n"); sleep(1);
  }
  return 0;
}
static void commonOnce(void) {                                       // once, whichever way in starts first
  bornMs = nowMs();
  mkdir("/tmp", 01777);                                              // where files sent down the cable go
  mount("debugfs", "/sys/kernel/debug", "debugfs", 0, 0);            // pins (gpio), clocks (clk/clk_summary)
  mount("pstore", "/sys/fs/pstore", "pstore", 0, 0);                 // the kernel's log from before the last restart
}
static void startThread(void *(*f)(void *)) {
  static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, commonOnce);
  pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 65536); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
  pthread_t t; if (pthread_create(&t, &a, f, 0)) say("CABLE no thread\n");
}
void cable_start(const char *d) { snprintf(dev, sizeof dev, "%s", d); startThread(serve); }

// ---- the same over WiFi (6 Dec 2026) ------------------------------------------------------------
// Vereonix, 6 Dec: getting USB working "is more important than wifi, unless you think getting wifi working is easier and will
// then allow you to still full control and update the phone", then "yes add wifi". The same commands on TCP port
// CABLE_NET_PORT, for whoever proves it holds the key built into the image (/etc/starnet/cable-key: 32 bytes as 64 hex
// digits, made on the build PC in kbuild\secret\cable.key, never on the share): the phone sends "= KEY <32 hex digits>", fresh
// each time, and the build PC answers "key <40 hex digits>", the HMAC-SHA1 under the key of "starnet cable <those digits>".
// The key itself never crosses the air. Only a computer on the phone's own /24 is heard, one at a time, and a wrong
// answer costs 2 s. Past that the words go as the WiFi carries them (WPA2's own encryption), as on the USB line.
enum { CABLE_NET_PORT = 8795 };
static unsigned char ckey[32];
static int hexIn(const char *s, unsigned char *o, int n) {
  for (int i = 0; i < n; i++) {
    int v = 0;
    for (int j = 0; j < 2; j++) { char c = s[i * 2 + j]; int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; if (d < 0) return 0; v = v * 16 + d; }
    o[i] = (unsigned char)v;
  }
  return 1;
}
static void hexOut(const unsigned char *p, int n, char *o) { for (int i = 0; i < n; i++) { o[i * 2] = "0123456789abcdef"[p[i] >> 4]; o[i * 2 + 1] = "0123456789abcdef"[p[i] & 15]; } o[n * 2] = 0; }
static void *netServe(void *x) {
  (void)x; static char ln[8192]; int one = 1;
  int ls = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(CABLE_NET_PORT) };     // any address: whichever the WiFi gives
  if (ls >= 0) setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  if (ls < 0 || bind(ls, (struct sockaddr *)&a, sizeof a) || listen(ls, 1)) { say("CABLE WIFI cannot listen on %d: %s\n", CABLE_NET_PORT, strerror(errno)); return 0; }
  say("CABLE WIFI listening on %d\n", CABLE_NET_PORT);
  for (;;) {
    struct sockaddr_in p, me; socklen_t pl = sizeof p, mel = sizeof me; char who[24] = "?";
    int s = accept4(ls, (struct sockaddr *)&p, &pl, SOCK_CLOEXEC); if (s < 0) { if (errno != EINTR) sleep(1); continue; }
    inet_ntop(AF_INET, &p.sin_addr, who, sizeof who);
    uint32_t pa = ntohl(p.sin_addr.s_addr), ma = getsockname(s, (struct sockaddr *)&me, &mel) ? 0 : ntohl(me.sin_addr.s_addr);
    if ((pa >> 24) != 127 && (pa & 0xffffff00u) != (ma & 0xffffff00u)) { say("CABLE WIFI refused %s: not on this network\n", who); close(s); continue; }
    struct timeval tv = { 10, 0 }; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    fd = s; dead = 0; ibN = 0; carryN = 0;
    unsigned char nonce[16], want[20]; char nh[33], wh[41], msg[64], hi[48];
    if (getrandom(nonce, sizeof nonce, 0) != (ssize_t)sizeof nonce) { close(s); fd = -1; continue; }
    hexOut(nonce, 16, nh); int mn = snprintf(msg, sizeof msg, "starnet cable %s", nh);
    wifi_hmac_sha1(ckey, sizeof ckey, msg, mn, want); hexOut(want, 20, wh);
    int hn = snprintf(hi, sizeof hi, "= KEY %s\n", nh); wall(hi, hn);
    int n = readLine(ln, sizeof ln); unsigned diff = n == 44 && !strncmp(ln, "key ", 4) ? 0 : 1;
    for (int i = 0; !diff && i < 40; i++) diff |= (unsigned char)ln[4 + i] ^ (unsigned char)wh[i];
    if (diff) {
      say("CABLE WIFI refused %s: %s\n", who, n < 0 ? "it left without a key" : "not the key");   // said before the answer: a log read at once has it
      static const char no[] = "= ERR not the key\n"; wall(no, sizeof no - 1); close(s); fd = -1; if (n >= 0) sleep(2); continue;
    }
    tv.tv_sec = 0; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    int idle = 60, intv = 10, cnt = 3;                                // a the build PC that has gone is noticed in about 90 s
    setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one); setsockopt(s, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle);
    setsockopt(s, IPPROTO_TCP, TCP_KEEPINTVL, &intv, sizeof intv); setsockopt(s, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof cnt);
    snprintf(line_, sizeof line_, "wifi from %s", who);
    say("CABLE WIFI open %s\n", who); ok("the cable over WiFi");
    for (;;) { n = readLine(ln, sizeof ln); if (n < 0 || dead) break; if (n) { pthread_mutex_lock(&cm); command(ln); pthread_mutex_unlock(&cm); } if (dead) break; }
    close(s); fd = -1; say("CABLE WIFI closed\n");
  }
  return 0;
}
void cable_net_start(void) {
  char h[80] = ""; int f = open("/etc/starnet/cable-key", O_RDONLY | O_CLOEXEC), n = f < 0 ? -1 : (int)read(f, h, sizeof h - 1); if (f >= 0) close(f);
  if (n < 64 || !hexIn(h, ckey, 32)) { say("CABLE WIFI off: no key in the image\n"); return; }
  startThread(netServe);
}

// For a start where the cable is not up (6 Dec 2026, the second start on the phone: USB bound but never seen by the build PC,
// and the kernel's lines after /init hidden under Starnet OS's screen). The kernel's errors and its USB, SD and WiFi
// drivers' lines, the newest last, one a line, for the lock screen in report mode to show. Called from the main loop.
int cable_klines(char *out, int max) {
  static const char *KEEP[] = { "proc_comm", "mmc", "brcmf", "ci_hdrc", "g_serial", "udc", "USB", "usb", "sdio", "wlan", "ulpi", "-phy", "PHY", 0 };
  static const char *DROP[] = { "regulatory", "X.509", "usbcore: registered", 0 };
  enum { N = 32, LW = 160 }; static char ring[N][LW], b[8192]; int n = 0, len = 0;
  out[0] = 0; int k = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC); if (k < 0) return 0;
  for (;;) {
    ssize_t r = read(k, b, sizeof b - 1);
    if (r < 0 && errno == EPIPE) continue;
    if (r <= 0) break;
    b[r] = 0; char *semi = strchr(b, ';'); if (!semi) continue;
    int lvl = atoi(b) & 7; char *m = semi + 1, *nl = strchr(m, '\n'); if (nl) *nl = 0;
    int keep = lvl <= 3; for (int i = 0; !keep && KEEP[i]; i++) keep = strstr(m, KEEP[i]) != 0;
    for (int i = 0; keep && DROP[i]; i++) keep = !strstr(m, DROP[i]);
    if (keep) snprintf(ring[n++ % N], LW, "%s%s", lvl <= 3 ? "!! " : "", m);
  }
  close(k);
  for (int i = n > N ? n - N : 0; i < n && len < max - 1; i++) len += snprintf(out + len, max - len, "%s\n", ring[i % N]);
  return n > N ? N : n;
}
// What the USB controller says of the far end: /sys/class/udc/<it>/state ("not attached", "configured" once the build PC
// has taken the phone as a device). 0 when there is no USB controller.
int cable_usb(char *out, int max) {
  out[0] = 0; DIR *d = opendir("/sys/class/udc"); if (!d) return 0;
  struct dirent *e; char p[300]; int got = 0;
  while (!got && (e = readdir(d))) {
    if (e->d_name[0] == '.') continue;
    snprintf(p, sizeof p, "/sys/class/udc/%s/state", e->d_name); int f = open(p, O_RDONLY | O_CLOEXEC); if (f < 0) continue;
    ssize_t r = read(f, out, max - 1); close(f); if (r <= 0) continue;
    out[r] = 0; while (r > 0 && (out[r - 1] == '\n' || out[r - 1] == ' ')) out[--r] = 0; got = 1;
  }
  closedir(d); return got;
}
// The USB controller's own registers (6 Dec 2026, the third start on the phone: the controller "powered" and the build PC
// seeing nothing at all), for THE KERNEL SAID: whether it runs, in device mode, the port's line and its PHY clock, the
// ULPI window to the PHY (its bit 27 set: the PHY awake and clocked) and the PHY's session valid. Read in a child, as
// peek is, since with the controller's clock off a read faults. 0 when the tree has no such controller (the sandbox),
// else the lines written.
int cable_usbregs(char *out, int max) {
  static const unsigned OFF[] = { 0x140, 0x144, 0x184, 0x1a4, 0x1a8, 0x170, 0xa0 };   // USBCMD USBSTS PORTSC OTGSC USBMODE ULPI GENCONFIG_2
  enum { N = sizeof OFF / sizeof OFF[0] }; uint32_t v[N];
  out[0] = 0; if (access("/sys/bus/platform/devices/a0800000.usb", F_OK)) return 0;
  int pp[2]; if (pipe2(pp, O_CLOEXEC)) return 0;
  pid_t c = fork(); if (c < 0) { close(pp[0]); close(pp[1]); return 0; }
  if (c == 0) {
    close(pp[0]); int m = open("/dev/mem", O_RDONLY | O_SYNC); if (m < 0) _exit(2);
    volatile uint32_t *r = mmap(0, 4096, PROT_READ, MAP_SHARED, m, 0xA0800000UL); if (r == MAP_FAILED) _exit(3);
    uint32_t w[N]; for (int i = 0; i < N; i++) w[i] = r[OFF[i] / 4];
    (void)!write(pp[1], w, sizeof w); _exit(0);
  }
  close(pp[1]); size_t got = 0; long long until = nowMs() + 1000;
  while (got < sizeof v) {
    int left = (int)(until - nowMs()); if (left <= 0) break;
    struct pollfd q = { pp[0], POLLIN, 0 }; if (poll(&q, 1, left) <= 0) continue;
    ssize_t r = read(pp[0], (char *)v + got, sizeof v - got); if (r <= 0) break; got += r;
  }
  close(pp[0]); if (got < sizeof v) kill(c, SIGKILL); int st = 0; waitpid(c, &st, 0);
  if (got < sizeof v) {
    if (WIFSIGNALED(st) && WTERMSIG(st) != SIGKILL) return snprintf(out, max, "USB REGISTERS FAULTED: ITS CLOCK IS OFF\n") > 0;
    return snprintf(out, max, "USB REGISTERS NOT READ (%d)\n", WIFEXITED(st) ? WEXITSTATUS(st) : -1) > 0;
  }
  uint32_t cmd = v[0], sts = v[1], ps = v[2], otg = v[3], mode = v[4], ulpi = v[5], gc2 = v[6];
  static const char *LS[] = { "SE0", "K", "J", "?" }, *CM[] = { "IDLE", "MODE 1", "DEVICE", "HOST" }, *SP[] = { "FULL", "LOW", "HIGH", "?" };
  snprintf(out, max, "USBCMD %08x USBSTS %08x\nPORTSC %08x OTGSC %08x\nMODE %x ULPI %08x GC2 %08x\n"
           "%s, %s, LINE %s, PHY CLOCK %s, PHY %s, SESSION %s, HOST %s%s\n",
           cmd, sts, ps, otg, mode & 0x1f, ulpi, gc2,
           cmd & 1 ? "RUNNING" : "STOPPED", CM[mode & 3], LS[ps >> 10 & 3], ps & (1u << 23) ? "OFF" : "ON", ulpi & (1u << 27) ? "AWAKE" : "ASLEEP",
           otg & (1u << 11) ? "VALID" : "NOT VALID", ps & 1 ? "SEEN AT " : "NOT SEEN", ps & 1 ? SP[ps >> 26 & 3] : "");
  return 4;
}
