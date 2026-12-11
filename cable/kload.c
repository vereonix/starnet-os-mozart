// kload: a new kernel for the phone started from the one running, over the cable, with nothing flashed (9 Dec 2026).
// Vereonix: "the main point of the USB and WIFI is so you can push updates to the device, so I never need to use the SD card",
// and "one of the main reasons we got USB working was so I can test the OS on the phone before wasting my time flashing it".
//
// The phone's kernel has no kexec, but it has soft_restart(), the routine kexec itself ends in: caches cleaned and off,
// the MMU off, a jump to a physical address. So:
//   1. the image (kbuild's starnet-mozart.bin: Starnet's loader, the kernel and its tree, as the NBH carries it) is read
//      into locked pages of this program, and where each page really is is read from /proc/self/pagemap;
//   2. a copier (a few ARM instructions, below) goes in a page of its own with a list of those pages;
//   3. the kernel's machine_restart is pointed at soft_restart(the copier's page), through /dev/mem;
//   4. reboot(): the kernel shuts every device down as for a restart, then soft_restart; the copier, with the MMU off,
//      lays the image whole at TO and starts Starnet's loader there, which copies the kernel to 0x21000000 and starts it,
//      exactly as when the bootloader starts it from flash.
// Nothing is written to flash: switched off, or the battery out, the phone starts the kernel it was flashed with.
//
//   kload check <image>   everything but the switch: the addresses, the pages, the copier run here in this program over
//                         the same list, and every listed page read back through /dev/mem
//   kload go <image>      check, then the switch, then the restart into the new kernel
// Built with Zig as Starnet OS is (phone.mjs boot builds it). Run by the cable's run command as root.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define PG 4096u
#define TO 0x22000000u            // where the copier lays the image whole (Starnet's loader then moves the kernel)
#define KDEST 0x21000000u         // where Starnet's loader puts the kernel (shim.S, DEST)
#define PER_LIST 1023u            // page addresses a list page holds, from its second word; its first is the next list page

// The copier. Entered by cpu_v7_reset with r0 = its own page, the MMU and caches off. The header at +0x100: where to,
// how many pages, the first list page, where to start, then a register and the word to write to it before anything else
// (0: none). Copies each listed page in order, then starts at "where to start" with r0 0, r1 ~0, r2 0, as the bootloader
// hands over. Uses no stack and no address but its own page's. The register is the USB controller's USBCMD with its
// reset bit: the controller runs on with no CPU, and the build PC talking to it could have it write into memory while the new
// kernel is laid there.
__asm__(
  "  .text\n  .arm\n  .balign 4\n  .globl kl_copier\n  .globl kl_copier_end\n"
  "kl_copier:\n"
  "  mov r4, r0\n"
  "  ldr r0, [r4, #0x110]\n"        // a register to write first, if any (the USB controller's reset): 0 for none
  "  cmp r0, #0\n"
  "  ldrne r1, [r4, #0x114]\n"
  "  strne r1, [r0]\n"
  "  ldr r5, [r4, #0x100]\n"
  "  ldr r6, [r4, #0x104]\n"
  "  ldr r7, [r4, #0x108]\n"
  "  mov r11, #1\n"
  "1:\n"
  "  cmp r6, #0\n"
  "  beq 3f\n"
  "  cmp r11, #1024\n"
  "  ldreq r7, [r7]\n"
  "  moveq r11, #1\n"
  "  ldr r8, [r7, r11, lsl #2]\n"
  "  add r11, r11, #1\n"
  "  mov r9, #4096\n"
  "2:\n"
  "  ldmia r8!, {r0-r3}\n"
  "  stmia r5!, {r0-r3}\n"
  "  subs r9, r9, #16\n"
  "  bne 2b\n"
  "  sub r6, r6, #1\n"
  "  b 1b\n"
  "3:\n"
  "  ldr r3, [r4, #0x10c]\n"
  "  mov r0, #0\n"
  "  mvn r1, #0\n"
  "  mov r2, #0\n"
  "  bx r3\n"
  "kl_copier_end:\n"
  "  .text\n");
extern const unsigned char kl_copier[], kl_copier_end[];

static void say(const char *f, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); putchar('\n'); fflush(stdout); }
static int no(const char *f, ...) __attribute__((format(printf, 1, 2)));
static int no(const char *f, ...) { va_list a; va_start(a, f); printf("NO: "); vprintf(f, a); va_end(a); putchar('\n'); fflush(stdout); return 1; }

static uint32_t symbol(const char *name) {
  FILE *f = fopen("/proc/kallsyms", "r"); if (!f) return 0;
  char line[256], t[8], n[200]; unsigned long a; uint32_t got = 0;
  while (fgets(line, sizeof line, f)) if (sscanf(line, "%lx %7s %199s", &a, t, n) == 3 && !strcmp(n, name)) { got = (uint32_t)a; break; }
  fclose(f); return got;
}
// The RAM and where the kernel's code sits in it, from /proc/iomem.
static uint32_t ramFrom, ramTo, codeAt, usbAt;
static int iomem(void) {
  FILE *f = fopen("/proc/iomem", "r"); if (!f) return 0;
  char line[256]; unsigned long a, b; char what[200];
  while (fgets(line, sizeof line, f)) {
    if (sscanf(line, " %lx-%lx : %199[^\n]", &a, &b, what) != 3) continue;
    if (!strcmp(what, "System RAM") && !ramTo) { ramFrom = (uint32_t)a; ramTo = (uint32_t)b + 1; }
    if (!strcmp(what, "Kernel code") && !codeAt) codeAt = (uint32_t)a;
    if (!usbAt && strstr(what, "ci_hdrc") && b - a + 1 >= 0x200) usbAt = (uint32_t)a;     // the USB controller, if the kernel has one
  }
  fclose(f); return ramTo && codeAt;
}
static uint64_t physOf(int pm, void *v) {
  uint64_t e = 0; if (pread(pm, &e, 8, (off_t)((uintptr_t)v / PG) * 8) != 8) return 0;
  if (!(e >> 63 & 1)) return 0;
  return (e & ((1ull << 55) - 1)) * PG;
}

static unsigned char *img; static size_t isz;
static unsigned char *testTo;
static void landed(uint32_t a, uint32_t b, uint32_t c) {   // the copier's last jump, when tried in this program
  _exit(a != 0 || b != 0xffffffffu || c != 0 ? 3 : memcmp(testTo, img, isz) ? 4 : 0);
}

int main(int argc, char **argv) {
  if (argc < 3 || (strcmp(argv[1], "check") && strcmp(argv[1], "go"))) { printf("kload check <image> | kload go <image>\n"); return 2; }
  int go = !strcmp(argv[1], "go");

  // The image: Starnet's loader at 0 (a branch), "ECEC" at 0x40, the kernel from 0x2000.
  int fd = open(argv[2], O_RDONLY); struct stat st;
  if (fd < 0 || fstat(fd, &st)) return no("%s: %s", argv[2], strerror(errno));
  isz = (size_t)st.st_size;
  if (isz < 0x10000 || isz > 16u << 20) return no("%s is %zu bytes: not a kernel image", argv[2], isz);
  img = malloc(isz); if (!img || read(fd, img, isz) != (ssize_t)isz) return no("reading %s", argv[2]); close(fd);
  uint32_t w0, ecec; memcpy(&w0, img, 4); memcpy(&ecec, img + 0x40, 4);
  if ((w0 & 0xff000000u) != 0xea000000u || ecec != 0x43454345u) return no("%s does not start with Starnet's loader (word 0 %08x, at 0x40 %08x)", argv[2], w0, ecec);
  size_t pages = (isz + PG - 1) / PG, lists = (pages + PER_LIST - 1) / PER_LIST;
  say("image %s: %zu bytes, %zu pages, Starnet's loader at its start", argv[2], isz, pages);

  // The running kernel: where things are, and that the sums from its addresses to the RAM's are right.
  if (!iomem()) return no("no System RAM or Kernel code in /proc/iomem");
  uint32_t text = symbol("_text"), mr = symbol("machine_restart"), sr = symbol("soft_restart"), ban = symbol("linux_banner");
  if (!text || !mr || !sr || !ban) return no("/proc/kallsyms lacks _text, machine_restart, soft_restart or linux_banner (kptr_restrict?)");
  uint32_t off = text - codeAt;
#define PHYS(v) ((uint32_t)((v) - off))
  say("RAM %08x to %08x; kernel code at %08x for %08x; machine_restart %08x, soft_restart %08x; USB controller %s%08x", ramFrom, ramTo, codeAt, text, PHYS(mr), PHYS(sr), usbAt ? "at " : "none ", usbAt);
  if (TO < ramFrom || TO + isz > ramTo) return no("%08x to %08zx is not all RAM", TO, TO + isz);
  if (TO < KDEST + isz && KDEST < TO + isz) return no("where the image goes overlaps where the kernel goes");
  int mem = open("/dev/mem", O_RDWR | O_SYNC); if (mem < 0) return no("/dev/mem: %s", strerror(errno));
  char b8[9] = {0}; if (pread(mem, b8, 8, PHYS(ban)) != 8 || memcmp(b8, "Linux ve", 8)) return no("the kernel's banner is not at %08x: the sums are wrong", PHYS(ban));
  long pgsz = sysconf(_SC_PAGESIZE);
  volatile uint32_t *code = mmap(0, PG * 2, PROT_READ | PROT_WRITE, MAP_SHARED, mem, PHYS(mr) & ~(PG - 1));
  if (code == MAP_FAILED || pgsz != PG) return no("mapping machine_restart: %s", strerror(errno));
  volatile uint32_t *at = code + (PHYS(mr) & (PG - 1)) / 4;
  uint32_t was[3] = { at[0], at[1], at[2] };
  uint32_t srw = 0; if (pread(mem, &srw, 4, PHYS(sr)) != 4) return no("reading soft_restart");
  say("machine_restart starts %08x %08x %08x; soft_restart %08x", was[0], was[1], was[2], srw);
  int32_t rel = (int32_t)(sr - (mr + 4) - 8);
  if ((was[0] >> 28) != 0xe || (srw >> 28) != 0xe || rel & 3 || rel < -(1 << 25) || rel >= (1 << 25)) return no("not the ARM code expected there: nothing changed");

  // The pages: locked, and none where the image will be laid (so none is written over before it is read).
  int pm = open("/proc/self/pagemap", O_RDONLY); if (pm < 0) return no("/proc/self/pagemap: %s", strerror(errno));
  int cf = open("/proc/sys/vm/compact_unevictable_allowed", O_WRONLY); if (cf >= 0) { (void)!write(cf, "0\n", 2); close(cf); }
  size_t want = pages + lists + 1, have = 0, tried = 0, aside = 0;
  unsigned char **pv = calloc(want, sizeof *pv); uint32_t *pp = calloc(want, 4);
  while (have < want) {
    size_t n = want - have + 64; tried += n;
    if (tried > want * 4) return no("could not find %zu pages clear of %08x to %08zx", want, TO, TO + isz);
    unsigned char *m = mmap(0, n * PG, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE | MAP_LOCKED, -1, 0);
    if (m == MAP_FAILED) return no("%zu pages: %s", n, strerror(errno));
    for (size_t i = 0; i < n && have < want; i++) {
      unsigned char *v = m + i * PG; v[0] = 1;
      uint64_t p = physOf(pm, v);
      if (!p) return no("no physical address for a page (pagemap needs root)");
      if (p >= 1ull << 32) return no("a page above 4 GB");
      if (p + PG > TO && p < TO + isz) { aside++; continue; }      // kept locked, not used
      pv[have] = v; pp[have] = (uint32_t)p; have++;
    }
  }
  unsigned char *cp = pv[pages + lists]; uint32_t cpPhys = pp[pages + lists];
  memset(cp, 0, PG); memcpy(cp, kl_copier, (size_t)(kl_copier_end - kl_copier));
  if (kl_copier_end - kl_copier > 0x100) return no("the copier is too long");
  for (size_t i = 0; i < pages; i++) { size_t k = isz - i * PG < PG ? isz - i * PG : PG; memset(pv[i], 0, PG); memcpy(pv[i], img + i * PG, k); }
  for (size_t l = 0; l < lists; l++) {
    uint32_t *L = (uint32_t *)pv[pages + l]; memset(L, 0, PG);
    for (size_t j = 0; j < PER_LIST && l * PER_LIST + j < pages; j++) L[1 + j] = pp[l * PER_LIST + j];
    L[0] = l + 1 < lists ? pp[pages + l + 1] : 0;
  }
  uint32_t *hd = (uint32_t *)(cp + 0x100); hd[0] = TO; hd[1] = (uint32_t)pages; hd[2] = pp[pages]; hd[3] = TO;
  if (usbAt) { hd[4] = usbAt + 0x140; hd[5] = 2; }       // USBCMD, RST
  say("%zu pages locked (%zu more set aside as in the way); the copier at %08x, %zu bytes; the list from %08x", want, aside, cpPhys, (size_t)(kl_copier_end - kl_copier), pp[pages]);

  // Every page, as the copier will see it: read back by its physical address.
  static unsigned char rb[PG];
  for (size_t i = 0; i < want; i++) if (pread(mem, rb, PG, pp[i]) != PG || memcmp(rb, pv[i], PG)) return no("page %zu read back wrong at %08x: nothing changed", i, pp[i]);
  say("every page read back by its physical address: as written");

  // The copier itself, run here over the same list with this program's own addresses, in a child.
  {
    size_t tl = lists; unsigned char *t = mmap(0, (tl + 1) * PG + ((isz + PG - 1) & ~(size_t)(PG - 1)), PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (t == MAP_FAILED) return no("a test page: %s", strerror(errno));
    unsigned char *tc = t; testTo = t + (tl + 1) * PG;
    memcpy(tc, cp, PG);
    for (size_t l = 0; l < tl; l++) {
      uint32_t *L = (uint32_t *)(t + (l + 1) * PG);
      for (size_t j = 0; j < PER_LIST && l * PER_LIST + j < pages; j++) L[1 + j] = (uint32_t)(uintptr_t)pv[l * PER_LIST + j];
      L[0] = l + 1 < tl ? (uint32_t)(uintptr_t)(t + (l + 2) * PG) : 0;
    }
    uint32_t *th = (uint32_t *)(tc + 0x100); th[4] = th[5] = 0; th[0] = (uint32_t)(uintptr_t)testTo; th[1] = (uint32_t)pages; th[2] = (uint32_t)(uintptr_t)(t + PG); th[3] = (uint32_t)(uintptr_t)landed;
    __builtin___clear_cache((char *)tc, (char *)tc + PG);
    pid_t c = fork();
    if (c == 0) { ((void (*)(void *))(uintptr_t)tc)(tc); _exit(5); }
    int s = 0; waitpid(c, &s, 0);
    if (!WIFEXITED(s) || WEXITSTATUS(s)) return no("the copier, tried here, failed (%s %d): nothing changed", WIFEXITED(s) ? "exit" : "signal", WIFEXITED(s) ? WEXITSTATUS(s) : WTERMSIG(s));
    say("the copier, tried here over the same list: the image came out whole, and it started where it should");
  }
  if (!go) { say("CHECKED: all ready; nothing was changed (kload go to start it)"); return 0; }

  // The switch: machine_restart becomes "r0 = the copier's page; b soft_restart", the page's address after it.
  for (size_t i = 0; i < want; i++) if (physOf(pm, pv[i]) != pp[i]) return no("a page moved: nothing changed, try again");
  at[2] = cpPhys; at[1] = 0xea000000u | ((uint32_t)rel >> 2 & 0x00ffffffu); at[0] = 0xe59f0000u;   // ldr r0, [pc]
  __sync_synchronize();
  if (at[0] != 0xe59f0000u || at[2] != cpPhys) { at[0] = was[0]; at[1] = was[1]; at[2] = was[2]; return no("the switch did not hold: put back"); }
  say("SWITCHED: machine_restart now starts the copier at %08x. Restarting into the new kernel; the cable goes, and comes back from it", cpPhys);
  sync(); usleep(300000);
  reboot(RB_AUTOBOOT);
  int e = errno; at[0] = was[0]; at[1] = was[1]; at[2] = was[2];
  return no("reboot: %s (the switch was put back)", strerror(e));
}
