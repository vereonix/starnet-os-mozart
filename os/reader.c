// MY POSTS: Vereonix's Substack read on the handset (10 Dec 2026, Vereonix: "i want too read my own substack posts on the Device
// ... in a normal reading font, but the 8bit style of the UI, and images loadinf etc."). Included by os.c, not built on
// its own: it draws with os.c's own box, text and bar. The station asks substack.com
// and hands over lines and raw pictures, since this program has no TLS and no picture decoder.
//   MY_LIST  every post, newest first, NEW on one not yet opened
//   MY_POST  one post: words in the reading font, headings in the 8 bit one, pictures as they arrive
#include "readfont.h"

static char bList[8192], bPost[196608];      // the list's lines, the post's
static int bState, pState, pGen, bWant, pWant;      // state: 0 asking, 1 here, 2 not got (the buffer holds why)
static char pSlug[96];
enum { PICS = 32, POOL = 3 * 1024 * 1024 };
static struct { px *p; int w, h, state; } pics[PICS]; static int picN, poolUsed;      // state: 0 to get, 1 here, 2 not got
static px pool[POOL];
static int rSize = 2;      // the reading size, 0 to 3 in RFONT
enum { PICW = 448 };

// ---- the reading font --------------------------------------------------------------------------
static px mix(px under, px over, int a) {      // a of 15 of over on under
  int r = ((under >> 11) * (15 - a) + (over >> 11) * a) / 15, g = (((under >> 5) & 63) * (15 - a) + ((over >> 5) & 63) * a) / 15, b = ((under & 31) * (15 - a) + (over & 31) * a) / 15;
  return (px)(r << 11 | g << 5 | b);
}
static void rGlyph(const rfont *f, int x, int y, unsigned char ch, px c) {
  const rglyph *g = &f->g[(ch < 32 || ch > 126 ? '?' : ch) - 32]; const unsigned char *b = f->bits + g->off; int bw = (g->w + 1) / 2;
  for (int j = 0; j < g->h; j++) { int yy = y + g->y + j; if (yy < clipTop || yy >= clipBot || yy >= H || yy + oy < 0) continue;
    for (int i = 0; i < g->w; i++) { int a = i & 1 ? b[j * bw + i / 2] & 15 : b[j * bw + i / 2] >> 4, xx = x + g->x + i; if (!a || xx < 0 || xx >= W) continue;
      px *d = &scr[(yy + oy) * SW + ox + xx]; *d = a == 15 ? c : mix(*d, c, a); } }
}
// Words wrapped to a width in the reading font; a word longer than the line is cut. draw 0 only measures.
static int rWrap(const rfont *f, int x, int y, int w, const char *t, int len, px c, int draw) {
  int y0 = y, i = 0;
  while (i < len) {
    int n = 0, wid = 0, cut = 0;
    while (i + n < len) { unsigned char ch = t[i + n]; int a = f->g[(ch < 32 || ch > 126 ? '?' : ch) - 32].adv; if (wid + a > w) break; wid += a; if (ch == ' ') cut = n; n++; }
    if (i + n < len && t[i + n] != ' ' && cut) n = cut;
    if (!n) n = 1;
    if (draw && y + f->line > clipTop && y < clipBot) for (int k = 0, cx = x; k < n; k++) { unsigned char ch = t[i + k]; rGlyph(f, cx, y, ch, c); cx += f->g[(ch < 32 || ch > 126 ? '?' : ch) - 32].adv; }
    y += f->line; i += n; while (i < len && t[i] == ' ') i++;
  }
  return y - y0;
}

// ---- the station -------------------------------------------------------------------------------
// One GET whose answer may be pictures: the body's length is returned, -1 with why set. http() stops at a zero byte.
static int readerGet(const char *path, char *buf, int max, char *why) {
  struct wifi_view w; wifi_look(&w); if (w.state != WIFI_NONE && w.state != WIFI_ON) { snprintf(why, 64, "no WiFi"); return -1; }
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), n = 0, got;
  pthread_mutex_lock(&fdmu); liveFd = fd; pthread_mutex_unlock(&fdmu);
  struct timeval tv = { 25, 0 };      // the station may be asking substack.com first
  struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(stationPort) };
  inet_aton(stationIp, &a.sin_addr);
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  if (connect(fd, (void *)&a, sizeof a)) { snprintf(why, 64, "no station"); shut(fd); return -1; }
  char head[320]; int hl = snprintf(head, sizeof head, "GET %s HTTP/1.0\r\nHost: %s:%d\r\nConnection: close\r\n\r\n", path, stationIp, stationPort);
  if (write(fd, head, hl) != hl) { snprintf(why, 64, "lost while asking"); shut(fd); return -1; }
  while (n < max - 1 && (got = read(fd, buf + n, max - 1 - n)) > 0) n += got;
  shut(fd); buf[n] = 0;
  int st = 0; if (sscanf(buf, "HTTP/%*s %d", &st) != 1) { snprintf(why, 64, "no answer"); return -1; }
  char *b = strstr(buf, "\r\n\r\n"); if (!b) { snprintf(why, 64, "half an answer"); return -1; }
  if (st != 200) { snprintf(why, 64, st == 404 ? "station needs a restart" : "station said %d", st); return -1; }
  b += 4; n -= (int)(b - buf); memmove(buf, b, n); buf[n] = 0;
  return n;
}
// From the net thread: the list if the list wants it, the post if one was opened, then its pictures one by one.
static void readerNet(void) {
  static char in[4 + PICW * 1600 * 2 + 2048], why[64];
  pthread_mutex_lock(&mu); int wl = bWant; bWant = 0; pthread_mutex_unlock(&mu);
  if (wl) {
    int n = readerGet("/api/handset/blog", in, sizeof bList, why);
    pthread_mutex_lock(&mu); if (n >= 0) { memcpy(bList, in, n + 1); bState = 1; int k = 0; char t[8]; while (line(bList, "post", k, t, sizeof t)) k++; logf_("READER LIST %d posts\n", k); } else if (bState != 1) { snprintf(bList, sizeof bList, "%s", why); bState = 2; } pthread_mutex_unlock(&mu);
    (void)!write(wake[1], "n", 1);
  }
  pthread_mutex_lock(&mu); int wp = pWant, gen = pGen; pWant = 0; char slug[96]; memcpy(slug, pSlug, sizeof slug); pthread_mutex_unlock(&mu);
  if (!wp) return;
  char path[200]; snprintf(path, sizeof path, "/api/handset/blog/post?slug=%s", slug);
  int n = readerGet(path, in, sizeof bPost, why);
  pthread_mutex_lock(&mu);
  if (gen == pGen) {
    if (n >= 0) {
      memcpy(bPost, in, n + 1); pState = 1; picN = 0; poolUsed = 0; int lines = 0;
      for (const char *p = bPost; *p; lines++) { if (p[0] == 'i' && p[1] == '\t' && picN < PICS) { int k, w, h; if (sscanf(p + 2, "%d\t%d\t%d", &k, &w, &h) == 3) { pics[picN].p = 0; pics[picN].w = w; pics[picN].h = h; pics[picN].state = 0; picN++; } } const char *e = strchr(p, '\n'); p = e ? e + 1 : p + strlen(p); }
      logf_("READER POST %s %d lines %d pictures\n", slug, lines, picN);
    } else { snprintf(bPost, sizeof bPost, "%s", why); pState = 2; }
  }
  int count = picN; pthread_mutex_unlock(&mu);
  (void)!write(wake[1], "n", 1);
  for (int i = 0; i < count; i++) {
    pthread_mutex_lock(&mu); int stop = gen != pGen || !screenOn; pthread_mutex_unlock(&mu); if (stop) return;
    snprintf(path, sizeof path, "/api/handset/blog/image?slug=%s&n=%d", slug, i);
    n = readerGet(path, in, sizeof in, why);
    int w = n >= 4 ? (unsigned char)in[0] | (unsigned char)in[1] << 8 : 0, h = n >= 4 ? (unsigned char)in[2] | (unsigned char)in[3] << 8 : 0;
    pthread_mutex_lock(&mu);
    if (gen == pGen) {
      if (w && w <= PICW && h && n == 4 + w * h * 2 && poolUsed + w * h <= POOL) { pics[i].p = pool + poolUsed; memcpy(pics[i].p, in + 4, w * h * 2); poolUsed += w * h; pics[i].w = w; pics[i].h = h; pics[i].state = 1; logf_("READER PICTURE %d %dx%d\n", i, w, h); }
      else { pics[i].state = 2; logf_("READER PICTURE %d not got: %s\n", i, n < 0 ? why : "too big or cut short"); }
    }
    pthread_mutex_unlock(&mu);
    (void)!write(wake[1], "n", 1);
  }
}

// ---- opening -----------------------------------------------------------------------------------
static void readerAskList(void) { pthread_mutex_lock(&mu); bWant = 1; pthread_mutex_unlock(&mu); }
static void readerOpen(const char *slug) {
  listAt = scroll;
  pthread_mutex_lock(&mu); snprintf(pSlug, sizeof pSlug, "%s", slug); pState = 0; bPost[0] = 0; picN = 0; pGen++; pWant = 1; pthread_mutex_unlock(&mu);
  logf_("READER OPEN %s\n", slug); go(MY_POST);
}
static void readerSize(int by) { int s = clampi(rSize + by, 0, 3); if (s == rSize) return; scroll = (int)((long long)scroll * RFONT[s].line / RFONT[rSize].line); rSize = s; logf_("READER SIZE %d\n", rSize); }

// ---- the list ----------------------------------------------------------------------------------
static void drawBlogList(void) {
  static char t[512]; const rfont *f = &RFONT[2]; int y = 68 - scroll, n = 0; nHits = 0; clipTop = 58;
  if (bState == 1) for (int i = 0; line(bList, "post", i, t, sizeof t); i++, n++) {
    char *slug = t, *fresh_ = field(t, 1), *date = fresh_ ? field(fresh_, 1) : 0, *title = date ? field(date, 1) : 0; if (!title) continue; ends(slug); ends(fresh_); ends(date);
    int isNew = *fresh_ == '1', th = rWrap(f, 0, 0, W - 56, title, strlen(title), INK, 0), h = th + 56;
    frame(12, y, W - 24, h, PANEL, isNew ? WARN : EDGE); text(28, y + 16, date, 2, DIM); if (isNew) text(W - 28 - tw("NEW", 2), y + 16, "NEW", 2, WARN);
    rWrap(f, 28, y + 40, W - 56, title, strlen(title), INK, 1);
    reach(y + h + scroll);
    if (nHits < 48 && y + h > 58 && y < H) { struct hit *q = &hits[nHits++]; q->x = 12; q->y = y < 58 ? 58 : y; q->w = W - 24; q->h = y < 58 ? h - (58 - y) : h; snprintf(q->id, sizeof q->id, "%s", slug); }
    y += h + 10;
  }
  if (!n) { wrap(20, y, W - 40, bState == 2 ? bList : bState ? "No posts to show yet." : "Asking Substack", 3, bState == 2 ? BAD : DIM, 1); y += 70; }
  scrollMax = y + scroll - H + 10; if (scrollMax < 0) scrollMax = 0; clipTop = 0; bar("MY POSTS");
}
static void tapBlogList(int x, int y) {
  for (int i = 0; i < nHits; i++) { struct hit *q = &hits[i]; if (x < q->x || x >= q->x + q->w || y < q->y || y >= q->y + q->h) continue; buzz(); readerOpen(q->id); return; }
}

// ---- one post ----------------------------------------------------------------------------------
enum { RBTN = 62, RBH = 60 };      // BACK, A -, A + in the thumb's third, the post under them
static void drawBlogPost(void) {
  const rfont *f = &RFONT[rSize], *small = &RFONT[rSize ? rSize - 1 : 0];
  int top = land ? 58 : RBTN + RBH + 6, cw = W - 32 > PICW + 40 ? PICW + 40 : W - 32, x = (W - cw) / 2, y = top + 10 - scroll, pic = 0; nHits = 0; clipTop = top;
  if (pState != 1) { wrap(20, top + 24, W - 40, pState ? bPost : "Asking for the post", 3, pState ? BAD : DIM, 1); y = top; }
  else for (const char *p = bPost; *p;) {
    const char *e = strchr(p, '\n'); if (!e) e = p + strlen(p);
    const char *v = memchr(p, '\t', e - p); int kn = v ? (int)(v - p) : (int)(e - p); v = v ? v + 1 : e; int n = (int)(e - v);
    int seen = y < H && y + 2000 > top;      // measuring is cheap; drawing only what can be seen
#define IS(k) (kn == (int)sizeof k - 1 && !memcmp(p, k, kn))
    if (IS("title") || IS("h")) { static char s[320]; snprintf(s, sizeof s, "%.*s", n, v); int big = IS("title"); if (!big) { y += 14; box(x, y, 60, 4, ACC); y += 16; } y += wrap(x, y, cw, s, big ? 4 : 3, big ? INK : ACC, seen); y += big ? 10 : 12; }
    else if (IS("date")) { static char s[40]; snprintf(s, sizeof s, "%.*s", n, v); text(x, y, s, 2, DIM); y += 30; }
    else if (IS("sub")) y += rWrap(f, x, y, cw, v, n, DIM, seen) + 12;
    else if (IS("p")) y += rWrap(f, x, y, cw, v, n, INK, seen) + f->line / 2;
    else if (IS("li")) { box(x + 4, y + f->line / 2 - 4, 8, 8, ACC); y += rWrap(f, x + 26, y, cw - 26, v, n, INK, seen) + f->line / 4; }
    else if (IS("q")) { int h = rWrap(f, x + 18, y, cw - 18, v, n, INK, seen); box(x, y, 5, h, ACC); y += h + f->line / 2; }
    else if (IS("c")) y += rWrap(small, x, y, cw, v, n, DIM, seen) + f->line / 2;
    else if (IS("code")) { static char s[220]; snprintf(s, sizeof s, "%.*s", n, v); int h = n ? wrap(0, 0, cw - 16, s, 2, INK, 0) : 18; box(x, y, cw, h + 2, PANEL); wrap(x + 8, y + 2, cw - 16, s, 2, ACC, seen); y += h + 2; const char *nx = *e ? e + 1 : e; if (strncmp(nx, "code\t", 5)) y += f->line / 2; }
    else if (IS("hr")) { y += 8; box(x + cw / 4, y, cw / 2, 3, EDGE); y += 22; }
    else if (IS("i") && pic < picN) {
      int pw = pics[pic].w, ph = pics[pic].h, px0 = (W - pw) / 2;
      if (pics[pic].state == 1) { for (int j = 0; j < ph; j++) { int yy = y + j; if (yy < clipTop || yy >= H || yy >= clipBot || yy + oy < 0) continue; int a = px0 < 0 ? -px0 : 0, b = px0 + pw > W ? W - px0 : pw; if (b > a) memcpy(&scr[(yy + oy) * SW + ox + px0 + a], pics[pic].p + j * pw + a, (b - a) * sizeof(px)); } }
      else { frame(px0, y, pw, ph, PANEL, EDGE); mid(px0, pw, y + ph / 2 - 8, pics[pic].state ? "PICTURE NOT GOT" : "PICTURE COMING", 2, pics[pic].state ? BAD : DIM); }
      y += ph + 10; pic++;
    }
#undef IS
    p = *e ? e + 1 : e;
  }
  if (pState == 1) { mid(0, W, y + 16, "THE END", 3, ACC); y += 70; }
  scrollMax = y + scroll - H + 10; if (scrollMax < 0) scrollMax = 0; clipTop = 0;
  if (!land) { box(0, 56, W, top - 56, BG); int bw = (W - 48) / 3;
    frame(12, RBTN, bw, RBH, PANEL, EDGE); mid(12, bw, RBTN + 18, "BACK", 3, INK); frame(24 + bw, RBTN, bw, RBH, PANEL, EDGE); mid(24 + bw, bw, RBTN + 18, "A -", 3, rSize ? INK : DIM); frame(36 + 2 * bw, RBTN, bw, RBH, PANEL, EDGE); mid(36 + 2 * bw, bw, RBTN + 18, "A +", 3, rSize < 3 ? INK : DIM);
    if (scrollMax) box(W - 5, top + (int)((long long)(H - top - 70) * scroll / scrollMax), 5, 70, EDGE);      // how far through
  }
  bar("MY POSTS");
}
static void tapBlogPost(int x, int y) {
  if (land || y < RBTN || y >= RBTN + RBH) return;
  buzz(); int i = x / (W / 3); if (i == 0) goBack(); else readerSize(i == 1 ? -1 : 1);
}
