// Starnet OS, SOS for short, for the handset (1 Dec 2026; the Station is the web view, this is the phone's own system). The whole system is this one program: the kernel
// starts it as /init, it brings the machine up, draws the screen, reads the keys and talks to
// the station on the NAS. No other process, no libraries beyond a static libc, nothing on disk.
// Vereonix: "as lightweight and bloat free as possible, our own lil' platform".
// Budget: every buffer is fixed and static. Nothing is allocated while it runs.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include "font.h"
#include "wifi.h"
#include "sound.h"
#include "cable.h"

enum { W = 480, H = 800 };
typedef uint16_t px;                       // RGB565, the phone's own format
#define RGB(r, g, b) (px)((((r) & 0xf8) << 8) | (((g) & 0xfc) << 3) | ((b) >> 3))
static const px BG = RGB(6, 10, 20), PANEL = RGB(16, 26, 44), EDGE = RGB(52, 78, 120), INK = RGB(236, 244, 255),
  DIM = RGB(140, 160, 190), ACC = RGB(62, 224, 200), BLUE = RGB(98, 160, 255), WARN = RGB(255, 190, 60), BAD = RGB(255, 96, 96);
static px scr[W * H];
static int clipTop = 0, clipBot = H;

// Each line to the console, and kept for the cable's "oslog" (5 Dec, cable.c): on the phone the console is the USB line itself.
static void logf_(const char *f, ...) {
  char b[512]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a); if (n < 0) return;
  if (n >= (int)sizeof b) { n = sizeof b - 1; b[n - 1] = '\n'; }
  (void)!write(2, b, n); cable_note(b, n);
}
static long long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }

// ---- which Starnet OS this is ----------------------------------------------------------------
// Vereonix, 8 Dec: "start versioning the kernal/OS on the device so on the lock screen I can see what version we're on. Have it
// live update also while temp stuff is loaded on to the device for testing, use another colour for temp maybe, and show a
// date/time added for temp versioning". A version is a kernel built for the phone, with this program inside it as /init:
// kbuild.mjs gives each kernel build the next number and kernel-in.sh lays it in the image as /etc/starnet/release (the
// number, then when it was made, the build PC's time). The sandbox's images say SANDBOX there. Run from anywhere but /init, this
// is a TEST, put on over the cable by phone.mjs update, which writes when beside it (<program>.added); the next start
// runs the image's own /init again. SOS_BUILT is when build.mjs built this program, YYYYMMDDHHMM (the compiler refuses
// __DATE__). All read once at the start, before the cable can ask; a new test build is a new process, so it shows at once.
// The numbers (Vereonix, 8 Dec, seeing the first test on the phone: "we need a versioning name/number system, i can see change on
// the phone, but i've no idea what version this is"): a flashed image is SOS <n>.0; each test update puts over it is the
// next SOS <n>.1, <n>.2 ..., numbered by phone.mjs update (kept in kernel/versions.json) and written on the .added
// file's second line; over an image from before the numbers, 0.1, 0.2. The sandbox's are SOS SANDBOX, and its tests unnumbered.
#ifndef SOS_BUILT
#define SOS_BUILT 0
#endif
#define STR_(x) #x
#define STR(x) STR_(x)
static const px TEMP = RGB(214, 140, 255);                       // a test build's colour: nothing else is drawn in it
static char verName[24], verMade[24], verBuilt[24], verAdded[24], verNum[16], verExe[96], verLine[2][48]; static int verTest;
// "2026-12-08 18:42" or "202612081842" as "8 DEC 18:42"; "" when it is neither
static void dayTime(const char *s, char *o, int n) {
  static const char *MON[12] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" }; int y, mo, d, h, mi;
  *o = 0; if (sscanf(s, "%4d-%2d-%2d %2d:%2d", &y, &mo, &d, &h, &mi) != 5 && sscanf(s, "%4d%2d%2d%2d%2d", &y, &mo, &d, &h, &mi) != 5) return;
  if (y > 2000 && mo >= 1 && mo <= 12 && d >= 1 && d <= 31) snprintf(o, n, "%d %s %02d:%02d", d, MON[mo - 1], h, mi);
}
static int readSmall(const char *p, char *o, int max) { int f = open(p, O_RDONLY | O_CLOEXEC), n = 0; if (f >= 0) { n = read(f, o, max - 1); close(f); } if (n < 0) n = 0; o[n] = 0; return n; }
static void versionLook(void) {
  char b[96], on[40]; readSmall("/etc/starnet/release", b, sizeof b);
  char *nl = strchr(b, '\n'); if (nl) { *nl = 0; dayTime(nl + 1, verMade, sizeof verMade); }
  snprintf(verName, sizeof verName, "%.20s", b); for (char *q = verName; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32; else if (*q < 32 || *q > 126) *q = 0;
  dayTime(STR(SOS_BUILT), verBuilt, sizeof verBuilt);
  ssize_t e = readlink("/proc/self/exe", verExe, sizeof verExe - 8); verExe[e > 0 ? e : 0] = 0;
  verTest = e > 0 && strcmp(verExe, "/init");
  int numbered = verName[0] >= '0' && verName[0] <= '9';
  if (numbered) snprintf(on, sizeof on, "SOS %s.0", verName); else if (verName[0]) snprintf(on, sizeof on, "SOS %s", verName); else snprintf(on, sizeof on, "SOS");
  if (verTest) {
    char p[112]; snprintf(p, sizeof p, "%s.added", verExe); readSmall(p, b, sizeof b);
    char nb[16] = ""; if (sscanf(b, "%*s %*s %15s", nb) == 1) { int k = 0; while (k < (int)sizeof verNum - 1 && ((nb[k] >= '0' && nb[k] <= '9') || nb[k] == '.')) { verNum[k] = nb[k]; k++; } verNum[k] = 0; }   // "YYYY-MM-DD HH:MM <n>.<t>", one line
    dayTime(b, verAdded, sizeof verAdded);
    if (verNum[0]) snprintf(verLine[0], sizeof verLine[0], "SOS %s TEST", verNum);
    else if (verName[0] && !numbered) snprintf(verLine[0], sizeof verLine[0], "%s TEST", on);
    else snprintf(verLine[0], sizeof verLine[0], "SOS TEST BUILD");
    if (verAdded[0] && verBuilt[0]) snprintf(verLine[1], sizeof verLine[1], "ADDED %s, BUILT %s", verAdded, verBuilt);
    else if (verAdded[0] || verBuilt[0]) snprintf(verLine[1], sizeof verLine[1], "%s %s", verAdded[0] ? "ADDED" : "BUILT", verAdded[0] ? verAdded : verBuilt);
  } else if (verMade[0]) snprintf(verLine[0], sizeof verLine[0], "%s, %s", on, verMade);
  else if (verBuilt[0]) snprintf(verLine[0], sizeof verLine[0], "%s, BUILT %s", on, verBuilt);
  else snprintf(verLine[0], sizeof verLine[0], "%s", on);
  logf_("VERSION %s%s%s, the program %s built %s\n", verLine[0], verLine[1][0] ? "; " : "", verLine[1], verExe[0] ? verExe : "?", verBuilt[0] ? verBuilt : "?");
}
// For the cable's hello (cable.h): the lock screen's line or two, and what they rest on.
int os_version(char *o, int max) {
  return snprintf(o, max, "%s%s%s (%s; release %s, made %s; this program %s, built %s%s%s)", verLine[0], verLine[1][0] ? "; " : "", verLine[1], verTest ? "a test" : "as flashed",      // phone.mjs update reads "release <name>,"
    verName[0] ? verName : "none", verMade[0] ? verMade : "?", verExe[0] ? verExe : "?", verBuilt[0] ? verBuilt : "?", verTest ? ", added " : "", verTest ? verAdded[0] ? verAdded : "?" : "");
}

// ---- drawing ---------------------------------------------------------------------------
static void box(int x, int y, int w, int h, px c) {
  if (x < 0) { w += x; x = 0; }
  if (y < clipTop) { h -= clipTop - y; y = clipTop; }
  if (x + w > W) w = W - x;
  if (y + h > clipBot) h = clipBot - y;
  for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) scr[(y + j) * W + x + i] = c;
}
static void frame(int x, int y, int w, int h, px fill, px edge) { box(x, y, w, h, edge); box(x + 3, y + 3, w - 6, h - 6, fill); }
static void glyph(int x, int y, unsigned char ch, int s, px c) {
  if (ch < 32 || ch > 126) ch = '?';
  const unsigned char *g = FONT[ch - 32];
  for (int i = 0; i < 5; i++) for (int j = 0; j < 8; j++) if (g[i] >> j & 1) box(x + i * s, y + j * s, s, s, c);
}
static void textn(int x, int y, const char *t, int n, int s, px c) { for (int i = 0; i < n && t[i]; i++) glyph(x + i * 6 * s, y, (unsigned char)t[i], s, c); }
static void text(int x, int y, const char *t, int s, px c) { textn(x, y, t, 9999, s, c); }
static int tw(const char *t, int s) { return (int)strlen(t) * 6 * s - s; }
static void mid(int x, int w, int y, const char *t, int s, px c) { text(x + (w - tw(t, s)) / 2, y, t, s, c); }
// Words wrapped to a width. draw 0 only measures. Returns the height used.
static int wrap(int x, int y, int w, const char *t, int s, px c, int draw) {
  int cols = w / (6 * s), y0 = y;
  while (*t) {
    int n = 0, cut = 0;
    while (t[n] && t[n] != '\n' && n < cols) { if (t[n] == ' ') cut = n; n++; }
    if (t[n] && t[n] != '\n' && t[n] != ' ' && cut) n = cut;
    if (draw && y > clipTop - 9 * s && y < clipBot) textn(x, y, t, n, s, c);
    y += 9 * s; t += n;
    if (*t == '\n' || *t == ' ') t++;
  }
  return y - y0;
}

// ---- what the station said ---------------------------------------------------------------
enum { NETBUF = 24576 };
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv;
static int awaiting, replied;              // a message of his that Odin has not answered; 1 he has, 2 he could not
static char viewId[96], view[8192]; static int viewOpen, viewState;      // a full page of the station's: 0 asking, 1 here, 2 not got
static char viewBack[8][96]; static int viewBackN, viewBackAt[8];        // the pages tapped through to get here and how far down each was (3 Dec), for BACK
static char face[NETBUF], chat[NETBUF];    // the last good answers, plain lines
static char netWhy[64] = "starting";
static int linkUp, wantNow, screenOn = 1, chatOpen, sending;
static char outText[512], sendErr[128]; static int giveBack;   // giveBack: a failed message goes back in the box
// What the phone remembers of his choices: the second block of the settings device (the first is the WiFi's).
static struct { char magic[9]; int vol, lastVol, offCheck; long long seen; unsigned sum; } set = { "STARSET1", 6, 6, 1, -1, 0 };
static unsigned setSum(void) { unsigned s = 2166136261u; const unsigned char *p = (void *)&set; for (unsigned i = 0; i < (unsigned)((char *)&set.sum - (char *)&set); i++) s = (s ^ p[i]) * 16777619u; return s; }
// Where the two blocks live (2 Dec): the sandbox's /dev/vda from its start, or on the phone what the kernel line names,
// starnet.store=/dev/mmcblk0:-1048576 (the card's last MB), read by storeArgs() before anything is recalled.
char store_path[64] = "/dev/vda"; long long store_at;
// What each button does (Vereonix, 2 Dec: "don't hard code any buttons to do anything, have the camera button do the locking
// was an example"). Every key has a job when pressed and one when held, chosen on the BUTTONS page and kept here, in the
// same block from byte 256 with its own check, so a block saved before them still reads (its keys as they came).
enum { K_UP, K_DN, K_PWR, K_HALF, K_CAM, K_BACK, K_START, K_SEARCH, K_N };
enum { A_NONE, A_SCREEN, A_HOME, A_BACK, A_ODIN, A_VOLUP, A_VOLDN, A_SILENT, A_PCS, A_JOBS, A_NEEDS, A_SHADE, A_POWER, A_N };
static const char *ALONG[A_N] = { "NOTHING", "SCREEN OFF AND ON", "HOME", "BACK", "ODIN", "VOLUME UP", "VOLUME DOWN", "SILENT ON AND OFF", "COMPUTERS", "JOBS", "WHAT NEEDS ME", "PULL-DOWN BAR", "POWER MENU" };
static const char *ASHORT[A_N] = { "-", "SCREEN", "HOME", "BACK", "ODIN", "VOLUME UP", "VOLUME DOWN", "SILENT", "COMPUTERS", "JOBS", "NEEDS ME", "PULL-DOWN", "POWER MENU" };
static const unsigned char PRESS0[K_N] = { A_VOLUP, A_VOLDN, A_SCREEN, A_NONE, A_PCS, A_BACK, A_HOME, A_ODIN }, HOLD0[K_N] = { 0, 0, A_POWER, 0, 0, 0, 0, 0 };
static struct { char magic[8]; unsigned char press[K_N], hold[K_N]; unsigned sum; } km = { { 'S', 'T', 'A', 'R', 'K', 'E', 'Y', '1' } };
static unsigned kmSum(void) { unsigned s = 2166136261u; const unsigned char *p = (void *)&km; for (unsigned i = 0; i < (unsigned)((char *)&km.sum - (char *)&km); i++) s = (s ^ p[i]) * 16777619u; return s; }
static void keysAsCame(void) { memcpy(km.press, PRESS0, K_N); memcpy(km.hold, HOLD0, K_N); }
// The one rule: a side key (the touch keys are dead while the screen is off) must turn the screen on, or nothing could wake it.
static int wakes(int a) { return a == A_SCREEN || a == A_POWER; }
static int mapOk(const unsigned char *p, const unsigned char *h) { for (int k = 0; k <= K_CAM; k++) if (wakes(p[k]) || wakes(h[k])) return 1; return 0; }
// Which way up the screen is drawn (3 Dec; Vereonix: "the HTC mozart is actually better to use upside down, the physical face
// buttons being at the top mean its easier for thumb to reach, the camera button is then by my index finger, microfone is on
// top", and "a system setting to set the default "upright" oriention for when "auto-rotate" is off"). AUTO-ROTATE turns the
// screen with the phone where a tilt sensor says which way it stands; UPRIGHT is the way it stays when AUTO-ROTATE is off, or
// when no sensor can say. Only the two standing ways: every page is laid out 480 x 800, not on its side. Kept in the same
// block from byte 320 with its own check, so a block saved before it reads as AUTO-ROTATE on, UPRIGHT as it came.
static struct { char magic[8]; unsigned char autoTurn, upsideDown, pad[2]; unsigned sum; } tn = { { 'S', 'T', 'A', 'R', 'T', 'R', 'N', '1' }, 1, 0, { 0, 0 }, 0 };
static unsigned tnSum(void) { unsigned s = 2166136261u; const unsigned char *p = (void *)&tn; for (unsigned i = 0; i < (unsigned)((char *)&tn.sum - (char *)&tn); i++) s = (s ^ p[i]) * 16777619u; return s; }
static void keepSet(void) { unsigned char b[512] = { 0 }; set.sum = setSum(); memcpy(b, &set, sizeof set); km.sum = kmSum(); memcpy(b + 256, &km, sizeof km); tn.sum = tnSum(); memcpy(b + 320, &tn, sizeof tn); int f = open(store_path, O_WRONLY | O_CLOEXEC); if (f < 0) return; if (pwrite(f, b, 512, store_at + 512) == 512) fsync(f); close(f); }
static void recallSet(void) {
  keysAsCame();
  unsigned char b[512]; int f = open(store_path, O_RDONLY | O_CLOEXEC); if (f < 0) return; int n = pread(f, b, 512, store_at + 512); close(f); if (n != 512 || memcmp(b, "STARSET1", 8)) return;
  typeof(set) was = set; memcpy(&set, b, sizeof set); if (set.sum != setSum() || set.vol < 0 || set.vol > 10 || set.lastVol < 1 || set.lastVol > 10) set = was;
  if (!memcmp(b + 320, "STARTRN1", 8)) { typeof(tn) tw = tn; memcpy(&tn, b + 320, sizeof tn); if (tn.sum != tnSum() || tn.autoTurn > 1 || tn.upsideDown > 1) tn = tw; }
  if (memcmp(b + 256, "STARKEY1", 8)) return;
  typeof(km) kw = km; memcpy(&km, b + 256, sizeof km); int ok = km.sum == kmSum() && mapOk(km.press, km.hold);
  for (int k = 0; k < K_N; k++) if (km.press[k] >= A_N || km.hold[k] >= A_N) ok = 0;
  if (!ok) km = kw;
}
static long long newest; static int fresh;  // the station's newest alert, and how many he has not seen
static long long clockBase, clockAt;       // seconds at midnight terms: local unix time, and ms() when it was read
static char stationIp[32] = "10.0.2.2"; static int stationPort = 8098;
static int wake[2];                        // the net thread wakes the screen

// The text of the line that starts "key<tab>", copied into out. nth counts from 0.
static int line(const char *buf, const char *key, int nth, char *out, int max) {
  size_t k = strlen(key);
  for (const char *p = buf; *p;) {
    const char *e = strchr(p, '\n'); if (!e) e = p + strlen(p);
    if ((size_t)(e - p) > k && !memcmp(p, key, k) && p[k] == '\t' && nth-- == 0) {
      int n = (int)(e - p - k - 1); if (n >= max) n = max - 1;
      memcpy(out, p + k + 1, n); out[n] = 0; return 1;
    }
    p = *e ? e + 1 : e;
  }
  if (max) out[0] = 0;
  return 0;
}
static char *field(char *s, int n) { while (n-- && s) { s = strchr(s, '\t'); if (s) s++; } return s; }
static void ends(char *s) { char *t = s ? strchr(s, '\t') : 0; if (t) *t = 0; }

// One request, HTTP/1.0, the answer's body left in buf. Returns the status, or 0 with why set.
// With a radio there is nothing to ask while it is not joined, and a request caught by the WiFi
// going is cut off at once (cutNet) rather than waited for.
static pthread_mutex_t fdmu = PTHREAD_MUTEX_INITIALIZER; static int liveFd = -1;
static void cutNet(void) { pthread_mutex_lock(&fdmu); if (liveFd >= 0) shutdown(liveFd, SHUT_RDWR); pthread_mutex_unlock(&fdmu); }
static void shut(int fd) { pthread_mutex_lock(&fdmu); liveFd = -1; close(fd); pthread_mutex_unlock(&fdmu); }
static int http(const char *method, const char *path, const char *body, char *buf, int max, char *why) {
  static struct wifi_view w; wifi_look(&w); if (w.state != WIFI_NONE && w.state != WIFI_ON) { snprintf(why, 64, "no WiFi"); return 0; }
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), n = 0, got;
  pthread_mutex_lock(&fdmu); liveFd = fd; pthread_mutex_unlock(&fdmu);
  struct timeval tv = { 8, 0 };
  struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(stationPort) };
  inet_aton(stationIp, &a.sin_addr);
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  if (connect(fd, (void *)&a, sizeof a)) { snprintf(why, 64, "no station"); shut(fd); return 0; }
  char head[320]; int bl = body ? (int)strlen(body) : 0;
  int hl = snprintf(head, sizeof head, "%s %s HTTP/1.0\r\nHost: %s:%d\r\nContent-Type: application/json\r\nContent-Length: %d\r\nConnection: close\r\n\r\n", method, path, stationIp, stationPort, bl);
  if (write(fd, head, hl) != hl || (bl && write(fd, body, bl) != bl)) { snprintf(why, 64, "lost while asking"); shut(fd); return 0; }
  while (n < max - 1 && (got = read(fd, buf + n, max - 1 - n)) > 0) n += got;
  shut(fd); buf[n] = 0;
  int st = 0; if (sscanf(buf, "HTTP/%*s %d", &st) != 1) { snprintf(why, 64, "no answer"); return 0; }
  char *b = strstr(buf, "\r\n\r\n"); if (!b) { snprintf(why, 64, "half an answer"); return 0; }
  b += 4; memmove(buf, b, strlen(b) + 1);
  if (st != 200) snprintf(why, 64, st == 404 ? "station needs a restart" : "station said %d", st);
  return st;
}
static void jsonStr(char *o, int max, const char *t) {
  int n = 0; o[n++] = '"';
  for (; *t && n < max - 8; t++) { if (*t == '"' || *t == '\\') { o[n++] = '\\'; o[n++] = *t; } else if (*t == '\n') { o[n++] = '\\'; o[n++] = 'n'; } else if ((unsigned char)*t >= 32) o[n++] = *t; }
  o[n++] = '"'; o[n] = 0;
}
// The open page of the station's, asked for again (or for the first time).
static void getView(char *buf, int max, char *why) {
  pthread_mutex_lock(&mu); char vid[96], vp[160]; memcpy(vid, viewId, sizeof vid); pthread_mutex_unlock(&mu);
  snprintf(vp, sizeof vp, "/api/handset/page?id=%s", vid); int st = http("GET", vp, 0, buf, max, why);
  pthread_mutex_lock(&mu); if (!strcmp(vid, viewId)) { if (st == 200) { snprintf(view, sizeof view, "%s", buf); viewState = 1; } else if (!viewState) { snprintf(view, sizeof view, "%s", why); viewState = 2; } } pthread_mutex_unlock(&mu);
}
// The only other thread: asks while the screen is on, and sleeps without a timer while it is off.
static void *netLoop(void *x) {
  (void)x; static char buf[NETBUF], body[1200], js[1100], why[64];
  for (;;) {
    // A page just opened goes first (3 Dec): the face can take a second on a busy station, and a tap should show at once.
    pthread_mutex_lock(&mu); int fresh = viewOpen && !viewState; pthread_mutex_unlock(&mu);
    if (fresh && screenOn) { getView(buf, sizeof buf, why); (void)!write(wake[1], "n", 1); }
    pthread_mutex_lock(&mu); int send = sending, open = chatOpen; pthread_mutex_unlock(&mu);
    if (send) {
      jsonStr(js, sizeof js, outText); snprintf(body, sizeof body, "{\"text\":%s}", js);
      int st = http("POST", "/api/handset/odin", body, buf, sizeof buf, why);
      pthread_mutex_lock(&mu); sending = 0;
      if (st == 200) { memcpy(chat, buf, sizeof chat); outText[0] = 0; sendErr[0] = 0; awaiting = 1; } else { snprintf(sendErr, sizeof sendErr, "NOT SENT: %s. Your words are kept below.", why); giveBack = 1; } int sent = st == 200;
      pthread_mutex_unlock(&mu); sound(sent ? S_SENT : S_WRONG); (void)!write(wake[1], "n", 1);
    }
    if (!screenOn) { struct wifi_view w; wifi_look(&w); if (w.state == WIFI_LOST) { wifi_nudge(); for (int i = 0; i < 24; i++) { usleep(250000); wifi_look(&w); if (w.state == WIFI_ON) break; } } }
    int st = http("GET", "/api/handset/face", 0, buf, sizeof buf, why);
    pthread_mutex_lock(&mu);
    if (linkUp != (st == 200) || st == 0) logf_("LINK %s\n", st == 200 ? "up" : why);
    linkUp = st == 200;
    if (linkUp) { memcpy(face, buf, sizeof face); char t[64]; if (line(face, "time", 0, t, sizeof t)) { clockBase = atoll(t); clockAt = ms(); } }
    else memcpy(netWhy, why, sizeof netWhy);
    pthread_mutex_unlock(&mu);
    int busy = 0;
    pthread_mutex_lock(&mu); open = chatOpen; int aw = awaiting; pthread_mutex_unlock(&mu);
    if (linkUp && (open || aw)) {
      st = http("GET", "/api/handset/odin", 0, buf, sizeof buf, why);
      pthread_mutex_lock(&mu); if (st == 200 && !sending) { memcpy(chat, buf, sizeof chat); char t[32]; busy = line(chat, "state", 0, t, sizeof t) && strcmp(t, "idle") && strcmp(t, "failed"); if (awaiting && !busy) { awaiting = 0; replied = strcmp(t, "failed") ? 1 : 2; } } pthread_mutex_unlock(&mu);
    }
    pthread_mutex_lock(&mu); int vo = viewOpen; pthread_mutex_unlock(&mu);
    if (vo && screenOn && !fresh) getView(buf, sizeof buf, why);
    (void)!write(wake[1], "n", 1);
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); ts.tv_sec += busy ? screenOn ? 2 : 5 : !screenOn ? 60 : linkUp ? 6 : !strcmp(netWhy, "no WiFi") ? 60 : 3;
    pthread_mutex_lock(&mu);
    while (!screenOn && !sending && !awaiting && !set.offCheck) pthread_cond_wait(&cv, &mu);
    if (!wantNow && !sending) pthread_cond_timedwait(&cv, &mu, &ts);
    wantNow = 0; pthread_mutex_unlock(&mu);
  }
  return 0;
}
static void poke(void) { pthread_mutex_lock(&mu); wantNow = 1; pthread_cond_signal(&cv); pthread_mutex_unlock(&mu); }

// ---- the pages -------------------------------------------------------------------------
enum { LOCK, HOME, ODIN, NODES, JOBS, KEYS, DEVICE, OFF, WIFI, PASS, SOUND, LIGHT, KEYMAP, VIEW, PICK };
enum { HP_HOME, HP_NEEDS, HP_WINGS, HP_CREW, HP_N };
static int hp, shade;                      // which of home's sideways pages, and the pull-down bar
static struct hit { int x, y, w, h; char id[96]; } hits[48]; static int nHits;
static int page = LOCK, back[8], backN;
static int kbOn, shift, sym, scroll, scrollMax;
static int lit, hasLight, msgNew, micS, micL, micH, batt = -1, plugged, full, stopped, power, radioSilent, report; static char rep[3][48]; static long long tryUntil; static int tryWhat, tried = -1;      // batt: percent, -1 no battery here
static char typed[480], pass[64], passFor[33];      // pass: a network's password while it is being written, wiped after
static struct wifi_view wv;
static long long volUntil, bootMs, refusedUntil;
static int tx, ty, rawX, rawY, down, x0, y0, moved, sc0;       // raw: where on the panel; tx, ty: where on the page as it stands
static const char *KNAME[K_N] = { "VOLUME UP", "VOLUME DOWN", "POWER / LOCK", "CAMERA HALF", "CAMERA FULL", "BACK", "START", "SEARCH" };     // as the log says them
static const char *KSHOW[K_N] = { "VOLUME UP", "VOLUME DOWN", "POWER", "CAMERA HALF", "CAMERA FULL", "BACK", "START", "SEARCH" };           // as the screen does
static int kDown[K_N], kCount[K_N], held[K_N], halfFull, pickKey, pickHold; static long long holdAt[K_N];

// The vibration motor (2 Dec). On the phone's Linux (the HTC Leo kernel) it is gpio-vibrator, a force feedback device in
// /dev/input that plays a rumble for as long as it is told; the older Android way, a light named vibrator with the
// transient trigger, is kept as the second way. One wire, on or off: how long is ours, how strong is not.
static int motor = -1, motorId = -1, motorLen;
static void motorLook(int f) {
  enum { LB = 8 * sizeof(long) }; unsigned long ev[1] = { 0 }, ffb[(FF_MAX + LB) / LB] = { 0 };
  if (motor >= 0 || ioctl(f, EVIOCGBIT(0, sizeof ev), ev) < 0 || !(ev[0] >> EV_FF & 1)) return;
  if (ioctl(f, EVIOCGBIT(EV_FF, sizeof ffb), ffb) < 0 || !(ffb[FF_RUMBLE / LB] >> (FF_RUMBLE % LB) & 1)) return;
  motor = f;
}
static void vibrate(int len) {
  if (motor >= 0 && (len != motorLen || motorId < 0)) {
    struct ff_effect e; memset(&e, 0, sizeof e); e.type = FF_RUMBLE; e.id = motorId; e.replay.length = len; e.u.rumble.strong_magnitude = e.u.rumble.weak_magnitude = 0xffff;
    if (ioctl(motor, EVIOCSFF, &e) < 0) { logf_("MOTOR lost: %s\n", strerror(errno)); motor = -1; } else { motorId = e.id; motorLen = len; }
  }
  if (motor >= 0) { struct input_event ev; memset(&ev, 0, sizeof ev); ev.type = EV_FF; ev.code = motorId; ev.value = 1; if (write(motor, &ev, sizeof ev) == sizeof ev) return; }
  char b[16]; int n = snprintf(b, sizeof b, "%d", len), f = open("/sys/class/leds/vibrator/duration", O_WRONLY | O_CLOEXEC); if (f >= 0) { (void)!write(f, b, n); close(f); }
  f = open("/sys/class/leds/vibrator/activate", O_WRONLY | O_CLOEXEC); if (f >= 0) { (void)!write(f, "1", 1); close(f); }
}
static void buzz(void) { sound(S_TICK); logf_("BUZZ\n"); vibrate(40); }
// The tilt sensor (3 Dec): any accelerometer Linux shows among the inputs, by its property or as X, Y and Z with no keys.
// Its Y is read the Android way: plus while the phone stands as it came (touch keys below), minus upside down. The Mozart's
// own has no Linux driver yet (its ROM's HtcSensorDrv.dll reads it, the MicroP chip doing its polling; the chip is not named
// there): until it has, UPRIGHT decides. A thread of its own reads it four times a second while the screen is on and AUTO-ROTATE is; else the
// device is closed, so a sensor its driver polls stops too. A way counts once it has held 400 ms, and never mid-touch.
static char tiltPath[32]; static int turned, tiltOn, tiltSays = -1;      // turned: drawn upside down now; tiltSays: the sensor's settled way, -1 none
static pthread_mutex_t tmu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t tcv = PTHREAD_COND_INITIALIZER;
static int tiltLook(int f) {
  unsigned long pr[1] = { 0 }, ev[1] = { 0 }, ab[1] = { 0 };
  if (tiltPath[0] || ioctl(f, EVIOCGBIT(0, sizeof ev), ev) < 0 || ioctl(f, EVIOCGBIT(EV_ABS, sizeof ab), ab) < 0 || (ab[0] & 7) != 7) return 0;   // ABS_X, ABS_Y and ABS_Z
  ioctl(f, EVIOCGPROP(sizeof pr), pr);
  return (pr[0] >> INPUT_PROP_ACCELEROMETER & 1) || !(ev[0] >> EV_KEY & 1);
}
// 0 standing as it came, 1 upside down, -1 not sure: within about 35 degrees of flat, or nearer its side than standing,
// or nothing read yet (all three 0: the MicroP driver's word between opening and its first reading).
static int tiltWay(const int *v) { int x = abs(v[0]), y = abs(v[1]), z = abs(v[2]); if (!y || y * 10 < z * 7 || y * 10 < x * 13) return -1; return v[1] < 0; }
static void *tiltLoop(void *x) {
  (void)x; int f = -1, want = -1; long long since = 0;
  for (;;) {
    pthread_mutex_lock(&tmu);
    if (!tiltOn) { if (f >= 0) { close(f); f = -1; } tiltSays = -1; while (!tiltOn) pthread_cond_wait(&tcv, &tmu); }
    pthread_mutex_unlock(&tmu);
    if (f < 0) {
      if ((f = open(tiltPath, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) { logf_("TILT lost: %s\n", strerror(errno)); pthread_mutex_lock(&tmu); tiltOn = 0; pthread_mutex_unlock(&tmu); continue; }
      usleep(60000);              // opening wakes the chip; its first reading comes a moment later
    }
    struct input_event e; while (read(f, &e, sizeof e) == sizeof e) {}      // what it sent since: only where it is now matters
    int v[3]; for (int i = 0; i < 3; i++) { struct input_absinfo a; v[i] = ioctl(f, EVIOCGABS(ABS_X + i), &a) ? 0 : a.value; }
    int w = tiltWay(v), told = 0; long long now = ms(); if (w != want) { want = w; since = now; }
    pthread_mutex_lock(&tmu);                 // the first sure reading after waking counts at once: he has just picked it up
    if (w >= 0 && w != tiltSays && (tiltSays < 0 || now - since >= 400)) { tiltSays = w; told = 1; }
    int settled = w < 0 || w == tiltSays; pthread_mutex_unlock(&tmu);
    if (told) (void)!write(wake[1], "t", 1);
    usleep(settled ? 250000 : 100000);
  }
  return 0;
}
static void tiltSet(void) { pthread_mutex_lock(&tmu); tiltOn = screenOn && tn.autoTurn && tiltPath[0]; pthread_cond_signal(&tcv); pthread_mutex_unlock(&tmu); }
static void turnTo(int u, const char *why) { if (u == turned) return; turned = u; logf_("TURN %s, %s\n", u ? "UPSIDE DOWN" : "AS IT CAME", why); }
// The way the screen should be now: the sensor's while AUTO-ROTATE is on and it has said, else UPRIGHT. Never mid-touch.
static void turnLook(void) {
  if (down) return;
  if (!tn.autoTurn || !tiltPath[0]) { turnTo(tn.upsideDown, tn.autoTurn ? "no tilt sensor" : "upright"); return; }
  pthread_mutex_lock(&tmu); int s = tiltSays; pthread_mutex_unlock(&tmu);
  if (s >= 0) turnTo(s, "tilted");
}
static void go(int p) {
  if (p == page) return;
  if (page != LOCK && page != OFF && backN < 8) back[backN++] = page;
  if (p == HOME) backN = 0;
  if (page == PASS && p != PASS) memset(pass, 0, sizeof pass);
  if (page == SOUND) mic_off();
  if (page == LIGHT) tryUntil = 0;
  if (p == ODIN) msgNew = 0;
  shade = 0; pthread_mutex_lock(&mu); viewOpen = p == VIEW; pthread_mutex_unlock(&mu);
  page = p; scroll = 0; kbOn = p == ODIN || p == PASS; if (p == WIFI && wv.state != WIFI_JOINING && wv.state != WIFI_ADDRESS) wifi_scan();
  pthread_mutex_lock(&mu); chatOpen = p == ODIN; pthread_mutex_unlock(&mu);
  logf_("PAGE %d\n", p); poke();
}
static void goBack(void) {
  if (page == ODIN && kbOn) { kbOn = 0; return; }
  if (shade) { shade = 0; logf_("SHADE 0\n"); return; }
  if (page == HOME && hp) { hp = 0; scroll = 0; logf_("HP 0\n"); return; }
  if (page == VIEW && viewBackN) {      // a page tapped through to: back to the one it was opened from
    pthread_mutex_lock(&mu); snprintf(viewId, sizeof viewId, "%s", viewBack[--viewBackN]); view[0] = 0; viewState = 0; pthread_mutex_unlock(&mu);
    scroll = viewBackAt[viewBackN]; logf_("VIEW %s\n", viewId); poke(); return;
  }
  if (page == LOCK) return;
  if (page == SOUND) mic_off();
  if (page == LIGHT) tryUntil = 0;
  int p = backN ? back[--backN] : HOME, n = backN;
  page = -1; go(p); backN = n;
}
static void clockStr(char *o, int n) {
  if (!clockBase) { snprintf(o, n, "--:--"); return; }
  long long t = clockBase + (ms() - clockAt) / 1000; snprintf(o, n, "%02d:%02d", (int)(t / 3600 % 24), (int)(t / 60 % 60));
}
static const char *why(void) { return wv.state == WIFI_NONE || wv.state == WIFI_ON ? netWhy : wv.state == WIFI_JOINING || wv.state == WIFI_ADDRESS ? "joining WiFi" : "no WiFi"; }
static void bars(int x, int y, int n, px c) { for (int i = 0; i < 4; i++) box(x + i * 9, y + 18 - i * 6, 7, 6 + i * 6, i < n ? c : EDGE); }
static void bar(const char *title) {
  char c[16]; clockStr(c, sizeof c);
  box(0, 0, W, 56, PANEL); box(0, 53, W, 3, linkUp ? ACC : BAD);
  text(14, 15, title, 3, INK); text(W - 14 - tw(c, 3), 15, c, 3, INK);
  if (wv.state != WIFI_NONE) bars(W - 160, 14, wv.state == WIFI_ON ? wv.bars ? wv.bars : 4 : 0, ACC); else text(W - 150, 20, linkUp ? "" : "X", 2, BAD);
  if (micS == MIC_ON) { box(0, 0, W, 56, BAD); mid(0, W, 15, "MICROPHONE IS ON", 4, 0); }
}
static int readKb(const char *file, const char *key) {
  char b[2048]; int f = open(file, O_RDONLY); if (f < 0) return 0;
  int n = read(f, b, sizeof b - 1); close(f); if (n < 0) return 0; b[n] = 0;
  char *p = strstr(b, key); return p ? atoi(p + strlen(key)) : 0;
}
// In report mode with neither the NAS nor the build PC on the cable, the lock screen shows what the kernel said instead of the
// clock (6 Dec 2026): the second start on the phone had USB bound but unseen and no WiFi, and the kernel's lines
// after /init were hidden under this screen, so a photo of it is the only way to read them. The newest at the bottom.
// Since the third start (6 Dec, afternoon: USB "powered", the build PC seeing nothing, the WiFi's errors filling the screen):
// the USB controller's own registers under the WIFI line, and the USB lines first, given up to half the room left.
// With them the radio side's proc_comm lines (6 Dec, evening): which requests it said yes to matters for USB.
static int usbLine(const char *s) {
  static const char *K[] = { "usb", "USB", "ci_hdrc", "g_serial", "udc", "ulpi", "-phy", "PHY", "proc_comm", 0 };
  for (int i = 0; K[i]; i++) if (strstr(s, K[i])) return 1;
  return 0;
}
static void drawKernelSaid(int top) {
  static char kl[6000], rg[400]; static long long klAt = -1; char t[96], us[32];
  if (klAt < 0 || ms() - klAt > 3000) { cable_klines(kl, sizeof kl); cable_usbregs(rg, sizeof rg); klAt = ms(); }
  static const char *WN[] = { "NO RADIO", "OFF", "LOOKING", "JOINING", "GETTING AN ADDRESS", "JOINED", "WRONG PASSWORD", "LOST" };
  mid(0, W, top, "THE KERNEL SAID", 3, ACC);
  int u = cable_usb(us, sizeof us); snprintf(t, sizeof t, "USB: %s", u ? us : "no controller"); text(12, top + 34, t, 2, u && !strcmp(us, "configured") ? ACC : BAD);
  if (wv.state == WIFI_ON) snprintf(t, sizeof t, "WIFI: joined, %s", wv.ip);
  else snprintf(t, sizeof t, "WIFI: %s%s%.60s", wv.state >= 0 && wv.state <= WIFI_LOST ? WN[wv.state] : "?", wv.why[0] ? ", " : "", wv.why);
  text(12, top + 56, t, 2, wv.state == WIFI_ON ? ACC : BAD);
  int y = top + 84;
  if (rg[0]) y += wrap(12, y, W - 24, rg, 2, ACC, 1) + 6;
  char b[sizeof kl], *ln[40]; int n = 0; memcpy(b, kl, sizeof b);
  for (char *p = b; *p && n < 40; ) { ln[n++] = p; char *e = strchr(p, '\n'); if (!e) break; *e = 0; p = e + 1; }
  int room = 590 - y;
  for (int pass = 0; pass < 2; pass++) {             // 0 the USB lines, in up to half the room; 1 the rest, in what is left
    int cap = pass ? 590 - y : room / 2, used = 0, pick[40], np = 0;
    for (int i = n - 1; i >= 0; i--) {
      if (usbLine(ln[i]) == pass) continue;
      int h = wrap(12, 0, W - 24, ln[i], 2, INK, 0); if (used + h > cap) break; used += h; pick[np++] = i;
    }
    for (int k = np - 1; k >= 0; k--) y += wrap(12, y, W - 24, ln[pick[k]], 2, !strncmp(ln[pick[k]], "!! ", 3) ? BAD : INK, 1);
  }
}
static void drawLock(void) {
  char c[16], us[32]; int kernelSaid = report && !linkUp && !(cable_usb(us, sizeof us) && !strcmp(us, "configured"));
  if (kernelSaid) drawKernelSaid(radioSilent ? 196 : 96);
  else {
    clockStr(c, sizeof c); mid(0, W, 200, c, 14, INK); mid(0, W, 350, "STARNET", 5, ACC);
    mid(0, W, 420, linkUp ? "LINKED TO THE NAS" : why(), 2, linkUp ? DIM : BAD);
    if (msgNew) { frame(30, 454, 420, 60, WARN, WARN); mid(0, W, 472, "ODIN ANSWERED", 4, 0); }
    if (fresh) { char b[32]; snprintf(b, sizeof b, "%d NEW ALERT%s", fresh, fresh > 1 ? "S" : ""); frame(30, 524, 420, 60, WARN, WARN); mid(0, W, 542, b, 4, 0); }
  }
  if (batt >= 0) { char b[32]; snprintf(b, sizeof b, full ? "BATTERY FULL" : stopped ? "NOT CHARGING %d%%" : plugged ? "CHARGING %d%%" : "BATTERY %d%%", batt); mid(0, W, 60, b, 3, batt <= 15 && !plugged ? BAD : DIM); }
  else if (plugged) mid(0, W, 60, full ? "BATTERY FULL" : stopped ? "NOT CHARGING" : "CHARGING", 3, DIM);      // the charger's word, with no figure from the battery
  if (radioSilent) { frame(10, 98, 460, 88, BAD, BAD); mid(0, W, 108, "THE RADIO SIDE IS SILENT", 3, 0); mid(0, W, 142, "IT GAVE THE KERNEL NO CLOCKS:", 2, 0); mid(0, W, 162, "NO WIFI, NO CHARGING", 2, 0); }
  if (report) for (int i = 0; i < 3; i++) mid(0, W, 716 + i * 24, rep[i], 2, DIM);      // the first start's strip, to photograph
  // which Starnet OS (8 Dec, versionLook): above the battery line, the one place free whatever else the lock screen shows
  if (verTest) { mid(0, W, 4, verLine[0], tw(verLine[0], 3) > W - 8 ? 2 : 3, TEMP); mid(0, W, 33, verLine[1], 2, TEMP); }
  else mid(0, W, 16, verLine[0], tw(verLine[0], 3) > W - 8 ? 2 : 3, DIM);
  frame(60, 600, 360, 100, PANEL, ACC); mid(60, 360, 636, "TOUCH TO OPEN", 4, INK);
}
static void drawList(const char *title, const char *key, int isNode) {
  bar(title); clipTop = 58; int y = 70 - scroll; char t[200];
  for (int i = 0; line(face, key, i, t, sizeof t); i++) {
    char *st = t, *a = field(t, 1), *b = a ? field(a, 1) : 0; ends(st); ends(a);
    px c = !strcmp(st, "online") || !strcmp(st, "running") ? ACC : !strcmp(st, "failed") ? BAD : !strcmp(st, "queued") || !strcmp(st, "busy") ? WARN : DIM;
    int h = isNode ? 92 : 46 + (a ? wrap(0, 0, W - 60, a, 3, 0, 0) : 0) + 16;
    frame(12, y, W - 24, h, PANEL, c); text(28, y + 14, st, 2, c);
    if (b) text(W - 28 - tw(b, 2), y + 14, b, 2, DIM);
    if (a) wrap(28, y + 44, W - 60, a, 3, INK, 1);
    y += h + 10;
  }
  if (y + scroll == 70) wrap(20, 90, W - 40, linkUp ? "Nothing here." : why(), 3, DIM, 1);
  scrollMax = y + scroll - H + 10; clipTop = 0;
}
// ---- Odin ------------------------------------------------------------------------------
static const char *ROWS[4][3] = { { "qwertyuiop", "asdfghjkl", "zxcvbnm" }, { "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" }, { "1234567890", "@#&-+()/*", "!?'\":;=" }, { "[]{}<>|\\_~", "$%^`@#&*+", "!?-/=:;" } };
enum { KBY = 536, KH = 66 };
static void key(int x, int y, int w, const char *t, px fill, int s) { box(x + 2, y + 2, w - 4, KH - 4, fill); mid(x, w, y + (KH - 8 * s) / 2, t, s, INK); }
static void drawKb(void) {
  const char **r = ROWS[(sym ? 2 : 0) + shift]; char c[2] = { 0, 0 }; box(0, KBY, W, H - KBY, RGB(10, 16, 28));
  for (int i = 0; i < 10; i++) { c[0] = r[0][i]; key(i * 48, KBY, 48, c, PANEL, 3); }
  for (int i = 0; i < 9; i++) { c[0] = r[1][i]; key(24 + i * 48, KBY + KH, 48, c, PANEL, 3); }
  key(0, KBY + 2 * KH, 72, sym ? shift ? "2/2" : "1/2" : shift ? "ABC" : "abc", EDGE, 2);
  for (int i = 0; i < 7; i++) { c[0] = r[2][i]; key(72 + i * 48, KBY + 2 * KH, 48, c, PANEL, 3); }
  key(408, KBY + 2 * KH, 72, "DEL", EDGE, 2);
  key(0, KBY + 3 * KH, 72, sym ? "abc" : "123", EDGE, 2); key(72, KBY + 3 * KH, 48, ",", PANEL, 3);
  key(120, KBY + 3 * KH, 192, "SPACE", PANEL, 2); key(312, KBY + 3 * KH, 48, ".", PANEL, 3); key(360, KBY + 3 * KH, 120, page == PASS ? "JOIN" : "SEND", RGB(20, 110, 100), 3);
}
static void unesc(char *s) { char *o = s; for (; *s; s++) { if (*s == '\\' && s[1] == 'n') { *o++ = '\n'; s++; } else if (*s == '\\' && s[1] == '\\') { *o++ = '\\'; s++; } else *o++ = *s; } *o = 0; }
static int bubble(int y, const char *who, const char *t, int me, int draw) {
  px c = me ? ACC : BLUE; int s = 3, h = wrap(0, 0, W - 48, t, s, 0, 0);
  if (draw) { text(18, y, who, 2, c); box(8, y, 4, h + 24, c); wrap(18, y + 24, W - 48, t, s, INK, 1); }
  return h + 40;
}
static int drawTurns(int y, int draw) {
  static char t[4096]; char st[32], e[200]; int y0 = y;
  for (const char *p = chat; *p;) {
    const char *q = strchr(p, '\n'); if (!q) q = p + strlen(p);
    int me = !strncmp(p, "me\t", 3), od = !strncmp(p, "odin\t", 5);
    if (me || od) { const char *b = p + (me ? 3 : 5); int n = (int)(q - b); if (n > 4095) n = 4095; memcpy(t, b, n); t[n] = 0; unesc(t); y += bubble(y, me ? "YOU" : "ODIN", t, me, draw); }
    p = *q ? q + 1 : q;
  }
  if (outText[0]) y += bubble(y, sending ? "YOU, SENDING" : "YOU, NOT SENT", outText, 1, draw);
  line(chat, "state", 0, st, sizeof st);
  if (!strcmp(st, "waiting") || !strcmp(st, "working")) { if (draw) text(18, y, "ODIN IS THINKING...", 3, WARN); y += 40; }
  if (line(chat, "error", 0, e, sizeof e)) { if (draw) wrap(18, y, W - 40, e, 2, BAD, 1); y += wrap(0, 0, W - 40, e, 2, 0, 0) + 12; }
  if (sendErr[0]) { if (draw) wrap(18, y, W - 40, sendErr, 3, BAD, 1); y += wrap(0, 0, W - 40, sendErr, 3, 0, 0) + 12; }
  return y - y0;
}
static void drawOdin(void) {
  int bot = kbOn ? KBY - 70 : H - 84; clipTop = 58; clipBot = bot;
  int h = drawTurns(0, 0), room = bot - 66; scrollMax = h > room ? h - room : 0; if (scroll > scrollMax) scroll = scrollMax;
  if (!h) wrap(20, 90, W - 40, linkUp ? "Ask Odin anything." : why(), 4, DIM, 1);
  drawTurns(h > room ? 64 - (scrollMax - scroll) : 64, 1);    // scroll counts up from the newest
  clipTop = 0; clipBot = H; bar("ODIN");
  frame(8, bot + 4, W - 16, 62, PANEL, BLUE);
  int cols = (W - 50) / 18, n = (int)strlen(typed); const char *t = n > cols - 1 ? typed + n - (cols - 1) : typed; char v[64];
  snprintf(v, sizeof v, "%s%s", n ? t : "", kbOn ? "_" : ""); text(22, bot + 23, n || kbOn ? v : "TOUCH TO WRITE", 3, n ? INK : DIM);
  if (kbOn) drawKb();
}
static void put(char c) { char *t = page == PASS ? pass : typed; int n = (int)strlen(t), max = page == PASS ? 63 : (int)sizeof typed - 1; if (n < max) { t[n] = c; t[n + 1] = 0; } if (shift && !sym) shift = 0; }
static void del(void) { char *t = page == PASS ? pass : typed; int n = (int)strlen(t); if (n) t[n - 1] = 0; }
static void sendIt(void) {
  if (page == PASS) { if (strlen(pass) < 8) return; wifi_join(passFor, pass); goBack(); return; }
  if (!typed[0]) return;
  pthread_mutex_lock(&mu);
  if (!sending) { snprintf(outText, sizeof outText, "%s", typed); typed[0] = 0; sending = 1; sendErr[0] = 0; kbOn = 0; scroll = 0; pthread_cond_signal(&cv); }
  pthread_mutex_unlock(&mu);
}
static void tapKb(int x, int y) {
  int r = (y - KBY) / KH; const char **k = ROWS[(sym ? 2 : 0) + shift]; buzz();
  if (r == 0) put(k[0][x / 48]);
  else if (r == 1) { int i = (x - 24) / 48; if (x >= 24 && i < 9) put(k[1][i]); }
  else if (r == 2) { if (x < 72) shift = !shift; else if (x >= 408) del(); else put(k[2][(x - 72) / 48]); }
  else { if (x < 72) { sym = !sym; shift = 0; } else if (x < 120) put(','); else if (x < 312) put(' '); else if (x < 360) put('.'); else sendIt(); }
}
// ---- WiFi --------------------------------------------------------------------------------
enum { WTOP = 196, WROW = 88, WBOT = 706 };
static void drawWifi(void) {
  bar("WIFI"); char t[96]; int st = wv.state; px c = st == WIFI_ON ? ACC : st == WIFI_WRONG || st == WIFI_LOST || st == WIFI_NONE ? BAD : WARN;
  frame(12, 66, W - 24, 118, PANEL, c); t[0] = 0;
  if (st == WIFI_ON) { text(28, 80, "JOINED", 2, c); textn(28, 104, wv.ssid, 23, 3, INK); snprintf(t, sizeof t, "Address %s", wv.ip); text(28, 146, t, 2, DIM); }
  else { wrap(28, 84, W - 60, st == WIFI_JOINING ? "Joining" : st == WIFI_ADDRESS ? "Getting an address" : st == WIFI_NONE ? (wv.why[0] ? wv.why : "No WiFi radio here") : st == WIFI_WRONG ? "Wrong password" : st == WIFI_LOST ? wv.why : st == WIFI_LOOKING ? "Looking" : "Not joined", st == WIFI_LOST || st == WIFI_ADDRESS ? 3 : 4, c, 1); textn(28, 136, st == WIFI_JOINING || st == WIFI_ADDRESS || st == WIFI_LOST || st == WIFI_WRONG ? wv.ssid : "Touch a network below", 23, 3, INK); }
  clipTop = WTOP - 4; clipBot = WBOT - 4;
  for (int i = 0; i < wv.n; i++) {
    int y = WTOP + i * WROW - scroll; struct wifi_net *n = &wv.net[i]; frame(12, y, W - 24, WROW - 8, PANEL, n->known ? ACC : EDGE);
    textn(28, y + 14, n->ssid, 20, 3, n->kind == WN_OTHER ? DIM : INK); bars(W - 70, y + 16, n->bars, ACC);
    text(28, y + 50, n->known ? "REMEMBERED" : n->kind == WN_OPEN ? "OPEN, NO PASSWORD" : n->kind == WN_WPA2 ? "NEEDS A PASSWORD" : "THIS PHONE CANNOT JOIN IT", 2, n->known ? ACC : n->kind == WN_OTHER ? BAD : DIM);
  }
  if (!wv.n && st != WIFI_NONE) text(28, WTOP + 20, "Nothing found yet", 3, DIM);
  scrollMax = wv.n * WROW - (WBOT - WTOP); if (scrollMax < 0) scrollMax = 0; clipTop = 0; clipBot = H;
  frame(12, WBOT, 222, 82, PANEL, EDGE); mid(12, 222, WBOT + 30, "LOOK AGAIN", 3, INK); frame(246, WBOT, 222, 82, PANEL, wv.ssid[0] ? WARN : EDGE); mid(246, 222, WBOT + 30, "FORGET", 3, wv.ssid[0] ? INK : DIM);
}
static void drawPass(void) {
  bar("PASSWORD"); int n = (int)strlen(pass); text(20, 80, "FOR", 2, DIM); wrap(20, 104, W - 40, passFor, 4, ACC, 1);
  frame(8, 200, W - 16, 150, PANEL, BLUE); char v[70]; snprintf(v, sizeof v, "%s_", pass); for (int i = 0; i * 18 < n + 1; i++) textn(22, 214 + i * 33, v + i * 18, 18, 4, INK);      // shown as written, big: the phone is in his hand
  if (n < 8) text(20, 372, "8 letters or more", 3, DIM); else text(20, 372, "Press JOIN", 3, ACC);
  drawKb();
}
static void tapWifi(int x, int y) {
  if (y >= WBOT) { buzz(); if (x < 240) wifi_scan(); else if (wv.ssid[0]) wifi_forget(); return; }
  int i = (y - WTOP + scroll) / WROW; if (y < WTOP || i >= wv.n) return;
  struct wifi_net *n = &wv.net[i]; if (n->kind == WN_OTHER) return;
  buzz(); if (n->kind == WN_OPEN || n->known) wifi_join(n->ssid, ""); else { snprintf(passFor, sizeof passFor, "%s", n->ssid); memset(pass, 0, sizeof pass); sym = shift = 0; go(PASS); }
}
// ---- sound, the light, alerts ----------------------------------------------------------------
static void volTo(int n) { if (n < 0) n = 0; if (n > 10) n = 10; set.vol = n; if (n) set.lastVol = n; sound_volume(n); sound(S_VOL); keepSet(); logf_("VOLUME %d\n", n); }
static void btn(int y, int h, const char *t, const char *u, px e) { frame(12, y, W - 24, h, PANEL, e); text(28, y + 14, t, 3, INK); if (u) text(28, y + 46, u, 2, DIM); }
static void drawSound(void) {
  bar("SOUND"); char t[64]; int have = sound_here();
  frame(12, 66, W - 24, 118, PANEL, have ? ACC : BAD); if (!have) text(28, 84, "No speaker here", 4, BAD); else if (!set.vol) text(28, 80, "SILENT", 5, WARN); else { snprintf(t, sizeof t, "VOLUME %d", set.vol); text(28, 80, t, 5, INK); }
  for (int i = 0; i < 10; i++) box(28 + i * 43, 138, 36, 30, i < set.vol ? ACC : EDGE);
  frame(12, 196, 222, 88, PANEL, EDGE); mid(12, 222, 216, "-", 6, INK); frame(246, 196, 222, 88, PANEL, EDGE); mid(246, 222, 216, "+", 6, INK);
  btn(296, 76, set.vol ? "SILENT: OFF" : "SILENT: ON", "Touch to change", set.vol ? EDGE : WARN);
  btn(384, 76, "TRY THE SOUNDS", tried < 0 ? "Touch: one at a time" : SOUND_NAME[tried], EDGE);
  px c = micS == MIC_ON ? BAD : micS == MIC_PLAYING ? ACC : EDGE;
  frame(12, 472, W - 24, 116, PANEL, c); text(28, 486, "TRY THE MICROPHONE", 3, micS == MIC_NONE ? DIM : INK);
  snprintf(t, sizeof t, micS == MIC_NONE ? "None here" : micS == MIC_ON ? "Talk now. Touch to stop" : micS == MIC_PLAYING ? "Playing it back" : micS == MIC_FAILED ? "It heard nothing" : micH ? "Last: loudest %d of 100" : "4 seconds, then played back", micH); text(28, 520, t, 2, DIM);
  for (int i = 0; i < 20; i++) box(28 + i * 21, 548, 17, 26, micS == MIC_ON && i * 5 < micL ? BAD : EDGE);
  btn(600, 76, "THE LIGHT", hasLight ? "What it shows. Touch to see" : "None here", EDGE);
  btn(688, 100, set.offCheck ? "ALERTS WHILE OFF: YES" : "ALERTS WHILE OFF: NO", set.offCheck ? "Asks the station once a minute" : "Nothing is asked, screen off", set.offCheck ? ACC : EDGE);
}
static void tapSound(int x, int y) {
  if (y < 196) return;
  if (y < 284) { volTo(set.vol + (x < 240 ? -1 : 1)); return; }
  buzz();
  if (y >= 296 && y < 372) volTo(set.vol ? 0 : set.lastVol);
  else if (y >= 384 && y < 460) { tried = (tried + 1) % S_N; sound(tried); }
  else if (y >= 472 && y < 588) { if (micS == MIC_ON || micS == MIC_PLAYING) mic_off(); else { micS = MIC_NONE; if (mic_on()) logf_("MIC asked\n"); } }
  else if (y >= 600 && y < 676) go(LIGHT);
  else if (y >= 688) { set.offCheck = !set.offCheck; keepSet(); logf_("OFFCHECK %d\n", set.offCheck); }
}
static void drawLight(void) {
  bar("THE LIGHT"); if (!hasLight) { wrap(20, 80, W - 40, "No light here", 4, BAD, 1); return; }
  for (int i = 1; i < L_N; i++) { int y = 66 + (i - 1) * 104; frame(12, y, W - 24, 96, PANEL, lit == i ? ACC : EDGE); text(28, y + 18, LIGHT_NAME[i], 3, lit == i ? ACC : INK); text(28, y + 56, LIGHT_LOOK[i], 3, strstr(LIGHT_LOOK[i], "RED") ? BAD : ACC); }
  text(20, 706, "Touch one: it shows 8 seconds", 2, DIM); text(20, 736, lit ? "NOW:" : "NOW: OFF", 3, DIM); if (lit) text(106, 736, LIGHT_NAME[lit], 3, INK);
}
// What the light says now, the most pressing thing that is true. The station's newest alert is told from its number.
static void notice(void) {
  pthread_mutex_lock(&mu); char t[700]; newest = 0; fresh = 0; int done = replied; replied = 0; int th = awaiting || sending;
  for (int i = 0; line(face, "alert", i, t, sizeof t); i++) { long long id = atoll(t); if (id > newest) newest = id; if (set.seen >= 0 && id > set.seen) fresh++; }
  int got = line(face, "alerts", 0, t, sizeof t); pthread_mutex_unlock(&mu);
  if (got && set.seen < 0) { set.seen = newest; keepSet(); }                     // the first time it meets the station: nothing in it is new
  static long long rung; if (!rung) rung = set.seen > 0 ? set.seen : 0;
  if (page == HOME && hp == HP_NEEDS && !shade && screenOn && fresh) { set.seen = newest; fresh = 0; rung = newest; keepSet(); }
  if (fresh && newest > rung) { rung = newest; logf_("ALERT %lld\n", newest); sound(S_ALERT); }
  if (done) { logf_("REPLY %d\n", done); sound(done == 1 ? S_REPLY : S_WRONG); if (page != ODIN || !screenOn) msgNew = 1; }
  if (page == ODIN && screenOn) msgNew = 0;
  micS = mic_state(&micL, &micH);
  if (tryUntil && ms() > tryUntil) tryUntil = 0;
  lit = micS == MIC_ON ? L_MIC : tryUntil ? tryWhat : fresh ? L_ALERT : msgNew ? L_MESSAGE : th ? L_THINK : full ? L_FULL : plugged || (batt >= 0 && batt <= 15) ? L_POWER : L_NONE;
  light_set(lit);
}
static int readStr(const char *dir, const char *f, char *o, int max) { char p[160]; snprintf(p, sizeof p, "%s/%s", dir, f); int d = open(p, O_RDONLY | O_CLOEXEC); if (d < 0) return 0; int n = read(d, o, max - 1); close(d); if (n < 0) n = 0; o[n] = 0; o[strcspn(o, "\n")] = 0; return n; }
// The radio side, as the kernel found it (4 Dec, for the first start on the Mozart): the Leo kernel asks it for every clock and regulator
// by proc_comm, and Starnet's patch to that (msm-proc_comm-timeout) gives up after a few seconds and says so in these three files. Silent
// means no clocks: no WiFi, no charging, and the lock screen says it in red, since on the phone nothing but the lock screen can be reached.
// report: starnet.report=1 on the kernel line (the Mozart's tree) puts three small lines at the foot of the lock screen, for a photograph.
// 6 Dec: "answered" counts every command the radio side marked done, a no as much as a yes: on the Mozart's first start its 61 were
// all no. The patch now also keeps said_yes, said_no and first_no (the first command it said no to); with them the report line says
// yes and no, and the log says RADIO SAID ... once they change. RADIO ANSWERS and SILENT stay as they were (the kernel's tests read them).
static int radioYes = -1, radioNo = -1, radioFirstNo;
static void radio(void) {
  static int was = -1, wasNo = -1; char a[16], b[16] = "0", c[16] = "", y[16], n[16], f[16]; const char *d = "/sys/module/msm_proc_comm/parameters"; if (!readStr(d, "silent", a, sizeof a)) return;
  radioSilent = atoi(a); readStr(d, "answered", b, sizeof b); readStr(d, "first_unanswered", c, sizeof c);
  radioYes = readStr(d, "said_yes", y, sizeof y) ? atoi(y) : -1; radioNo = readStr(d, "said_no", n, sizeof n) ? atoi(n) : -1; radioFirstNo = readStr(d, "first_no", f, sizeof f) ? atoi(f) : 0;
  if (radioSilent) snprintf(rep[2], sizeof rep[2], "RADIO ANSWERED %d, SILENT AT 0X%X", atoi(b), atoi(c));      // the command as the kernel's log names it
  else if (radioNo > 0) snprintf(rep[2], sizeof rep[2], "RADIO SAID %d YES, %d NO, FIRST NO 0X%X", radioYes, radioNo, radioFirstNo);
  else if (radioYes >= 0) snprintf(rep[2], sizeof rep[2], "RADIO SAID YES TO ALL %d", radioYes);
  else snprintf(rep[2], sizeof rep[2], "RADIO ANSWERED %d", atoi(b));
  if (radioSilent != was) { was = radioSilent; logf_("RADIO %s\n", radioSilent ? "SILENT" : "ANSWERS"); }
  if (radioNo != wasNo && radioNo >= 0) { wasNo = radioNo; logf_("RADIO SAID %d YES, %d NO, FIRST NO 0x%x\n", radioYes, radioNo, radioFirstNo); }
}
// The battery's figure and whether it is charging. A charger's own word counts too (4 Dec): on the Mozart the figure comes from the radio
// side and may not come at all, while its charger chip still says what it is doing; then CHARGING shows with no figure. st: 1 charging,
// 2 full, 3 held (a cable is in but the charger is stopped: too hot or cold, or resting). The battery's own word wins over a charger's.
static void battery(void) {
  static int wasLow, was = -1; radio(); DIR *d = opendir("/sys/class/power_supply"); if (!d) return; batt = -1; int st = 0, any = 0, hadB = 0, hadC = 0;
  for (struct dirent *e; (e = readdir(d));) {
    char p[110], t[32], s[32]; if (e->d_name[0] == '.') continue; snprintf(p, sizeof p, "/sys/class/power_supply/%.60s", e->d_name);
    if (!readStr(p, "type", t, sizeof t)) continue; int isB = !strcmp(t, "Battery"); s[0] = 0; readStr(p, "status", s, sizeof s); any = 1;
    int k = !strcmp(s, "Full") ? 2 : !strcmp(s, "Charging") ? 1 : !strcmp(s, "Not charging") ? 3 : 0; if (k && (isB || !st)) st = k;
    if (isB && readStr(p, "capacity", t, sizeof t)) batt = atoi(t);
    if (report) {      // the first start's strip: what each driver itself says
      char a[16] = "", c[16] = "", g[16] = "";
      if (isB) { if (readStr(p, "voltage_now", a, sizeof a)) { readStr(p, "current_now", c, sizeof c); readStr(p, "temp", g, sizeof g); snprintf(rep[1], sizeof rep[1], "BATTERY %d MV, %d MA, %d C", atoi(a) / 1000, atoi(c) / 1000, atoi(g) / 10); } else snprintf(rep[1], sizeof rep[1], "BATTERY: NO READING"); hadB = 1; }
      else { readStr(p, "input_current_limit", a, sizeof a); snprintf(rep[0], sizeof rep[0], "CHARGER %s, %d MA", s[0] ? s : "?", atoi(a) / 1000); hadC = 1; }
    }
  }
  closedir(d); full = st == 2; stopped = st == 3; plugged = st != 0; power = any;
  if (report) { if (!hadC) snprintf(rep[0], sizeof rep[0], "NO CHARGER FOUND"); if (!hadB) snprintf(rep[1], sizeof rep[1], "NO BATTERY DRIVER"); for (int i = 0; i < 2; i++) for (char *q = rep[i]; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32; }
  int now = (batt + 1) * 4 + st; if (now != was) { was = now; char n[8] = "-"; if (batt >= 0) snprintf(n, sizeof n, "%d", batt); logf_("POWER %s %s\n", n, full ? "FULL" : stopped ? "HELD" : plugged ? "CHARGING" : "BATTERY"); }
  int low = batt >= 0 && batt <= 15 && !plugged; if (low && !wasLow) { logf_("BATTERY LOW %d\n", batt); sound(S_LOW); } wasLow = low;
}
// ---- home: pinned widgets, then sideways to what needs him, the wings and the crew ----------------
// Vereonix, 2 Dec: "this to be a proper UI OS on a small touch screen. so need widget style blocks to display info". The
// station says what each widget holds (widgets.mjs); here they are only laid out and drawn.
static const char *HPNAME[HP_N] = { "HOME", "NEEDS", "WINGS", "CREW" };
static void hit(int x, int y, int w, int h, const char *id) { if (nHits < 48 && y + h > 90 && y < H) { struct hit *q = &hits[nHits++]; q->x = x; q->y = y < 90 ? 90 : y; q->w = w; q->h = y < 90 ? h - (90 - y) : h; snprintf(q->id, sizeof q->id, "%s", id); } }
static px toneOf(const char *t) { return !strcmp(t, "bad") ? BAD : !strcmp(t, "warn") ? WARN : EDGE; }
static void widget(int x, int y, int w, int h, const char *id, px edge, const char *title, const char *big, const char *small) {
  frame(x, y, w, h, PANEL, edge); textn(x + 14, y + 12, title, (w - 24) / 12, 2, edge == EDGE ? ACC : edge);
  int cb = clipBot, lim = y + 38 + 54; if (lim < clipBot) clipBot = lim; wrap(x + 14, y + 38, w - 24, big, 3, INK, 1); clipBot = cb;
  textn(x + 14, y + h - 26, small, (w - 24) / 12, 2, DIM); hit(x, y, w, h, id);
}
static int needCount(void) { char t[8]; int n = 0; while (line(face, "need", n, t, sizeof t)) n++; return n; }
static void drawHome(void) {
  static char t[720]; int y = 96 - scroll, n = 0; nHits = 0; clipTop = 88;
  if (hp == HP_HOME) {
    int col = 0;
    for (int i = 0; line(face, "w", i, t, sizeof t); i++, n++) {
      char *id = t, *sz = field(t, 1), *tone = sz ? field(sz, 1) : 0, *ti = tone ? field(tone, 1) : 0, *big = ti ? field(ti, 1) : 0, *sm = big ? field(big, 1) : 0; if (!sm) continue;
      ends(id); ends(sz); ends(tone); ends(ti); ends(big); px e = toneOf(tone);
      if (!strcmp(id, "odin")) { if (msgNew) { big = "ANSWERED"; e = WARN; } else if (awaiting || sending) big = "Thinking"; }
      if (*sz == 'W') { if (col) { y += 126; col = 0; } widget(12, y, 456, 128, id, e, ti, big, sm); y += 138; }
      else { widget(col ? 246 : 12, y, 222, 116, id, e, ti, big, sm); if (col) y += 126; col = !col; }
    }
    if (col) y += 126;
    if (!n) {              // a station that sends no widgets yet, or none reached: the three it always could
      char a[64], b[64]; line(face, "awake", 0, a, sizeof a); line(face, "working", 0, b, sizeof b);
      widget(12, y, 456, 128, "odin", msgNew ? WARN : BLUE, "ODIN", !linkUp ? why() : msgNew ? "HE HAS ANSWERED" : awaiting || sending ? "He is thinking" : "Ready", "Press SEARCH"); y += 138;
      widget(12, y, 222, 116, "pcs", EDGE, "COMPUTERS", linkUp ? a : "-", ""); widget(246, y, 222, 116, "jobs", EDGE, "JOBS", linkUp ? b : "-", ""); y += 126;
    }
    char b[64]; snprintf(b, sizeof b, linkUp ? "LINKED TO THE NAS" : "NOT LINKED: %s", why()); mid(0, W, y + 6, b, 2, linkUp ? ACC : BAD); y += 36;
  } else if (hp == HP_NEEDS) {
    for (int i = 0; line(face, "need", i, t, sizeof t); i++, n++) {
      char *id = t, *a = field(t, 1), *b = a ? field(a, 1) : 0; if (!b) continue; ends(id); ends(a);
      int ha = wrap(0, 0, W - 60, a, 3, 0, 0), h = ha + wrap(0, 0, W - 60, b, 2, 0, 0) + 34; frame(12, y, W - 24, h, PANEL, WARN); wrap(28, y + 14, W - 60, a, 3, INK, 1); wrap(28, y + 20 + ha, W - 60, b, 2, DIM, 1); hit(12, y, W - 24, h, id); y += h + 10;
    }
    if (!n) { wrap(20, y, W - 40, linkUp ? "Nothing is waiting on you." : why(), 3, DIM, 1); y += 70; }
    text(20, y + 6, "ALERTS", 2, ACC); y += 34; n = 0;
    for (int i = 0; line(face, "alert", i, t, sizeof t); i++, n++) { char *a = field(t, 1), *b = a ? field(a, 1) : 0; if (!b) continue; ends(a); int h = wrap(0, 0, W - 60, b, 3, 0, 0) + 60; frame(12, y, W - 24, h, PANEL, EDGE); text(28, y + 14, a, 2, DIM); wrap(28, y + 44, W - 60, b, 3, INK, 1); y += h + 10; }
    if (!n) { text(20, y, "None in the last day", 2, DIM); y += 30; }
  } else {
    const char *key = hp == HP_WINGS ? "wing" : "crew"; char id[48];
    for (int i = 0; line(face, key, i, t, sizeof t); i++, n++) {
      char *a = field(t, 1), *b = a ? field(a, 1) : 0, *c = b && hp == HP_CREW ? field(b, 1) : 0; if (!b) continue; ends(t); ends(a); ends(b); snprintf(id, sizeof id, "%s:%s", key, t);
      frame(12, y, W - 24, 78, PANEL, EDGE); textn(28, y + 12, a, 14, 3, hp == HP_CREW ? ACC : INK);
      if (hp == HP_CREW) { text(W - 28 - tw(b, 2), y + 16, b, 2, DIM); textn(28, y + 48, c ? c : "", 35, 2, INK); } else textn(28, y + 48, b, 35, 2, DIM);
      hit(12, y, W - 24, 78, id); y += 86;
    }
    if (!n) wrap(20, y, W - 40, linkUp ? "The station has not said yet. It may need its restart." : why(), 3, DIM, 1);
  }
  scrollMax = y + scroll - H + 10; clipTop = 0; bar(hp == HP_HOME ? "STARNET" : hp == HP_NEEDS ? "NEEDS YOU" : hp == HP_WINGS ? "WINGS" : "CREW");
  box(0, 56, W, 32, BG); int nd = needCount();
  for (int i = 0; i < HP_N; i++) { char l[24]; if (i == HP_NEEDS && (nd || fresh)) snprintf(l, sizeof l, "NEEDS %d", nd + fresh); else snprintf(l, sizeof l, "%s", HPNAME[i]); px c = i == hp ? INK : i == HP_NEEDS && (nd || fresh) ? WARN : DIM; mid(i * 120, 120, 64, l, 2, c); if (i == hp) box(i * 120 + 20, 84, 80, 3, ACC); }
}
// A full page of the station's, drawn from its lines: title; h heading; k label, value; t words; bar; g a graph;
// l a row to tap (path, name, summary, status), which opens that page in turn (3 Dec: Starnet's data).
static void drawView(void) {
  static char t[720]; char ti[32] = "..."; int y = 70 - scroll; clipTop = 58; nHits = 0;
  if (viewState != 1) wrap(20, 90, W - 40, viewState ? view : "Asking the station", 3, viewState ? BAD : DIM, 1);
  else for (const char *p = view; *p;) {
    const char *e = strchr(p, '\n'); if (!e) e = p + strlen(p); int n = (int)(e - p); if (n > 719) n = 719; memcpy(t, p, n); t[n] = 0; p = *e ? e + 1 : e;
    char *a = field(t, 1), *b = a ? field(a, 1) : 0, *c = b ? field(b, 1) : 0; ends(t); ends(a); ends(b); if (!a) continue;
    if (!strcmp(t, "title")) snprintf(ti, sizeof ti, "%s", a);
    else if (!strcmp(t, "h")) { y += 10; box(12, y, W - 24, 3, EDGE); wrap(12, y + 12, W - 24, a, 3, ACC, 1); y += 20 + wrap(0, 0, W - 24, a, 3, 0, 0); }
    else if (!strcmp(t, "k")) { textn(20, y, a, 38, 2, DIM); y += 22; if (b && *b) y += wrap(20, y, W - 40, b, 3, INK, 1); y += 8; }
    else if (!strcmp(t, "t")) y += wrap(20, y, W - 40, a, 2, INK, 1) + 12;
    else if (!strcmp(t, "bar") && b) { int v = atoi(b); textn(20, y, a, 24, 2, DIM); if (c) text(W - 20 - tw(c, 2), y, c, 2, INK); box(20, y + 24, W - 40, 26, EDGE); box(20, y + 24, (W - 40) * (v < 0 ? 0 : v > 100 ? 100 : v) / 100, 26, ACC); y += 62; }
    else if (!strcmp(t, "g") && b) {
      textn(20, y, a, 38, 2, DIM); y += 24; frame(12, y, W - 24, 126, PANEL, EDGE); int cnt = 1; for (char *q = b; *q; q++) if (*q == ',') cnt++;
      int cw = (W - 44) / cnt; if (cw < 1) cw = 1; char *q = b; for (int i = 0; i < cnt && q; i++) { int v = atoi(q), hh = v * 110 / 100; if (hh < 1) hh = 1; box(22 + i * cw, y + 118 - hh, cw > 2 ? cw - 1 : cw, hh, ACC); q = strchr(q, ','); if (q) q++; }
      y += 138;
    }
    else if (!strcmp(t, "l") && b) {
      char *d = c ? field(c, 1) : 0; if (d) ends(c);
      int off = d && !strcmp(d, "off"); px e = d && !strcmp(d, "bad") ? BAD : d && !strcmp(d, "warn") ? WARN : EDGE;
      int hs = c && *c ? wrap(0, 0, W - 84, c, 2, 0, 0) : 0, hh = 48 + hs + 10;
      frame(12, y, W - 24, hh, PANEL, e); textn(28, y + 12, b, 22, 3, off ? DIM : INK); text(W - 46, y + 12, ">", 3, off ? EDGE : ACC);
      if (hs) wrap(28, y + 48, W - 84, c, 2, DIM, 1);
      hit(12, y, W - 24, hh, a); y += hh + 8;
    }
  }
  scrollMax = y + scroll - H + 10; clipTop = 0; bar(ti);
}
// The pull-down bar: what the phone itself is set to. Pulled from the top edge on any page.
static void drawShade(void) {
  char t[64]; box(0, 56, W, H - 56, RGB(4, 7, 14)); bar("THIS PHONE");
  frame(12, 66, 456, 84, PANEL, ACC); if (set.vol) snprintf(t, sizeof t, "VOLUME %d", set.vol); else snprintf(t, sizeof t, "SILENT"); text(28, 78, t, 3, set.vol ? INK : WARN); for (int i = 0; i < 10; i++) box(28 + i * 43, 112, 36, 26, i < set.vol ? ACC : EDGE);
  frame(12, 160, 222, 76, PANEL, EDGE); mid(12, 222, 174, "-", 6, INK); frame(246, 160, 222, 76, PANEL, EDGE); mid(246, 222, 174, "+", 6, INK);
  static const char *N[8] = { "SILENT", "WIFI", "SOUND + LIGHT", "BUTTONS", "ABOUT", "POWER", "AUTO-ROTATE", "UPRIGHT" };
  for (int i = 0; i < 8; i++) {
    int x = i % 2 ? 246 : 12, y = 246 + i / 2 * 94; px e = EDGE; t[0] = 0;
    if (i == 0) { snprintf(t, sizeof t, set.vol ? "Off" : "ON"); if (!set.vol) e = WARN; }
    else if (i == 1) { snprintf(t, sizeof t, "%.14s", wv.state == WIFI_ON ? wv.ssid : wv.state == WIFI_NONE ? (!strncmp(wv.why, "Waking", 6) ? "Waking" : "None here") : wv.state == WIFI_JOINING || wv.state == WIFI_ADDRESS ? "Joining" : "Not joined"); e = wv.state == WIFI_ON ? ACC : wv.state == WIFI_NONE ? EDGE : WARN; }
    else if (i == 2) snprintf(t, sizeof t, "%.14s", lit ? LIGHT_LOOK[lit] : "Light off");
    else if (i == 3) snprintf(t, sizeof t, "Their jobs");
    else if (i == 4) snprintf(t, sizeof t, "%d MB free", readKb("/proc/meminfo", "MemAvailable:") / 1024);
    else if (i == 5) snprintf(t, sizeof t, "Switch off");
    else if (i == 6) { snprintf(t, sizeof t, tn.autoTurn ? "On" : "Off"); if (tn.autoTurn) e = ACC; }
    else snprintf(t, sizeof t, tn.upsideDown ? "Upside down" : "As it came");
    frame(x, y, 222, 84, PANEL, e); text(x + 14, y + 12, N[i], 2, ACC); text(x + 14, y + 42, t, 3, INK);
  }
  if (batt >= 0) snprintf(t, sizeof t, full ? "BATTERY FULL" : stopped ? "NOT CHARGING, %d%%" : plugged ? "CHARGING, %d%%" : "BATTERY %d%%", batt); else snprintf(t, sizeof t, full ? "BATTERY FULL" : stopped ? "NOT CHARGING" : plugged ? "CHARGING" : "NO BATTERY READ"); mid(0, W, 626, t, 3, batt >= 0 && batt <= 15 && !plugged ? BAD : INK);
  snprintf(t, sizeof t, linkUp ? "LINKED TO THE NAS" : "NOT LINKED: %s", why()); mid(0, W, 664, t, 2, linkUp ? ACC : BAD);
  mid(0, W, 694, !tn.autoTurn ? "THE SCREEN STAYS AS UPRIGHT SAYS" : tiltPath[0] ? "THE SCREEN TURNS WITH THE PHONE" : "NO TILT SENSOR: UPRIGHT IS USED", 2, DIM);
  mid(0, W, 740, "PUSH UP, OR PRESS BACK", 2, DIM);
}
static void volTo(int n);
static void tapShade(int x, int y) {
  if (y >= 160 && y < 236) { volTo(set.vol + (x < 240 ? -1 : 1)); return; }
  if (y < 246 || y >= 246 + 4 * 94) return;
  int i = (y - 246) / 94 * 2 + (x >= 240); buzz();
  if (i == 6) { tn.autoTurn = !tn.autoTurn; keepSet(); logf_("AUTOROTATE %d\n", tn.autoTurn); tiltSet(); turnLook(); return; }
  if (i == 7) { tn.upsideDown = !tn.upsideDown; keepSet(); logf_("UPRIGHT %s\n", tn.upsideDown ? "UPSIDE DOWN" : "AS IT CAME"); turnLook(); return; }
  if (i == 0) volTo(set.vol ? 0 : set.lastVol); else go(i == 1 ? WIFI : i == 2 ? SOUND : i == 3 ? KEYMAP : i == 4 ? DEVICE : OFF);
}
static void openView(const char *id) { pthread_mutex_lock(&mu); snprintf(viewId, sizeof viewId, "%s", id); view[0] = 0; viewState = 0; pthread_mutex_unlock(&mu); viewBackN = 0; logf_("VIEW %s\n", id); page = page == VIEW ? HOME : page; go(VIEW); }
static void tapHome(int x, int y) {
  if (y >= 56 && y < 90) { int i = x / 120; if (i != hp) { hp = i; scroll = 0; buzz(); logf_("HP %d\n", hp); } return; }
  for (int i = 0; i < nHits; i++) { struct hit *q = &hits[i]; if (x < q->x || x >= q->x + q->w || y < q->y || y >= q->y + q->h) continue; buzz();
    if (!strcmp(q->id, "odin")) go(ODIN); else if (!strcmp(q->id, "pcs")) go(NODES); else if (!strcmp(q->id, "jobs")) go(JOBS);
    else if (!strcmp(q->id, "needs")) { hp = HP_NEEDS; scroll = 0; logf_("HP %d\n", hp); } else openView(q->id); return; }
}
// A row on a page opens its own page, and BACK comes back here (goBack), up to eight deep.
static void tapView(int x, int y) {
  for (int i = 0; i < nHits; i++) { struct hit *q = &hits[i]; if (x < q->x || x >= q->x + q->w || y < q->y || y >= q->y + q->h) continue; buzz();
    if (viewBackN == 8) { memmove(viewBack[0], viewBack[1], sizeof viewBack[0] * 7); memmove(viewBackAt, viewBackAt + 1, sizeof viewBackAt[0] * 7); viewBackN = 7; }
    viewBackAt[viewBackN] = scroll;
    pthread_mutex_lock(&mu); snprintf(viewBack[viewBackN++], sizeof viewBack[0], "%s", viewId); snprintf(viewId, sizeof viewId, "%s", q->id); view[0] = 0; viewState = 0; pthread_mutex_unlock(&mu);
    scroll = 0; logf_("VIEW %s\n", viewId); poke(); return; }
}
// ---- the button test, this phone, power ---------------------------------------------------
static void drawKeys(void) {
  bar("BUTTONS"); char n[16];
  for (int i = 0; i < K_N; i++) {
    int y = 68 + i * 72; frame(12, y, W - 24, 64, kDown[i] ? RGB(20, 110, 100) : PANEL, kCount[i] ? ACC : EDGE);
    text(30, y + 20, KNAME[i], 3, INK); snprintf(n, sizeof n, "%d", kCount[i]); text(W - 40 - tw(n, 3), y + 20, n, 3, kCount[i] ? ACC : DIM);
  }
  frame(12, 660, W - 24, 110, PANEL, WARN); mid(0, W, 698, "DONE", 5, INK);
}
// BUTTONS: each key, its job when pressed and when held. A touch on either opens the list of jobs to choose from.
enum { KM_TOP = 150, KM_ROW = 112 };
static void drawKeymap(void) {
  bar("BUTTONS");
  frame(12, 64, 184, 76, PANEL, EDGE); mid(12, 184, 90, "TEST THEM", 3, INK); frame(204, 64, 264, 76, PANEL, EDGE); mid(204, 264, 90, "AS THEY CAME", 3, INK);
  clipTop = 146; int y0 = KM_TOP - scroll;
  for (int k = 0; k < K_N; k++) {
    int y = y0 + k * KM_ROW; frame(12, y, W - 24, KM_ROW - 6, PANEL, EDGE); text(26, y + 10, KSHOW[k], 3, INK);
    for (int c = 0; c < 2; c++) { int a = c ? km.hold[k] : km.press[k], x = c ? 246 : 20;
      frame(x, y + 40, 214, 60, BG, a ? ACC : EDGE); text(x + 10, y + 47, c ? "HELD" : "PRESSED", 2, DIM); text(x + 10, y + 68, ASHORT[a], 3, a ? INK : DIM); }
  }
  scrollMax = KM_TOP + K_N * KM_ROW + 10 - H; if (scrollMax < 0) scrollMax = 0; clipTop = 0;
}
static void drawPick(void) {
  bar(KSHOW[pickKey]); text(20, 66, pickHold ? "WHEN HELD, IT DOES:" : "WHEN PRESSED, IT DOES:", 3, DIM);
  int cur = pickHold ? km.hold[pickKey] : km.press[pickKey];
  for (int a = 0; a < A_N; a++) { int y = 94 + a * 54; frame(12, y, W - 24, 50, PANEL, a == cur ? ACC : EDGE); text(28, y + 13, ALONG[a], 3, a == cur ? ACC : INK); }
  if (ms() < refusedUntil) { frame(24, 250, W - 48, 250, PANEL, WARN); mid(24, W - 48, 278, "NOT ALLOWED", 4, WARN); wrap(48, 340, W - 96, "One side button must turn the screen on, or nothing could wake it.", 3, INK, 1); }
}
static void drawDevice(void) {
  bar("THIS PHONE"); char v[8][64]; struct stat st = { 0 }; stat("/init", &st); long long up = ms() / 1000;
  snprintf(v[0], 64, "%d MB", readKb("/proc/meminfo", "MemTotal:") / 1024); snprintf(v[1], 64, "%d MB", readKb("/proc/meminfo", "MemAvailable:") / 1024);
  snprintf(v[2], 64, "%d KB", readKb("/proc/self/status", "VmRSS:")); snprintf(v[3], 64, "%d KB", (int)(st.st_size / 1024));
  snprintf(v[4], 64, "%lld.%lld s", bootMs / 1000, bootMs / 100 % 10); snprintf(v[5], 64, "%d:%02d:%02d", (int)(up / 3600), (int)(up / 60 % 60), (int)(up % 60));
  snprintf(v[6], 64, "%s:%d", stationIp, stationPort); snprintf(v[7], 64, "%s", linkUp ? "linked" : why());
  static const char *k[8] = { "MEMORY", "FREE", "STARNET OS USES", "ITS SIZE", "BOOTED IN", "ON FOR", "STATION", "LINK" };
  for (int i = 0; i < 8; i++) { text(20, 76 + i * 84, k[i], 2, DIM); text(20, 100 + i * 84, v[i], 4, INK); }
}
static void drawOff(void) {
  bar("POWER"); frame(40, 160, 400, 140, PANEL, BAD); mid(0, W, 212, "SWITCH OFF", 5, INK);
  frame(40, 340, 400, 140, PANEL, WARN); mid(0, W, 392, "RESTART", 5, INK); frame(40, 520, 400, 140, PANEL, ACC); mid(0, W, 572, "CANCEL", 5, INK);
}
// Holding the power key 10 s switches the phone off, whatever the keys' jobs (Vereonix, 8 Dec: "holding the power (screen
// lock button) for 10 seconds should turn the device off completely, as currently I keep having to remove the
// battery every time"). It is not one of km's jobs: like the hard switch off every phone has, it stays on that key,
// and on every page. From 3 s a count is drawn over everything, big; letting go before 10 s ends it (and leaves the
// power menu the 1.5 s hold opened). The kernel keeps a second one at 12 s for when Starnet OS cannot
// (power-key-off.c), and its switch off asks the radio side as Windows does (dex-battery.c).
#define OFF_SHOW_MS 3000
#define OFF_AT_MS 10000
static long long pwrAt, offErrUntil; static int pwrShown, offNow, offErr;
static void drawOffHold(void) {
  if (offNow || ms() < offErrUntil || pwrShown) box(0, 0, W, H, BG);                 // nothing else, for a clear read
  if (offNow) { frame(20, 240, W - 40, 300, PANEL, BAD); mid(0, W, 350, "SWITCHING OFF", 5, INK); return; }
  if (ms() < offErrUntil) { char e[40]; snprintf(e, sizeof e, "%.38s", strerror(offErr));
    frame(20, 240, W - 40, 300, PANEL, BAD); mid(0, W, 290, "COULD NOT", 5, BAD); mid(0, W, 350, "SWITCH OFF", 5, BAD); mid(0, W, 440, e, 2, INK); return; }
  if (!pwrShown) return;
  long long t = pwrAt ? ms() - pwrAt : OFF_AT_MS; int left = (int)((OFF_AT_MS - t + 999) / 1000); if (left < 1) left = 1;
  char n[4]; snprintf(n, sizeof n, "%d", left);
  frame(20, 180, W - 40, 440, PANEL, BAD); mid(0, W, 216, "KEEP HOLDING", 5, INK); mid(0, W, 270, "TO SWITCH OFF", 5, INK);
  mid(0, W, 340, n, 20, BAD); mid(0, W, 560, "LET GO TO CANCEL", 3, DIM);
}
static void draw(void) {
  clipTop = 0; clipBot = H; box(0, 0, W, H, screenOn ? BG : 0); scrollMax = 0;
  if (!screenOn) return;
  wifi_look(&wv);
  pthread_mutex_lock(&mu);
  switch (page) { case WIFI: drawWifi(); break; case PASS: drawPass(); break; case LOCK: drawLock(); break; case HOME: drawHome(); break; case ODIN: drawOdin(); break; case NODES: drawList("COMPUTERS", "node", 1); break;
    case JOBS: drawList("JOBS", "job", 0); break; case KEYS: drawKeys(); break; case DEVICE: drawDevice(); break; case OFF: drawOff(); break; case SOUND: drawSound(); break; case LIGHT: drawLight(); break; case VIEW: drawView(); break;
    case KEYMAP: drawKeymap(); break; case PICK: drawPick(); break; }
  if (shade) drawShade();
  pthread_mutex_unlock(&mu);
  if (ms() < volUntil) { frame(60, 60, 360, 90, PANEL, ACC); text(80, 76, set.vol ? "VOLUME" : "SILENT", 2, set.vol ? DIM : WARN); for (int i = 0; i < 10; i++) box(80 + i * 32, 104, 26, 26, i < set.vol ? ACC : EDGE); }
  drawOffHold();
}
// ---- touch and keys -----------------------------------------------------------------------
static void off(int cmd) { logf_("POWER %s\n", cmd == RB_AUTOBOOT ? "RESTART" : "OFF"); sync(); reboot(cmd); }
static void logKeymap(void) {
  char t[96]; int n = snprintf(t, sizeof t, "KEYMAP p="); for (int k = 0; k < K_N; k++) n += snprintf(t + n, sizeof t - n, k ? ",%d" : "%d", km.press[k]);
  n += snprintf(t + n, sizeof t - n, " h="); for (int k = 0; k < K_N; k++) n += snprintf(t + n, sizeof t - n, k ? ",%d" : "%d", km.hold[k]); logf_("%s\n", t);
}
static void setKey(int k, int hold, int a) {
  unsigned char p[K_N], h[K_N]; memcpy(p, km.press, K_N); memcpy(h, km.hold, K_N); (hold ? h : p)[k] = (unsigned char)a;
  if (!mapOk(p, h)) { refusedUntil = ms() + 5000; logf_("KEYMAP refused\n"); sound(S_WRONG); return; }
  memcpy(km.press, p, K_N); memcpy(km.hold, h, K_N); keepSet(); logf_("KEYMAP %s %s %s\n", KNAME[k], hold ? "hold" : "press", ALONG[a]); refusedUntil = 0; goBack();
}
static void tapKeymap(int x, int y) {
  if (y >= 64 && y < 140) { buzz(); if (x < 200) go(KEYS); else { keysAsCame(); keepSet(); logf_("KEYMAP as they came\n"); } return; }
  int r = y + scroll - KM_TOP; if (y < 146 || r < 0) return;
  int k = r / KM_ROW, yy = r % KM_ROW; if (k >= K_N || yy < 40 || yy >= 100) return;
  buzz(); pickKey = k; pickHold = x >= 240; refusedUntil = 0; go(PICK);
}
static void tapPick(int x, int y) { (void)x; int a = (y - 94) / 54; if (y < 94 || a >= A_N) return; buzz(); setKey(pickKey, pickHold, a); }
static void tap(int x, int y) {
  if (shade) { tapShade(x, y); return; }
  if (page == LOCK) go(HOME);
  else if (page == HOME) tapHome(x, y);
  else if (page == ODIN) { if (kbOn && y >= KBY) tapKb(x, y); else if (y >= (kbOn ? KBY - 70 : H - 84)) kbOn = 1; }
  else if (page == KEYS) { if (y > 660) goBack(); }
  else if (page == WIFI) tapWifi(x, y);
  else if (page == SOUND) tapSound(x, y);
  else if (page == LIGHT) { int i = (y - 66) / 104 + 1; if (y >= 66 && i < L_N && hasLight) { buzz(); tryWhat = i; tryUntil = ms() + 8000; } }
  else if (page == PASS) { if (y >= KBY) tapKb(x, y); }
  else if (page == OFF) { if (y > 520) goBack(); else if (y > 340 && y < 480) off(RB_AUTOBOOT); else if (y > 160 && y < 300) off(RB_POWER_OFF); }
  else if (page == KEYMAP) tapKeymap(x, y);
  else if (page == PICK) tapPick(x, y);
  else if (page == VIEW) tapView(x, y);
}
static void setScreen(int on) {
  pthread_mutex_lock(&mu); screenOn = on; if (on) pthread_cond_signal(&cv); pthread_mutex_unlock(&mu);
  wifi_awake(on); tiltSet();
  mic_off(); tryUntil = 0; if (page == PASS) memset(pass, 0, sizeof pass);
  shade = 0; hp = 0;
  if (on) { memset(pass, 0, sizeof pass); page = LOCK; backN = 0; kbOn = 0; pthread_mutex_lock(&mu); chatOpen = 0; pthread_mutex_unlock(&mu); poke(); }
  int f = open("/sys/class/backlight/panel/bl_power", O_WRONLY); if (f >= 0) { (void)!write(f, on ? "0" : "4", 1); close(f); }
  logf_("SCREEN %s\n", on ? "ON" : "OFF");
}
// A job done, whichever key it is on. With the screen off only waking does anything; on the lock screen only what
// needs no unlocking (the screen, the sound, Odin, the power menu), as before the jobs could be moved.
static void act(int a) {
  if (!a) return;
  if (!screenOn) { if (a == A_SCREEN) setScreen(1); else if (a == A_POWER) { setScreen(1); page = HOME; backN = 0; go(OFF); } return; }
  if (page == LOCK && a != A_SCREEN && a != A_VOLUP && a != A_VOLDN && a != A_SILENT && a != A_ODIN && a != A_POWER) return;
  switch (a) {
    case A_SCREEN: setScreen(0); break;
    case A_HOME: shade = 0; if (hp || scroll) { hp = 0; scroll = 0; logf_("HP 0\n"); } go(HOME); break;
    case A_BACK: goBack(); break;
    case A_ODIN: shade = 0; if (page == LOCK) { page = HOME; backN = 0; } if (page == ODIN) kbOn = 1; else go(ODIN); break;
    case A_VOLUP: case A_VOLDN: volTo(set.vol + (a == A_VOLUP ? 1 : -1)); volUntil = ms() + 1500; break;
    case A_SILENT: volTo(set.vol ? 0 : set.lastVol); volUntil = ms() + 1500; break;
    case A_PCS: go(NODES); break;
    case A_JOBS: go(JOBS); break;
    case A_NEEDS: shade = 0; if (page != HOME) go(HOME); hp = HP_NEEDS; scroll = 0; logf_("HP %d\n", hp); break;
    case A_SHADE: if (page != OFF && page != PASS) { shade = !shade; logf_("SHADE %d\n", shade); } break;
    case A_POWER: if (page == LOCK) { page = HOME; backN = 0; } go(OFF); break;
  }
}
// What each key does is km's, never fixed here. A key with a job when held does its pressed job on letting go (held
// 1.5 s, the held one instead); one without does it at once. The camera's half press waits for letting go too, and is
// dropped if the full press came: a full press always goes through the half. The touch keys are dead while the screen
// is off, as on the phone, and buzz when touched, whatever their job.
static void press(int k, int on) {
  if (kDown[k] == on) return;
  kDown[k] = on; if (on) kCount[k]++;
  logf_("KEY %s %s\n", KNAME[k], on ? "down" : "up");
  if (k == K_PWR) {                                                     // the 10 s switch off, before any job (above)
    if (on) { pwrAt = ms(); pwrShown = 0; }
    else { int was = pwrShown; pwrAt = 0; pwrShown = 0;
      if (was) { holdAt[k] = 0; held[k] = 1; if (page == OFF) goBack(); logf_("POWER HELD, let go: not switched off\n"); return; } }
  }
  if (k >= K_BACK) { if (!screenOn) return; if (on) buzz(); }
  if (screenOn && page == KEYS) { holdAt[k] = 0; return; }       // the test page only counts
  if (k == K_CAM && on) { halfFull = 1; holdAt[K_HALF] = 0; }
  if (on) {
    held[k] = 0;
    if (k == K_HALF) { halfFull = 0; holdAt[k] = km.hold[k] ? ms() : 0; return; }
    if (km.hold[k]) { holdAt[k] = ms(); return; }
    act(km.press[k]); return;
  }
  long long t = holdAt[k]; holdAt[k] = 0;
  if (held[k]) return;
  if (k == K_HALF) { if (!halfFull) act(km.press[k]); return; }
  if (t) act(km.press[k]);
}
static void holds(void) { for (int k = 0; k < K_N; k++) if (holdAt[k] && ms() - holdAt[k] > 1500) { holdAt[k] = 0; held[k] = 1; act(km.hold[k]); } }
static int holding(void) { if (pwrAt) return 1; for (int k = 0; k < K_N; k++) if (holdAt[k]) return 1; return 0; }
// The power key held: the count from 3 s, the switch off at 10 s (above drawOffHold). off() returns only if the
// kernel refused (as PID 1, a switch off that works never comes back).
static void show(void);
static void powerHold(void) {
  if (!pwrAt) return;
  long long t = ms() - pwrAt;
  if (t >= OFF_SHOW_MS && !pwrShown) { pwrShown = 1; offErrUntil = 0; if (!screenOn) setScreen(1); logf_("POWER HELD: switching off at 10 s unless let go\n"); buzz(); }
  if (t < OFF_AT_MS) return;
  pwrAt = 0; offNow = 1; logf_("POWER HELD 10 S\n"); draw(); show(); vibrate(300);
  off(RB_POWER_OFF);
  offErr = errno; offNow = 0; pwrShown = 0; offErrUntil = ms() + 8000; logf_("POWER OFF REFUSED: %s\n", strerror(offErr));
}
// The second code in each pair is the sandbox's stand-in: its keyboard cannot send the phone's own.
static int keyOf(int c) {
  switch (c) { case KEY_VOLUMEUP: return K_UP; case KEY_VOLUMEDOWN: return K_DN; case KEY_POWER: return K_PWR; case KEY_BACK: return K_BACK;
    case KEY_HOMEPAGE: case KEY_HOME: return K_START; case KEY_SEARCH: case KEY_FIND: return K_SEARCH;
    case KEY_CAMERA_FOCUS: case KEY_F11: return K_HALF; case KEY_CAMERA: case KEY_F12: return K_CAM; }
  return -1;
}
static void typeKey(int c) {
  static const char *r[] = { "qwertyuiop", "asdfghjkl", "zxcvbnm" }; static const int b[] = { KEY_Q, KEY_A, KEY_Z };
  if (page != ODIN && page != PASS) return;
  for (int i = 0; i < 3; i++) if (c >= b[i] && c < b[i] + (int)strlen(r[i])) put(r[i][c - b[i]]);
  if (c == KEY_SPACE) put(' '); if (c == KEY_DOT) put('.'); if (c == KEY_COMMA) put(','); if (c == KEY_BACKSPACE) del(); if (c == KEY_ENTER) sendIt();
  if (c >= KEY_1 && c <= KEY_0) put("1234567890"[c - KEY_1]);
}
static void touch(int on) {
  if (on && !down) { down = 1; x0 = tx; y0 = ty; moved = 0; sc0 = scroll; }
  else if (!on && down) { down = 0; int dx = tx - x0, dy = ty - y0;
    if (!screenOn) return;
    if (!moved) tap(x0, y0);
    else if (page == LOCK) { if (dy < -120) go(HOME); }
    else if (shade) { if (dy < -100) { shade = 0; logf_("SHADE 0\n"); } }
    else if (y0 < 60 && dy > 100 && page != OFF && page != PASS) { shade = 1; scroll = sc0; logf_("SHADE 1\n"); }
    else if (page == HOME && abs(dx) > 90 && abs(dx) > 2 * abs(dy)) { hp = (hp + (dx < 0 ? 1 : HP_N - 1)) % HP_N; scroll = 0; logf_("HP %d\n", hp); } }
}
static void drag(void) {
  if (!down) return;
  if (abs(ty - y0) > 14 || abs(tx - x0) > 14) moved = 1;
  if (moved && !shade && y0 >= 60 && (page == ODIN || page == NODES || page == JOBS || page == WIFI || page == HOME || page == VIEW || page == KEYMAP) && (page != HOME || abs(ty - y0) > abs(tx - x0))) { scroll = sc0 + (page == ODIN ? ty - y0 : y0 - ty); if (scroll > scrollMax) scroll = scrollMax; if (scroll < 0) scroll = 0; }
}

// ---- the cable's hands and eyes (5 Dec, cable.c) -------------------------------------------
// the build PC presses keys and touches the screen down the cable. The cable's thread only queues them and wakes the main loop,
// which does them as if they came from the phone's own keys and glass, so the pages are only ever touched by one thread.
struct cin { int kind, a, b, c, d; }; static struct cin cq[16]; static int cqN; static pthread_mutex_t cqm = PTHREAD_MUTEX_INITIALIZER;
int os_key(const char *s) {
  static const char *nm[K_N] = { "volup", "voldown", "power", "half", "camera", "back", "start", "search" };
  for (int k = 0; k < K_N; k++) if (!strcmp(s, nm[k])) return k;
  return !strcmp(s, "home") ? K_START : !strcmp(s, "lock") ? K_PWR : -1;
}
void os_input(int kind, int a, int b, int c, int d) {
  pthread_mutex_lock(&cqm); if (cqN < 16) cq[cqN++] = (struct cin){ kind, a, b, c, d }; pthread_mutex_unlock(&cqm);
  (void)!write(wake[1], "c", 1);
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int cableInput(void) {
  struct cin q[16]; pthread_mutex_lock(&cqm); int n = cqN; memcpy(q, cq, n * sizeof *q); cqN = 0; pthread_mutex_unlock(&cqm);
  for (int i = 0; i < n; i++) {
    struct cin *e = &q[i];
    if (e->kind == 0) { if (e->a < 0 || e->a >= K_N) continue; if (e->b != 2) press(e->a, 1); if (e->b != 1) press(e->a, 0); continue; }   // press() logs KEY
    if (down) continue;                    // a finger on the glass wins
    int ax_ = clampi(e->a, 0, W - 1), ay_ = clampi(e->b, 0, H - 1), bx = clampi(e->c, 0, W - 1), by = clampi(e->d, 0, H - 1);
    if (e->kind == 1) logf_("CABLE TAP %d %d\n", ax_, ay_); else logf_("CABLE SWIPE %d %d TO %d %d\n", ax_, ay_, bx, by);
    tx = ax_; ty = ay_; touch(1);
    if (e->kind == 2) for (int s = 1; s <= 8; s++) { tx = ax_ + (bx - ax_) * s / 8; ty = ay_ + (by - ay_) * s / 8; drag(); }
    touch(0);
  }
  return n;
}
// What Starnet OS is doing, as lines, for the cable's "state". Read from the cable's thread: the station's strings are
// copied under their lock, the rest are single numbers.
int os_status(char *o, int max) {
  static const char *PG[] = { "LOCK", "HOME", "ODIN", "NODES", "JOBS", "KEYS", "DEVICE", "OFF", "WIFI", "PASS", "SOUND", "LIGHT", "KEYMAP", "VIEW", "PICK" };
  static const char *HPN[] = { "HOME", "NEEDS", "WINGS", "CREW" };
  static const char *WS[] = { "NONE", "OFF", "LOOKING", "JOINING", "ADDRESS", "ON", "WRONG", "LOST" };
  static struct wifi_view v; wifi_look(&v); char nw[64], vid[96]; int up;
  pthread_mutex_lock(&mu); snprintf(nw, sizeof nw, "%s", netWhy); snprintf(vid, sizeof vid, "%s", viewId); up = linkUp; pthread_mutex_unlock(&mu);
  int n = 0, pg = page, h = hp, l = lit; long long t = ms();
#define S_(...) do { if (n < max) n += snprintf(o + n, max - n, __VA_ARGS__); } while (0)
  S_("page %s%s%s, home page %s%s\n", pg >= 0 && pg <= PICK ? PG[pg] : "?", pg == VIEW ? " " : "", pg == VIEW ? vid : "", h >= 0 && h < HP_N ? HPN[h] : "?", shade ? ", the bar pulled down" : "");
  S_("screen %s, drawn %s, auto-rotate %d, upright %s\n", screenOn ? "on" : "off", turned ? "upside down" : "as it came", tn.autoTurn, tn.upsideDown ? "upside down" : "as it came");
  S_("ready %lld ms after the kernel started us, up %lld s since\n", bootMs, bootMs ? (t - bootMs) / 1000 : 0);
  { char vs[200]; os_version(vs, sizeof vs); S_("version %s\n", vs); }
  if (batt >= 0) S_("battery %d%%", batt); else S_("battery no figure");
  S_(", %s%s\n", full ? "FULL" : stopped ? "HELD (a cable in, not charging)" : plugged ? "CHARGING" : power ? "on battery" : "no power supply driver", radioSilent ? ", the radio side SILENT" : "");
  if (radioNo >= 0) S_("radio side said %d yes, %d no%s", radioYes, radioNo, radioNo ? "" : "\n"); if (radioNo > 0) S_(", the first no to 0x%x\n", radioFirstNo);
  if (report) for (int i = 0; i < 3; i++) if (rep[i][0]) S_("report %s\n", rep[i]);
  S_("wifi %s", v.state >= 0 && v.state <= WIFI_LOST ? WS[v.state] : "?");
  if (v.ssid[0]) S_(" \"%s\"", v.ssid); if (v.ip[0]) S_(" %s", v.ip); if (v.state == WIFI_ON) S_(", %d bars", v.bars);
  S_(", %d networks seen, %d scans%s%s\n", v.n, v.scans, v.why[0] ? ": " : "", v.why);
  S_("station %s:%d, link %s%s%s\n", stationIp, stationPort, up ? "up" : "down", up ? "" : ": ", up ? "" : nw);
  S_("light %s, motor %s, tilt %s\n", l >= 0 && l < L_N ? LIGHT_NAME[l] : "?", motor >= 0 ? "yes" : "no", tiltPath[0] ? tiltPath : "none");
  S_("keys pressed since start:"); for (int k = 0; k < K_N; k++) S_(" %s %d%s", KNAME[k], kCount[k], kDown[k] ? " (down)" : ""); S_("\n");
  S_("store %s at %lld\n", store_path[0] ? store_path : "none", store_at);
#undef S_
  return n < max ? n : max - 1;
}

// ---- bringing the machine up ------------------------------------------------------------
static void mods(void) {                   // the sandbox's kernel keeps its drivers apart; the phone's own will have them built in
  char b[2048], p[96]; int f = open("/mods/list", O_RDONLY); if (f < 0) return;
  int n = read(f, b, sizeof b - 1); close(f); if (n < 0) return; b[n] = 0;
  for (char *s = strtok(b, "\n"); s; s = strtok(0, "\n")) { snprintf(p, sizeof p, "/mods/%s", s); int m = open(p, O_RDONLY); if (m < 0 || syscall(SYS_finit_module, m, "", 0)) logf_("MOD %s: %s\n", s, strerror(errno)); if (m >= 0) close(m); }
}
static void arg(const char *cmd, const char *key, char *out, int max) {
  const char *p = strstr(cmd, key); if (!p) return; p += strlen(key); int n = strcspn(p, " \n"); if (n >= max) n = max - 1; memcpy(out, p, n); out[n] = 0;
}
static void net(void) {
  char cmd[1024] = "", ip[32] = "", gw[32] = "", st[48] = ""; int f = open("/proc/cmdline", O_RDONLY), n = read(f, cmd, sizeof cmd - 1); close(f); if (n > 0) cmd[n] = 0;
  arg(cmd, "starnet.ip=", ip, sizeof ip); arg(cmd, "starnet.gw=", gw, sizeof gw); arg(cmd, "starnet.station=", st, sizeof st);
  if (st[0]) { char *c = strchr(st, ':'); if (c) { *c = 0; stationPort = atoi(c + 1); } snprintf(stationIp, sizeof stationIp, "%s", st); }
  if (!ip[0]) return;
  if (set_ip("eth0", ip, "255.255.255.0", gw[0] ? gw : 0)) logf_("NET address: %s\n", strerror(errno));
}
static void storeArgs(void) {
  char cmd[1024] = "", st[80] = ""; int f = open("/proc/cmdline", O_RDONLY), n = f < 0 ? 0 : read(f, cmd, sizeof cmd - 1); if (f >= 0) close(f); if (n > 0) cmd[n] = 0;
  { char r[8] = ""; arg(cmd, "starnet.report=", r, sizeof r); report = r[0] == '1'; if (report) logf_("REPORT on\n"); }      // the first start's strip on the lock screen (4 Dec)
  arg(cmd, "starnet.store=", st, sizeof st); if (!st[0]) return;
  char *c = strchr(st, ':'); long long at = 0; if (c) { *c = 0; at = atoll(c + 1); } snprintf(store_path, sizeof store_path, "%s", st);
  // 8 Dec: a card not there in time meant "at 0", so every setting kept went over the card's first sectors, its
  // partition table and the start of the FAT that holds the NBH (seen on the phone: "STORE /dev/mmcblk0 not there",
  // then "at 0"). Now 5 s, not 2, and with no card nothing is kept this start: store_path empty, so every open fails
  if (at < 0) { unsigned long long size = 0; int d = -1;     // counted back from the end: the card needs a moment to appear
    for (int i = 0; i < 100 && (d = open(store_path, O_RDONLY | O_CLOEXEC)) < 0; i++) usleep(50000);
    if (d >= 0) { if (ioctl(d, BLKGETSIZE64, &size)) size = 0; close(d); }
    at = (long long)size + at;
    if (!size || at < 0) { logf_("STORE %s not there: nothing is kept this start\n", store_path); store_path[0] = 0; store_at = 0; return; } }
  store_at = at; logf_("STORE %s at %lld\n", store_path, store_at);
}
// starnet.cable=<tty>: the build PC's way in (5 Dec, cable.c). Started before the screen is looked for: with no screen it is the only way in.
static void cableArg(void) {
  char cmd[1024] = "", cb[48] = ""; int f = open("/proc/cmdline", O_RDONLY | O_CLOEXEC), n = f < 0 ? 0 : read(f, cmd, sizeof cmd - 1); if (f >= 0) close(f); if (n > 0) cmd[n] = 0;
  arg(cmd, "starnet.cable=", cb, sizeof cb); if (cb[0]) cable_start(cb);
  cable_net_start();                                                 // and over WiFi, when the image holds a key (6 Dec)
}
static unsigned char *fb; static struct fb_var_screeninfo fv; static struct fb_fix_screeninfo ff;
static int openFb(void) {
  for (int i = 0; i < 100; i++) { int f = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (f >= 0) { ioctl(f, FBIOGET_VSCREENINFO, &fv); ioctl(f, FBIOGET_FSCREENINFO, &ff);
      fv.activate = FB_ACTIVATE_NOW | FB_ACTIVATE_FORCE; if (ioctl(f, FBIOPUT_VSCREENINFO, &fv)) logf_("SCREEN mode: %s\n", strerror(errno)); ioctl(f, FBIOBLANK, FB_BLANK_UNBLANK);      // lit by us: not every kernel does it
      fb = mmap(0, ff.line_length * fv.yres, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0); if (fb == MAP_FAILED) { fb = 0; return 0; }
      logf_("SCREEN %dx%d at %d bits\n", fv.xres, fv.yres, fv.bits_per_pixel); return 1; }
    usleep(50000); }
  return 0;
}
// The picture to the screen; turned, the last row first and each row back to front, so it stands the other way up.
static void show(void) {
  int w = fv.xres < W ? (int)fv.xres : W, h = fv.yres < H ? (int)fv.yres : H; static px row[W];
  for (int y = 0; y < h; y++) {
    px *s = scr + (turned ? H - 1 - y : y) * W;
    if (turned) { for (int x = 0; x < W; x++) row[x] = s[W - 1 - x]; s = row; }
    if (fv.bits_per_pixel == 16) memcpy(fb + y * ff.line_length, s, w * 2);
    else if (fv.bits_per_pixel == 24) { unsigned char *d = fb + y * ff.line_length;      // a screen left packed by the bootloader
      for (int x = 0; x < w; x++) { px c = s[x]; d[3 * x] = (c & 31) * 255 / 31; d[3 * x + 1] = (c >> 5 & 63) * 255 / 63; d[3 * x + 2] = (c >> 11) * 255 / 31; } }
    else { uint32_t *d = (void *)(fb + y * ff.line_length); for (int x = 0; x < w; x++) { px c = s[x]; d[x] = (c >> 11) * 255 / 31 << 16 | (c >> 5 & 63) * 255 / 63 << 8 | (c & 31) * 255 / 31; } }
  }
}
static void soundChanged(void) { (void)!write(wake[1], "s", 1); }
static void wifiChanged(void) { (void)!write(wake[1], "w", 1); struct wifi_view v; wifi_look(&v); if (v.state == WIFI_ON) poke(); else if (v.state != WIFI_NONE) cutNet(); }
int main(void) {
  mount("proc", "/proc", "proc", 0, 0); mount("sys", "/sys", "sysfs", 0, 0); mount("dev", "/dev", "devtmpfs", 0, 0);
  int con = open("/dev/console", O_RDWR); if (con >= 0) { dup2(con, 0); dup2(con, 1); dup2(con, 2); if (con > 2) close(con); }
  logf_("STARNET OS starting\n"); versionLook(); mods();
  if (pipe2(wake, O_CLOEXEC | O_NONBLOCK)) logf_("no pipe\n");
  cableArg();
  int tty = open("/dev/tty0", O_RDWR | O_CLOEXEC); if (tty >= 0) ioctl(tty, 0x4B3A, 1);    // KDSETMODE graphics: no console text over the screen
  if (!openFb()) { logf_("NO SCREEN\n"); for (;;) pause(); }
  storeArgs(); recallSet(); logKeymap(); turned = tn.upsideDown; logf_("SCREENTURN auto=%d upright=%d\n", tn.autoTurn, tn.upsideDown); net(); wifi_start(wifiChanged); sound_volume(set.vol); sound_start(soundChanged); hasLight = light_start(); battery(); logf_("LIGHT %s, BATTERY %d\n", hasLight ? "yes" : "no", batt);
  pthread_condattr_t ca; pthread_condattr_init(&ca); pthread_condattr_setclock(&ca, CLOCK_MONOTONIC); pthread_cond_init(&cv, &ca);
  pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 32768); pthread_t th; pthread_create(&th, &at, netLoop, 0);
  struct pollfd p[9]; struct input_absinfo ax[8], ay[8]; int n = 1; p[0].fd = wake[0]; p[0].events = POLLIN;
  for (int i = 0; i < 8 && n < 9; i++) { char b[32]; snprintf(b, sizeof b, "/dev/input/event%d", i); int f = open(b, O_RDWR | O_NONBLOCK | O_CLOEXEC); if (f < 0) f = open(b, O_RDONLY | O_NONBLOCK | O_CLOEXEC); if (f < 0) continue;
    if (tiltLook(f)) { snprintf(tiltPath, sizeof tiltPath, "%s", b); close(f); continue; }     // its own thread opens it while it is wanted
    motorLook(f);
    memset(&ax[n - 1], 0, sizeof *ax); memset(&ay[n - 1], 0, sizeof *ay);
    if (ioctl(f, EVIOCGABS(ABS_MT_POSITION_X), &ax[n - 1]) || !ax[n - 1].maximum) ioctl(f, EVIOCGABS(ABS_X), &ax[n - 1]);
    if (ioctl(f, EVIOCGABS(ABS_MT_POSITION_Y), &ay[n - 1]) || !ay[n - 1].maximum) ioctl(f, EVIOCGABS(ABS_Y), &ay[n - 1]);
    p[n].fd = f; p[n].events = POLLIN; n++; }
  logf_("INPUTS %d\n", n - 1); logf_("MOTOR %s\n", motor >= 0 ? "yes" : access("/sys/class/leds/vibrator", F_OK) ? "none" : "as a light");
  logf_("TILT %s\n", tiltPath[0] ? tiltPath : "none"); if (tiltPath[0]) { pthread_t tt; pthread_create(&tt, &at, tiltLoop, 0); tiltSet(); }
  draw(); show(); sound(S_HELLO); bootMs = ms(); logf_("READY %lld ms\n", bootMs);
  int tdown = 0;
  for (;;) {
    // Awake: look again at the next minute mark or overlay's end. Screen off: wait for a key, however long.
    int wait = holding() ? 100 : !screenOn ? -1 : volUntil > ms() || refusedUntil > ms() || offErrUntil > ms() ? 200 : page == DEVICE || page == LOCK || page == HOME || page == VIEW || shade ? 5000 : 20000;
    // The light flashes by itself (the kernel's timer). What needs us: the second half of a turn, the end of a try, the battery once a minute.
    int lt = light_tick(); if (tryUntil && (lt < 0 || lt > 500)) lt = 500;
    if ((batt >= 0 || power) && (wait < 0 || wait > 5000)) wait = screenOn ? 5000 : 60000;
    if (lt >= 0 && (wait < 0 || lt < wait)) wait = lt;
    poll(p, n, wait); int hadInput = 0; static long long battAt; if (ms() - battAt > (screenOn ? 5000 : 55000)) { battAt = ms(); battery(); }
    if (p[0].revents & POLLIN) { char j[32]; while (read(wake[0], j, sizeof j) > 0) {} }
    if (cableInput()) hadInput = 1;
    pthread_mutex_lock(&mu); if (giveBack) { giveBack = 0; if (!typed[0]) snprintf(typed, sizeof typed, "%.479s", outText); outText[0] = 0; logf_("KEPT %s\n", typed); } pthread_mutex_unlock(&mu);
    for (int i = 1; i < n; i++) {
      struct input_event ev; if (!(p[i].revents & POLLIN)) continue; int t0 = tdown;
      while (read(p[i].fd, &ev, sizeof ev) == sizeof ev) {
        hadInput = 1;
        if (ev.type == EV_ABS) {
          if ((ev.code == ABS_X || ev.code == ABS_MT_POSITION_X) && ax[i - 1].maximum) rawX = (int)((long long)ev.value * (W - 1) / ax[i - 1].maximum);
          if ((ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y) && ay[i - 1].maximum) rawY = (int)((long long)ev.value * (H - 1) / ay[i - 1].maximum);
          if (ev.code == ABS_MT_TRACKING_ID) tdown = ev.value >= 0;
        } else if (ev.type == EV_KEY && (ev.code == BTN_LEFT || ev.code == BTN_TOUCH)) tdown = ev.value;
        else if (ev.type == EV_KEY && ev.value < 2) { int k = keyOf(ev.code); if (k >= 0) press(k, ev.value); else if (ev.value && screenOn) typeKey(ev.code); }
        else if (ev.type == EV_SYN && ev.code == SYN_REPORT) { tx = turned ? W - 1 - rawX : rawX; ty = turned ? H - 1 - rawY : rawY; if (tdown != t0) { touch(tdown); t0 = tdown; } drag(); }   // where on the panel, as the page stands
      }
    }
    turnLook();
    holds();
    powerHold();
    notice();
    static int wasOn = 1;
    if (screenOn || wasOn || hadInput) { draw(); show(); }
    wasOn = screenOn;
  }
}
