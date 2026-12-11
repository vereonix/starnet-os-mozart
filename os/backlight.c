// The Mozart's backlight, off and on (10 Dec; Vereonix: "the device screen doesn't turn off when locked, the screen is on,
// is just black"). The kernel has no backlight driver for it: the light is the panel's own, told by a command over its SPI
// pins (read from the ROM's dcINONE_MIT043MA01.dll: 51 <level>, then 53 24 for on; 53 00 for off), 9 bit words, the first
// bit saying command or data. The pins are driven by hand through /dev/mem: 17 clock, 18 data, 21 select. Their setup is
// put back after each use, our own bits only, as the kernel has other pins in the same registers.
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "backlight.h"

#define CLK 17
#define MOSI 18
#define CS 21
#define BIT_(p) (1u << ((p) - 16))
#define MINE (BIT_(CLK) | BIT_(MOSI) | BIT_(CS))
#define R(b, o) (*(volatile uint32_t *)((b) + (o)))
#define TLMM_PAGE 0x410    // which pin TLMM_CONFIG speaks of
#define TLMM_CONFIG 0x414
#define TLMM_OWNER 0x504   // a set bit: the pin is this side's
#define OUT_ 0x00
#define OE 0x08

static volatile uint8_t *tlmm, *gpio;
static int state;          // 0 not looked at yet, 1 ready, -1 not for this device
pthread_mutex_t spi_lock = PTHREAD_MUTEX_INITIALIZER;

static int ready(void) {
  if (state) return state > 0;
  state = -1;
  char c[64] = "";
  int f = open("/proc/device-tree/compatible", O_RDONLY);
  if (f < 0) return 0;
  ssize_t n = read(f, c, sizeof c - 1); close(f);
  if (n <= 0 || strcmp(c, "htc,mozart")) return 0;
  int m = open("/dev/mem", O_RDWR | O_SYNC);
  if (m < 0) return 0;
  uint8_t *t = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0xa8f00000);
  uint8_t *g = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0xa9100000);
  close(m);
  if (t == MAP_FAILED || g == MAP_FAILED) return 0;
  tlmm = t; gpio = g + 0xc00;
  state = 1;
  return 1;
}
static void bits(volatile uint8_t *base, int off, uint32_t mask, uint32_t val) {
  R(base, off) = (R(base, off) & ~mask) | (val & mask);
  __sync_synchronize();
}
static void pin(int p, int v) { bits(gpio, OUT_, BIT_(p), v ? ~0u : 0); usleep(2); }
static uint32_t cfg_get(int p) { R(tlmm, TLMM_PAGE) = p; __sync_synchronize(); return R(tlmm, TLMM_CONFIG); }
static void cfg_set(int p, uint32_t v) { R(tlmm, TLMM_PAGE) = p; __sync_synchronize(); R(tlmm, TLMM_CONFIG) = v; __sync_synchronize(); }
static void word9(int isdata, unsigned byte) {
  unsigned w = (isdata ? 0x100 : 0) | (byte & 0xff);
  pin(CS, 0);
  for (int i = 8; i >= 0; i--) { pin(MOSI, (w >> i) & 1); pin(CLK, 1); pin(CLK, 0); }
  pin(CS, 1);
}

int panel_light(int on) {
  static const int pins[3] = { CLK, MOSI, CS };
  if (!ready()) return 0;
  pthread_mutex_lock(&spi_lock);
  uint32_t owner = R(tlmm, TLMM_OWNER), oe = R(gpio, OE), out = R(gpio, OUT_), cfg[3];
  for (int i = 0; i < 3; i++) cfg[i] = cfg_get(pins[i]);
  bits(tlmm, TLMM_OWNER, MINE, MINE);
  bits(gpio, OUT_, MINE, BIT_(CS));              // select high, clock low before the pins are handed over: no stray edge
  bits(gpio, OE, MINE, MINE);
  for (int i = 0; i < 3; i++) cfg_set(pins[i], 2 << 6);   // plain GPIO, no pull, 6 mA
  usleep(10);
  if (on) { word9(0, 0x51); word9(1, 0xff); }
  word9(0, 0x53); word9(1, on ? 0x24 : 0x00);
  for (int i = 0; i < 3; i++) cfg_set(pins[i], cfg[i]);
  bits(gpio, OUT_, MINE, out);
  bits(gpio, OE, MINE, oe);
  bits(tlmm, TLMM_OWNER, MINE, owner);
  pthread_mutex_unlock(&spi_lock);
  return 1;
}

// The side keys (11 Dec; Vereonix: "he physical volume buttons do nothing"). The kernel's gpio-keys sets no pull on their pins,
// and a start can leave them with none: each then reads low, as if held, and no press is ever heard. Seen on 14.0 and
// proved there by hand: pins 41 and 94 read low until given a pull-up. 151 and 152 (the camera) read low the same way.
// Pins 16 to 42 are set in the second block, the rest in the first. The kernel's tree is the proper place, at its next build.
void keys_pull(void) {
  static const int pins[4] = { 41, 94, 151, 152 };
  if (!ready()) return;
  int m = open("/dev/mem", O_RDWR | O_SYNC); if (m < 0) return;
  uint8_t *first = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0xa8e00000); close(m);
  if (first == MAP_FAILED) return;
  pthread_mutex_lock(&spi_lock);
  for (int i = 0; i < 4; i++) {
    int p = pins[i]; volatile uint8_t *b = p >= 16 && p <= 42 ? tlmm : first; int at = p >= 16 && p <= 42 ? TLMM_PAGE : 0x40;
    R(b, at) = p; __sync_synchronize(); R(b, at + 4) = 3 << 6 | 3; __sync_synchronize();      // 8 mA, pull-up, plain GPIO
  }
  pthread_mutex_unlock(&spi_lock);
  munmap(first, 0x1000);
}
