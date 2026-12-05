// The phone's one light (1 Dec 2026, Vereonix: "the single light on the front upper left of the device, it
// shows red when battery low, green when charged ... good to indicate when got messages/alerts, if
// mic is listening etc with different colour and flash patterns").
// Two lamps in one, red and green. Only the six looks a sister phone's own light chip can do by
// itself are used (HTC HD2, leds-microp.c: green steady, slow, fast; amber steady, fast; one then the
// other), never both at once: there it is one or the other. The flashing is the kernel's timer, not
// ours, so the phone can be asleep while it blinks. Taking turns is ours, twice a second: two timers
// of the kernel's fell into step and lit both (found by sound-test.mjs, 1 Dec).
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "sound.h"

const char *LIGHT_NAME[L_N] = { "NOTHING", "BATTERY FULL", "CHARGING OR LOW", "ODIN IS THINKING", "ODIN ANSWERED", "AN ALERT", "MICROPHONE IS ON" };
const char *LIGHT_LOOK[L_N] = { "Off", "GREEN, STEADY", "RED, STEADY", "GREEN, FAST", "GREEN, SLOW", "RED THEN GREEN", "RED, FAST" };
enum { OFF, STEADY, SLOW, FAST, TURNS };
static const struct { int r, g; } LOOK[L_N] = { { OFF, OFF }, { OFF, STEADY }, { STEADY, OFF }, { OFF, FAST }, { OFF, SLOW }, { TURNS, TURNS }, { FAST, OFF } };
static const struct { int on, off; } BEAT[] = { { 0, 0 }, { 0, 0 }, { 400, 1600 }, { 150, 150 }, { 0, 0 } };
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
  if ((how == SLOW || how == FAST) && !put(i, "trigger", "timer")) { num(i, "delay_on", BEAT[how].on); num(i, "delay_off", BEAT[how].off); return; }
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
  closedir(d); light_set(L_NONE); return have;
}
int light_set(int w) {
  if (w != now) {
    now = w; turnAt = 0; lamp(1, OFF); lamp(0, OFF);      // both dark first, so a mix is never shown
    if (LOOK[w].r == TURNS) { turnAt = ms(); turn = 1; } else { if (LOOK[w].r) lamp(0, LOOK[w].r); if (LOOK[w].g) lamp(1, LOOK[w].g); }
    if (have) dprintf(2, "LIGHT %s\n", LIGHT_LOOK[w]);
  }
  return light_tick();
}
int light_tick(void) {
  if (!turnAt) return -1;
  long long left = turnAt - ms(); if (left > 0) return (int)left;
  num(turn, "brightness", 0); turn = !turn; num(turn, "brightness", max[turn]);
  turnAt = ms() + 500; return 500;
}
