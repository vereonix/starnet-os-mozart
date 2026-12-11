// What each look is for was set by Vereonix, 10 Dec: red and green together are solid yellow, the battery speaks only
// from 25% (yellow, red from 15%), green full only with a charger.
// The phone's one light (1 Dec 2026, Vereonix: "the single light on the front upper left of the device, it
// shows red when battery low, green when charged ... good to indicate when got messages/alerts, if
// mic is listening etc with different colour and flash patterns").
// Two lamps in one, red and green. Only the six looks a sister phone's own light chip can do by
// itself are used (HTC HD2, leds-microp.c: green steady, slow, fast; amber steady, fast), and one pair:
// an alert is both at once, which on the Mozart mixes to solid yellow (Vereonix, 10 Dec; the HD2 can only show
// one of them). The flashing is the kernel's timer, not
// ours, so the phone can be asleep while it blinks. Taking turns is ours, twice a second: two timers
// of the kernel's fell into step and lit both (found by sound-test.mjs, 1 Dec).
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "sound.h"

const char *LIGHT_NAME[L_N] = { "NOTHING", "BATTERY FULL", "BATTERY LOW", "BATTERY CRITICAL", "ODIN IS THINKING", "ODIN ANSWERED", "AN ALERT", "MICROPHONE IS ON", "TAKING AN UPDATE" };
const char *LIGHT_LOOK[L_N] = { "Off", "GREEN, STEADY", "YELLOW, STEADY", "RED, STEADY", "GREEN, FAST", "GREEN, SLOW", "YELLOW/GREEN, FLASHING", "RED, FAST", "RED/YELLOW FLICKER" };
enum { OFF, STEADY, SLOW, FAST, ONES, FLICKER };      // ONES is the chip's own 1 s on, 1 s off (an alert: red so, green held); FLICKER is ours
// Every change of a lamp is a message on the bus touch, the charger and the tilt sensor share. Ten a second brought
// bus errors (16 in 30 s of flicker, none quiet: measured on the Mozart, 11 Dec), so ours are about three a second.
static const struct { int r, g; } LOOK[L_N] = { { OFF, OFF }, { OFF, STEADY }, { STEADY, STEADY }, { STEADY, OFF }, { OFF, FAST }, { OFF, SLOW }, { ONES, STEADY }, { FAST, OFF }, { STEADY, FLICKER } };
static const struct { int on, off; } BEAT[] = { { 0, 0 }, { 0, 0 }, { 400, 1600 }, { 300, 300 }, { 1000, 1000 } };
static char dir[2][96]; static int have, now = -1, max[2];
static long long turnAt; static int turn;

static long long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static int put(int i, const char *file, const char *v) {
  char p[128]; snprintf(p, sizeof p, "%s/%s", dir[i], file); int f = open(p, O_WRONLY | O_CLOEXEC); if (f < 0) return -1;
  int n = write(f, v, strlen(v)); close(f); return n < 0 ? -1 : 0;
}
static void num(int i, const char *file, int v) { char b[16]; snprintf(b, sizeof b, "%d", v); put(i, file, b); }
static void lamp(int i, int how) {
  if (!dir[i][0]) return;
  if ((how == SLOW || how == FAST || how == ONES) && !put(i, "trigger", "timer")) { num(i, "delay_on", BEAT[how].on); num(i, "delay_off", BEAT[how].off); return; }
  put(i, "trigger", "none"); num(i, "brightness", how ? max[i] : 0);      // no timer there: steady rather than dark
}
int light_start(void) {
  DIR *d = opendir("/sys/class/leds"); if (!d) return 0;
  for (struct dirent *e; (e = readdir(d));) {
    int i = strstr(e->d_name, "green") ? 1 : strstr(e->d_name, "amber") || !strncmp(e->d_name, "red", 3) || strstr(e->d_name, ":red") ? 0 : -1; if (i < 0 || dir[i][0]) continue;
    snprintf(dir[i], sizeof dir[i], "/sys/class/leds/%.60s", e->d_name);
    char p[128], b[16] = ""; snprintf(p, sizeof p, "%s/max_brightness", dir[i]); int f = open(p, O_RDONLY | O_CLOEXEC); max[i] = 255;
    if (f >= 0) { int v = 0; if (read(f, b, sizeof b - 1) > 0 && sscanf(b, "%d", &v) == 1 && v > 0) max[i] = v; close(f); }
    have = 1;
  }
  int p = open("/sys/module/microp_led_ctrl/parameters/amber_slow", O_WRONLY | O_CLOEXEC); if (p >= 0) { (void)!write(p, "5", 1); close(p); }      // the red lamp's slow beat is the chip's look 5
  closedir(d); light_set(L_NONE); return have;
}
static int held = -1; static long long heldTo;      // a look set by hand (the cable's `light`), over what the phone would say
void light_hold(int w) { held = w >= 0 && w < L_N ? w : -1; heldTo = ms() + 600000; }
int light_set(int w) {
  if (held >= 0 && ms() < heldTo) w = held;
  if (w != now) {
    now = w; turnAt = 0; lamp(1, OFF); lamp(0, OFF);      // both dark first, so a mix is never shown
    if (LOOK[w].g == FLICKER) { lamp(0, STEADY); turnAt = ms(); turn = 0; } else { if (LOOK[w].r) lamp(0, LOOK[w].r); if (LOOK[w].g) lamp(1, LOOK[w].g); }
    if (have) dprintf(2, "LIGHT %s\n", LIGHT_LOOK[w]);
  }
  return light_tick();
}
int light_tick(void) {
  if (!turnAt) return -1;
  long long left = turnAt - ms(); if (left > 0) return (int)left;
  // only the update flicker comes here, a modem at work (Vereonix, 10 Dec): red held, green on and off unevenly
  turn = !turn; num(1, "brightness", turn ? max[1] : 0); int next = 150 + rand() % 300; turnAt = ms() + next; return next;
}
