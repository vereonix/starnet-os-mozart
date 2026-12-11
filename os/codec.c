// The Mozart's speaker (10 Dec; Vereonix: "try on device, add simple sublt sound effects to buttons/options"). Its kernel has
// no sound driver, but the sound chip (TI, the TLV320AIC3254 kind) makes tones of its own: set up over SPI, then told a
// pitch and a length. No sound data is sent, so Starnet OS's tunes play and speech cannot. Everything by hand through
// /dev/mem, found with handset/sound/codec.c (Handset 10, "Sound").
// SPI: 17 clock, 18 out, 19 in, 20 the chip's select. They are the screen's bus too (select 21, backlight.c), so
// spi_lock is held and the pins put back after each use. 33 and 157 are the amplifiers. 142 to 145 are the chip's own
// clock pins once it runs: this side only listens there.
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "backlight.h"
#include "codec.h"

#define CLK 17
#define MOSI 18
#define MISO 19
#define CS 20
#define PANEL_CS 21
#define BIT_(p) (1u << ((p) - 16))
#define MINE (BIT_(CLK) | BIT_(MOSI) | BIT_(MISO) | BIT_(CS) | BIT_(PANEL_CS))
#define R(b, o) (*(volatile uint32_t *)((b) + (o)))
#define TLMM_PAGE 0x410
#define TLMM_CONFIG 0x414
#define TLMM_OWNER 0x504
#define GAIN_DB 18         // the output drivers; how loud a sound is comes from the tone's own level

static volatile uint8_t *tlmm, *gpio1, *gpio2;
static int state, awake;

int codec_here(void) {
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
  uint8_t *a = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0xa9000000);
  uint8_t *b = mmap(0, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, m, 0xa9100000);
  close(m);
  if (t == MAP_FAILED || a == MAP_FAILED || b == MAP_FAILED) return 0;
  tlmm = t; gpio1 = a + 0x800; gpio2 = b + 0xc00;
  state = 1;
  return 1;
}
static void bits(volatile uint8_t *base, int off, uint32_t mask, uint32_t val) {
  R(base, off) = (R(base, off) & ~mask) | (val & mask);
  __sync_synchronize();
}
static void short_wait(void) { for (volatile int i = 0; i < 60; i++) {} }
static void pin(int p, int v) { bits(gpio2, 0x00, BIT_(p), v ? ~0u : 0); short_wait(); }
static uint32_t cfg_get(int p) { R(tlmm, TLMM_PAGE) = p; __sync_synchronize(); return R(tlmm, TLMM_CONFIG); }
static void cfg_set(int p, uint32_t v) { R(tlmm, TLMM_PAGE) = p; __sync_synchronize(); R(tlmm, TLMM_CONFIG) = v; __sync_synchronize(); }

// one register: SPI mode 1, the register and a 0 for writing, then the value
static void reg(int r, int v) {
  unsigned w = (unsigned)(r << 1) << 8 | (v & 0xff);
  pin(CS, 0);
  for (int i = 15; i >= 0; i--) { pin(MOSI, (w >> i) & 1); pin(CLK, 1); pin(CLK, 0); }
  pin(CS, 1);
}
static void writes(const unsigned char (*w)[2], int n) {
  static const int pins[5] = { CLK, MOSI, MISO, CS, PANEL_CS };
  pthread_mutex_lock(&spi_lock);
  uint32_t owner = R(tlmm, TLMM_OWNER), oe = R(gpio2, 0x08), out = R(gpio2, 0x00), cfg[5];
  for (int i = 0; i < 5; i++) cfg[i] = cfg_get(pins[i]);
  bits(tlmm, TLMM_OWNER, MINE, MINE);
  bits(gpio2, 0x00, MINE, BIT_(CS) | BIT_(PANEL_CS));      // both selects off, clock low, before the pins are handed over
  bits(gpio2, 0x08, MINE, MINE & ~BIT_(MISO));
  for (int i = 0; i < 5; i++) cfg_set(pins[i], 2 << 6);    // plain GPIO, no pull, 6 mA
  usleep(10);
  for (int i = 0; i < n; i++) { reg(w[i][0], w[i][1]); if (w[i][0] == 1 && w[i][1] == 1) usleep(2000); }
  for (int i = 0; i < 5; i++) cfg_set(pins[i], cfg[i]);
  bits(gpio2, 0x00, MINE, out);
  bits(gpio2, 0x08, MINE, oe);
  bits(tlmm, TLMM_OWNER, MINE, owner);
  pthread_mutex_unlock(&spi_lock);
}
#define WRITES(t) writes(t, sizeof t / sizeof *t)
static void amps(int on) {
  bits(gpio2, 0x00, BIT_(33), on ? ~0u : 0);
  bits(gpio1, 0x18, 1u << (157 - 153), on ? ~0u : 0);
}
static void wake_(void) {
  bits(gpio1, 0x34, 0xfu << (142 - 122), 0);               // 142 to 145: inputs, before the chip drives them
  static const unsigned char UP[][2] = {
    {0,0}, {1,1}, {0,1}, {1,8}, {2,0x21}, {0x7b,1}, {0x0a,0x3b},
    // the clock tree of the ROM's own scripts, then processing block 25, which has the tone generator
    {0,0}, {4,3}, {5,0x91}, {6,5}, {7,4}, {8,0xb0}, {0x0b,0x82}, {0x0c,0x88}, {0x0d,0}, {0x0e,0x80}, {0x3c,0x19},
    // the outputs: right the opposite of left, as the speaker's amplifier takes the difference
    {0,1}, {0x14,0x25}, {0x0c,8}, {0x0d,0x10}, {0x0e,0x10}, {0x0f,8}, {0x09,0x3c},
    {0x10,GAIN_DB}, {0x11,GAIN_DB}, {0x12,GAIN_DB}, {0x13,GAIN_DB},
    // the DACs on at 0 dB, and the chip as the clock's master (without it a tone never ends)
    {0,0}, {0x3f,0xd6}, {0x41,0}, {0x42,0}, {0x40,0}, {0x1b,0x0c}, {0x1d,1}, {0x1e,0x84} };
  WRITES(UP);
  usleep(60000);
  amps(1);
  usleep(20000);
  awake = 1;
}
void codec_note(int hz, int ms, int quieter) {
  if (!codec_here()) return;
  if (!awake) wake_();
  double a = 6.283185307179586 * hz / 48000;
  int s = (int)(sin(a) * 32767), c = (int)(cos(a) * 32767), len = ms * 48;
  quieter = quieter < 0 ? 0 : quieter > 63 ? 63 : quieter;
  const unsigned char T[][2] = { {0,0}, {0x49,len >> 16}, {0x4a,len >> 8}, {0x4b,len}, {0x4c,s >> 8}, {0x4d,s},
    {0x4e,c >> 8}, {0x4f,c}, {0x48,0x40 | quieter}, {0x47,0x80 | quieter} };
  WRITES(T);
  usleep(ms * 1000 + 4000);                                // a tone cannot be changed while it sounds
}
void codec_rest(void) {
  if (!awake) return;
  amps(0);
  usleep(10000);
  static const unsigned char DOWN[][2] = { {0,0}, {0x1b,0}, {1,1} };
  WRITES(DOWN);
  awake = 0;
}
