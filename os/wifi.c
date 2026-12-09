// Starnet OS's WiFi (1 Dec 2026): looking for networks, joining one by WPA2 with its password,
// an address by DHCP, and remembering it. The kernel's own nl80211 is spoken straight, and the
// WPA2 handshake is done here, so nothing else is carried (wpa_supplicant is 1.6 MB).
// WPA2 with AES (CCMP) and open networks only: the phone's radio is from 2010. WEP, WPA1, TKIP
// and WPA3 only networks are listed as ones it cannot join.
// One thread, fixed buffers. The password itself is never kept, only the key made from it.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <linux/genetlink.h>
#include <linux/if_packet.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <net/route.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/socket.h>
#include "wifi.h"

typedef uint8_t u8;
typedef uint32_t u32;
#define CCMP 0x000FAC04u
#define AKM_PSK 0x000FAC02u
enum { PAE = 0x888E };

static pthread_mutex_t wm = PTHREAD_MUTEX_INITIALIZER;
static struct wifi_view view;
static void (*changed)(void);
static int cmdPipe[2], awake = 1;
static char askSsid[33], askPass[65];
static long long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static void say(int st, const char *why) {
  pthread_mutex_lock(&wm); view.state = st; snprintf(view.why, sizeof view.why, "%s", why ? why : ""); pthread_mutex_unlock(&wm);
  dprintf(2, "WIFI %d %s\n", st, why ? why : ""); if (changed) changed();
}

// ---- SHA1, HMAC, the password's key, AES unwrap -------------------------------------------
struct sha { u32 h[5]; u8 b[64]; uint64_t n; };
static u32 rol(u32 x, int n) { return x << n | x >> (32 - n); }
static void shaBlock(struct sha *s, const u8 *p) {
  u32 w[80], a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4];
  for (int i = 0; i < 16; i++) w[i] = (u32)p[i * 4] << 24 | p[i * 4 + 1] << 16 | p[i * 4 + 2] << 8 | p[i * 4 + 3];
  for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  for (int i = 0; i < 80; i++) {
    u32 f = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999 : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1 : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC : (b ^ c ^ d) + 0xCA62C1D6;
    u32 t = rol(a, 5) + f + e + w[i]; e = d; d = c; c = rol(b, 30); b = a; a = t;
  }
  s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}
static void shaInit(struct sha *s) { static const u32 h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 }; memcpy(s->h, h, 20); s->n = 0; }
static void shaAdd(struct sha *s, const void *d, int n) { const u8 *p = d; while (n--) { s->b[s->n++ & 63] = *p++; if (!(s->n & 63)) shaBlock(s, s->b); } }
static void shaEnd(struct sha *s, u8 *o) {
  uint64_t bits = s->n * 8; u8 x = 0x80, z = 0, l[8]; shaAdd(s, &x, 1); while ((s->n & 63) != 56) shaAdd(s, &z, 1);
  for (int i = 0; i < 8; i++) l[i] = bits >> (56 - 8 * i);
  shaAdd(s, l, 8); for (int i = 0; i < 20; i++) o[i] = s->h[i / 4] >> (24 - 8 * (i % 4));
}
struct hm { struct sha i, o; };
static void hmKey(struct hm *h, const u8 *k, int n) {     // the half done states are kept: the password's key needs 8192 of these
  u8 a[64] = { 0 }, b[64]; if (n > 64) { struct sha s; shaInit(&s); shaAdd(&s, k, n); shaEnd(&s, a); } else memcpy(a, k, n);
  for (int i = 0; i < 64; i++) { b[i] = a[i] ^ 0x5c; a[i] ^= 0x36; }
  shaInit(&h->i); shaAdd(&h->i, a, 64); shaInit(&h->o); shaAdd(&h->o, b, 64);
}
static void hmac(const struct hm *h, const void *d, int n, u8 *o) { struct sha s = h->i; u8 t[20]; shaAdd(&s, d, n); shaEnd(&s, t); s = h->o; shaAdd(&s, t, 20); shaEnd(&s, o); }
void wifi_hmac_sha1(const unsigned char *key, int kn, const void *d, int n, unsigned char out[20]) { struct hm h; hmKey(&h, key, kn); hmac(&h, d, n, out); }
static void pmkOf(const char *pass, const char *ssid, u8 *pmk) {
  struct hm h; hmKey(&h, (const u8 *)pass, strlen(pass)); int sl = strlen(ssid); u8 salt[36], u[20], t[20];
  memcpy(salt, ssid, sl); salt[sl] = salt[sl + 1] = salt[sl + 2] = 0;
  for (int b = 1; b <= 2; b++) {
    salt[sl + 3] = b; hmac(&h, salt, sl + 4, u); memcpy(t, u, 20);
    for (int i = 1; i < 4096; i++) { hmac(&h, u, 20, u); for (int j = 0; j < 20; j++) t[j] ^= u[j]; }
    memcpy(pmk + (b - 1) * 20, t, b == 1 ? 20 : 12);
  }
}
static void prf48(const u8 *pmk, const u8 *data76, u8 *out) {
  static const char L[] = "Pairwise key expansion"; struct hm h; hmKey(&h, pmk, 32); u8 m[128], d[20]; int n = sizeof L;   // the label's own zero counts
  memcpy(m, L, n); memcpy(m + n, data76, 76);
  for (int i = 0; i < 3; i++) { m[n + 76] = i; hmac(&h, m, n + 77, d); memcpy(out + i * 20, d, i < 2 ? 20 : 8); }
}
static u8 sbox[256], inv[256];
static void aesTables(void) {
  u8 p = 1, q = 1;
  do {
    p = p ^ (u8)(p << 1) ^ (p & 0x80 ? 0x1B : 0); q ^= q << 1; q ^= q << 2; q ^= q << 4; if (q & 0x80) q ^= 9;
    u8 x = q ^ (u8)(q << 1 | q >> 7) ^ (u8)(q << 2 | q >> 6) ^ (u8)(q << 3 | q >> 5) ^ (u8)(q << 4 | q >> 4); sbox[p] = x ^ 0x63;
  } while (p != 1);
  sbox[0] = 0x63; for (int i = 0; i < 256; i++) inv[sbox[i]] = i;
}
static u8 gm(u8 a, u8 b) { u8 r = 0; while (b) { if (b & 1) r ^= a; a = (u8)(a << 1) ^ (a & 0x80 ? 0x1B : 0); b >>= 1; } return r; }
static void aesDec(const u8 *key, u8 *s) {
  u8 w[176], t[16], rc = 1; memcpy(w, key, 16);
  for (int i = 16; i < 176; i += 4) {
    u8 x[4]; memcpy(x, w + i - 4, 4);
    if (i % 16 == 0) { u8 y = x[0]; x[0] = sbox[x[1]] ^ rc; x[1] = sbox[x[2]]; x[2] = sbox[x[3]]; x[3] = sbox[y]; rc = gm(rc, 2); }
    for (int j = 0; j < 4; j++) w[i + j] = w[i + j - 16] ^ x[j];
  }
  for (int i = 0; i < 16; i++) s[i] ^= w[160 + i];
  for (int r = 9; r >= 0; r--) {
    for (int c = 0; c < 4; c++) for (int j = 0; j < 4; j++) t[((c + j) % 4) * 4 + j] = inv[s[c * 4 + j]];
    for (int i = 0; i < 16; i++) s[i] = t[i] ^ w[r * 16 + i];
    if (r) for (int c = 0; c < 4; c++) { u8 *q = s + c * 4, a = q[0], b = q[1], d = q[2], e = q[3];
      q[0] = gm(a, 14) ^ gm(b, 11) ^ gm(d, 13) ^ gm(e, 9); q[1] = gm(a, 9) ^ gm(b, 14) ^ gm(d, 11) ^ gm(e, 13);
      q[2] = gm(a, 13) ^ gm(b, 9) ^ gm(d, 14) ^ gm(e, 11); q[3] = gm(a, 11) ^ gm(b, 13) ^ gm(d, 9) ^ gm(e, 14); }
  }
}
static int unwrap(const u8 *kek, const u8 *in, int len, u8 *out) {     // RFC 3394. The plain length, or -1 if it was tampered with
  int n = len / 8 - 1; if (n < 1 || len % 8 || len > 512) return -1;
  u8 a[8], b[16]; memcpy(a, in, 8); memcpy(out, in + 8, n * 8);
  for (int j = 5; j >= 0; j--) for (int i = n; i >= 1; i--) {
    u32 t = n * j + i; memcpy(b, a, 8); for (int k = 0; k < 4; k++) b[7 - k] ^= t >> (8 * k);
    memcpy(b + 8, out + (i - 1) * 8, 8); aesDec(kek, b); memcpy(a, b, 8); memcpy(out + (i - 1) * 8, b + 8, 8);
  }
  for (int i = 0; i < 8; i++) if (a[i] != 0xA6) return -1;
  return n * 8;
}

// ---- nl80211 -------------------------------------------------------------------------------
static int cs = -1, es = -1, fam, ifx, pae = -1; static u32 seq;
static u8 mac[6];
static struct { char b[1400]; int n; } mq;
static void mNew(int type, int flags, int cmd) {
  memset(&mq, 0, sizeof mq); struct nlmsghdr *h = (void *)mq.b; h->nlmsg_type = type; h->nlmsg_flags = NLM_F_REQUEST | flags; h->nlmsg_seq = ++seq;
  struct genlmsghdr *g = NLMSG_DATA(h); g->cmd = cmd; g->version = 1; mq.n = NLMSG_LENGTH(GENL_HDRLEN);
}
static void mPut(int t, const void *d, int n) { struct nlattr *a = (void *)(mq.b + mq.n); a->nla_type = t; a->nla_len = NLA_HDRLEN + n; if (n) memcpy((char *)a + NLA_HDRLEN, d, n); mq.n += NLA_ALIGN(a->nla_len); }
static void m32(int t, u32 v) { mPut(t, &v, 4); }
static int tell(int fd) { ((struct nlmsghdr *)mq.b)->nlmsg_len = mq.n; return send(fd, mq.b, mq.n, 0) == mq.n ? 0 : -errno; }
static struct nlattr *attr(const void *base, int len, int t) {
  for (const char *p = base; len >= NLA_HDRLEN;) { struct nlattr *a = (void *)p; if (a->nla_len < NLA_HDRLEN || a->nla_len > len) return 0; if ((a->nla_type & NLA_TYPE_MASK) == t) return a; int s = NLA_ALIGN(a->nla_len); p += s; len -= s; }
  return 0;
}
#define AD(a) ((u8 *)(a) + NLA_HDRLEN)
#define AL(a) ((int)(a)->nla_len - NLA_HDRLEN)
static char rx[16384];
// Sends what mq holds and reads until it is acknowledged, each message's attributes to each().
static int ask(void (*each)(const u8 *, int)) {
  int r = tell(cs); if (r) return r;
  for (;;) {
    int n = recv(cs, rx, sizeof rx, 0); if (n < 0) return -errno;
    for (struct nlmsghdr *h = (void *)rx; NLMSG_OK(h, (unsigned)n); h = NLMSG_NEXT(h, n)) {
      if (h->nlmsg_seq != seq) continue;
      if (h->nlmsg_type == NLMSG_ERROR) return ((struct nlmsgerr *)NLMSG_DATA(h))->error;
      if (h->nlmsg_type == NLMSG_DONE) return 0;
      if (each) each((u8 *)NLMSG_DATA(h) + GENL_HDRLEN, h->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN));
    }
  }
}
static void onFamily(const u8 *a, int n) {
  struct nlattr *x = attr(a, n, CTRL_ATTR_FAMILY_ID); if (x) fam = *(uint16_t *)AD(x);
  x = attr(a, n, CTRL_ATTR_MCAST_GROUPS); if (!x) return;
  for (int i = 1; i < 32; i++) { struct nlattr *g = attr(AD(x), AL(x), i), *nm, *id; if (!g) continue;
    nm = attr(AD(g), AL(g), CTRL_ATTR_MCAST_GRP_NAME); id = attr(AD(g), AL(g), CTRL_ATTR_MCAST_GRP_ID); if (!nm || !id) continue;
    if (!strcmp((char *)AD(nm), "scan") || !strcmp((char *)AD(nm), "mlme")) setsockopt(es, 270, NETLINK_ADD_MEMBERSHIP, AD(id), 4); }
}
static int nlOpen(void) {
  struct sockaddr_nl a = { .nl_family = AF_NETLINK }; struct timeval tv = { 3, 0 };
  cs = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC); es = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_GENERIC);
  if (cs < 0 || es < 0 || bind(cs, (void *)&a, sizeof a) || bind(es, (void *)&a, sizeof a)) return -1;
  setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  mNew(GENL_ID_CTRL, NLM_F_ACK, CTRL_CMD_GETFAMILY); mPut(CTRL_ATTR_FAMILY_NAME, "nl80211", 8); ask(onFamily);
  return fam ? 0 : -1;
}

// ---- networks -------------------------------------------------------------------------------
static struct { struct wifi_net n; int dbm; u8 rsn[64]; int rsnLen; } found[WN_MAX]; static int nFound;
// What we join with, and whether it can be joined at all. The network's own RSN words are kept, to
// hold against the ones in the handshake: a pretend network cannot weaken them.
static int kindOf(const u8 *r, int n, int priv) {
  if (!r) return priv ? WN_OTHER : WN_OPEN;
  if (n < 8) return WN_OTHER;
  const u8 *e = r + n; static const u8 cc[4] = { 0, 0x0F, 0xAC, 4 }, psk[4] = { 0, 0x0F, 0xAC, 2 }; int okP = 0, okA = 0;
  if (memcmp(r + 2, cc, 4)) return WN_OTHER;
  const u8 *p = r + 6; int c = p[0] | p[1] << 8; p += 2; while (c-- && p + 4 <= e) { if (!memcmp(p, cc, 4)) okP = 1; p += 4; }
  if (p + 2 > e) return WN_OTHER;
  c = p[0] | p[1] << 8; p += 2; while (c-- && p + 4 <= e) { if (!memcmp(p, psk, 4)) okA = 1; p += 4; }
  if (p + 2 <= e && p[0] & 0x40) return WN_OTHER;       // it insists on protected management frames
  return okP && okA ? WN_WPA2 : WN_OTHER;
}
static void onBss(const u8 *a, int n) {
  struct nlattr *b = attr(a, n, NL80211_ATTR_BSS), *ie, *sg, *cap; if (!b) return;
  ie = attr(AD(b), AL(b), NL80211_BSS_INFORMATION_ELEMENTS); sg = attr(AD(b), AL(b), NL80211_BSS_SIGNAL_MBM); cap = attr(AD(b), AL(b), NL80211_BSS_CAPABILITY);
  if (!ie) return;
  const u8 *p = AD(ie), *e = p + AL(ie), *ss = 0, *rsn = 0;
  for (; p + 2 <= e && p + 2 + p[1] <= e; p += 2 + p[1]) { if (p[0] == 0 && !ss) ss = p; if (p[0] == 48 && !rsn) rsn = p; }
  if (!ss || !ss[1] || ss[1] > 32 || !ss[2]) return;    // one that hides its name
  char name[33]; memcpy(name, ss + 2, ss[1]); name[ss[1]] = 0;
  int dbm = sg ? *(int *)AD(sg) / 100 : -90, i;
  for (i = 0; i < nFound && strcmp(found[i].n.ssid, name); i++) {}
  if (i == nFound) { if (nFound == WN_MAX) return; nFound++; found[i].dbm = -999; }
  if (dbm <= found[i].dbm) return;                      // the same network from two boxes: the stronger
  strcpy(found[i].n.ssid, name); found[i].dbm = dbm; found[i].n.bars = dbm > -55 ? 4 : dbm > -65 ? 3 : dbm > -75 ? 2 : 1;
  found[i].n.kind = kindOf(rsn ? rsn + 2 : 0, rsn ? rsn[1] : 0, cap && *(uint16_t *)AD(cap) & 0x10);
  found[i].rsnLen = 0; if (rsn && rsn[1] <= 62) { found[i].rsnLen = rsn[1] + 2; memcpy(found[i].rsn, rsn, rsn[1] + 2); }
}

// ---- what is remembered: one block on the settings device, no filesystem ------------------------
static struct { char magic[8], ssid[33]; u8 open, pmk[32]; u32 sum; } mem; static int proven, want;
static u32 sumOf(void) { u32 s = 2166136261u; const u8 *p = (u8 *)&mem; for (unsigned i = 0; i < (u8 *)&mem.sum - (u8 *)&mem; i++) s = (s ^ p[i]) * 16777619u; return s; }
static void store(void) {
  u8 b[512] = { 0 }; memcpy(mem.magic, "STARNET1", 8); mem.sum = sumOf(); if (want) memcpy(b, &mem, sizeof mem);
  int f = open(store_path, O_WRONLY | O_CLOEXEC); if (f < 0) return; if (pwrite(f, b, 512, store_at) == 512) fsync(f); close(f);
}
// A network laid into the image when it was built (4 Dec, for the Mozart's first start: it has no touch driver to type a password
// with, and its card is locked, so nothing can be kept): the same block, as the file BUILTIN in the initramfs. Used only when the
// settings device gives none; one joined by hand and kept there wins, and FORGET brings this one back at the next start.
#define BUILTIN "/etc/starnet/wifi"
static int builtin;
static int recallFrom(const char *path, long long at) {
  u8 b[512]; int f = open(path, O_RDONLY | O_CLOEXEC); if (f < 0) return 0; int n = pread(f, b, 512, at); close(f);
  if (n == 512) { memcpy(&mem, b, sizeof mem); if (!memcmp(mem.magic, "STARNET1", 8) && mem.sum == sumOf()) { mem.ssid[32] = 0; want = proven = 1; return 1; } }
  memset(&mem, 0, sizeof mem); return 0;
}
static void recall_(void) { if (!recallFrom(store_path, store_at)) builtin = recallFrom(BUILTIN, 0); }
static void publish(void) {
  pthread_mutex_lock(&wm);
  view.n = nFound; view.bars = 0; for (int i = 0; i < nFound; i++) { view.net[i] = found[i].n; view.net[i].known = want && !strcmp(found[i].n.ssid, mem.ssid); if (view.net[i].known) view.bars = found[i].n.bars; }
  for (int i = 1; i < view.n; i++) for (int j = i; j && (view.net[j].known > view.net[j - 1].known || (view.net[j].known == view.net[j - 1].known && view.net[j].bars > view.net[j - 1].bars)); j--) { struct wifi_net t = view.net[j]; view.net[j] = view.net[j - 1]; view.net[j - 1] = t; }
  for (int i = 0; i < view.n; i++) dprintf(2, "NET %d %d %s\n", i, view.net[i].kind, view.net[i].ssid);
  pthread_mutex_unlock(&wm); if (changed) changed();
}

// ---- the WPA2 handshake -------------------------------------------------------------------------
static const u8 OURIE[22] = { 48, 20, 1, 0, 0, 0x0F, 0xAC, 4, 1, 0, 0, 0x0F, 0xAC, 4, 1, 0, 0, 0x0F, 0xAC, 2, 0, 0 };
static struct { u8 snonce[32], anonce[32], kck[16], kek[16], tk[16], ap[6], replay[8], gtk[32], held[512], heldRsc[8]; int ptk, keyed, heard, gidx, sentTwo, link, hold, heldLen; } hs;
static int keyIn(const u8 *peer, int idx, const u8 *k, const u8 *rsc) {
  mNew(fam, NLM_F_ACK, NL80211_CMD_NEW_KEY); m32(NL80211_ATTR_IFINDEX, ifx); mPut(NL80211_ATTR_KEY_DATA, k, 16); u8 i = idx; mPut(NL80211_ATTR_KEY_IDX, &i, 1); m32(NL80211_ATTR_KEY_CIPHER, CCMP);
  if (peer) mPut(NL80211_ATTR_MAC, peer, 6); else if (rsc) mPut(NL80211_ATTR_KEY_SEQ, rsc, 6);
  return ask(0);
}
static void reply(int info, const u8 *replay, const u8 *nonce, const u8 *data, int dl) {
  u8 p[160] = { 2, 3 }; int body = 95 + dl; p[2] = body >> 8; p[3] = body; p[4] = 2; p[5] = info >> 8; p[6] = info; memcpy(p + 9, replay, 8);
  if (nonce) memcpy(p + 17, nonce, 32);
  p[97] = dl >> 8; p[98] = dl; if (dl) memcpy(p + 99, data, dl);
  struct hm h; u8 d[20]; hmKey(&h, hs.kck, 16); hmac(&h, p, 99 + dl, d); memcpy(p + 81, d, 16);
  struct sockaddr_ll to = { .sll_family = AF_PACKET, .sll_protocol = htons(PAE), .sll_ifindex = ifx, .sll_halen = 6 }; memcpy(to.sll_addr, hs.ap, 6);
  if (sendto(pae, p, 99 + dl, 0, (void *)&to, sizeof to) < 0) dprintf(2, "WIFI handshake send: %s\n", strerror(errno));
}
// The network's shared key, out of a handshake's hidden part. 0 when it is there and in.
static int groupIn(const u8 *d, int n, const u8 *rsc) {
  for (; n >= 2 && d[0] != 0 && 2 + d[1] <= n; n -= 2 + d[1], d += 2 + d[1]) {
    if (d[0] == 0xDD && d[1] == 22 && !memcmp(d + 2, "\x00\x0F\xAC\x01", 4)) {
      int idx = d[6] & 3; if (hs.gidx == idx && !memcmp(hs.gtk, d + 8, 16)) return 0;      // the same key again is never put in twice
      int r = keyIn(0, idx, d + 8, rsc); if (!r) { hs.gidx = idx; memcpy(hs.gtk, d + 8, 16); } return r;
    }
    if (d[0] == 0xDD && d[1] == 0) break;
  }
  return -1;
}
static int hasRsn(const u8 *d, int n) {      // the handshake's own copy of the network's words must be what it broadcast
  const u8 *w = 0; int wl = 0; for (int i = 0; i < nFound; i++) if (!strcmp(found[i].n.ssid, mem.ssid)) { w = found[i].rsn; wl = found[i].rsnLen; }
  if (!wl) return 1;
  for (; n >= 2 && 2 + d[1] <= n; n -= 2 + d[1], d += 2 + d[1]) if (d[0] == 48) return d[1] + 2 == wl && !memcmp(d, w, wl);
  return 0;
}
static int joinedNow;
// The keys from 3 of 4, put in. The kernel takes them only once it has reported the join, and on the Mozart the chip's
// report reached it about 30 ms after the whole handshake was done, so each key was refused (8 Dec, every join on the
// phone): until the join is reported they are held, and put in when it is (onEvent), as wpa_supplicant waits too.
static void keysIn(void) {
  hs.hold = 0;
  if (keyIn(hs.ap, 0, hs.tk, 0) || groupIn(hs.held, hs.heldLen, hs.heldRsc)) { dprintf(2, "WIFI key refused\n"); return; }
  mNew(fam, NLM_F_ACK, NL80211_CMD_SET_STATION); m32(NL80211_ATTR_IFINDEX, ifx); mPut(NL80211_ATTR_MAC, hs.ap, 6);
  u32 fl[2] = { 1u << NL80211_STA_FLAG_AUTHORIZED, 1u << NL80211_STA_FLAG_AUTHORIZED }; mPut(NL80211_ATTR_STA_FLAGS2, fl, 8); ask(0);
  hs.keyed = 1; joinedNow = 1;
}
static void onEapol(u8 *p, int n, const u8 *from) {
  if (n < 99 || p[1] != 3 || p[4] != 2 || mem.open || !want) return;
  int info = p[5] << 8 | p[6], dl = p[97] << 8 | p[98], len = (p[2] << 8 | p[3]) + 4; if (len > n || 99 + dl > len || (info & 7) != 2 || !(info & 0x80)) return;
  if (hs.link && memcmp(hs.ap, from, 6)) return;        // not the box we are on
  if (info & 0x100) {                                  // signed: check it, and that it is newer than the last
    u8 was[16], d[20]; struct hm h; if (!hs.ptk) return;
    memcpy(was, p + 81, 16); memset(p + 81, 0, 16); hmKey(&h, hs.kck, 16); hmac(&h, p, len, d); if (memcmp(was, d, 16)) return;
    if (hs.heard && memcmp(p + 9, hs.replay, 8) <= 0) return;
    memcpy(hs.replay, p + 9, 8); hs.heard = 1;
  }
  if (info & 8 && !(info & 0x100)) {                    // 1 of 4: its number for this time
    if (hs.keyed) return;                              // an unsigned message never restarts a link that is up
    memcpy(hs.ap, from, 6); memcpy(hs.anonce, p + 17, 32); if (getrandom(hs.snonce, 32, 0) != 32) return;
    u8 m[76]; int lo = memcmp(hs.ap, mac, 6) < 0, ln = memcmp(hs.anonce, hs.snonce, 32) < 0; u8 ptk[48];
    memcpy(m, lo ? hs.ap : mac, 6); memcpy(m + 6, lo ? mac : hs.ap, 6); memcpy(m + 12, ln ? hs.anonce : hs.snonce, 32); memcpy(m + 44, ln ? hs.snonce : hs.anonce, 32);
    prf48(mem.pmk, m, ptk); memcpy(hs.kck, ptk, 16); memcpy(hs.kek, ptk + 16, 16); memcpy(hs.tk, ptk + 32, 16); hs.ptk = 1; hs.sentTwo = 1;
    reply(0x010A, p + 9, hs.snonce, OURIE, sizeof OURIE); return;
  }
  if (!(info & 0x100) || !(info & 0x1000)) return;
  static u8 plain[512]; int pl = unwrap(hs.kek, p + 99, dl, plain); if (pl < 0) return;
  if (info & 8) {                                      // 3 of 4: the network proves it knows the password too
    if (memcmp(p + 17, hs.anonce, 32) || !hasRsn(plain, pl)) return;
    reply(0x030A, p + 9, 0, 0, 0);
    if (hs.keyed || hs.hold) return;                   // 3 of 4 again: answered, its key never put in again
    memcpy(hs.held, plain, pl); hs.heldLen = pl; memcpy(hs.heldRsc, p + 65, 8); hs.hold = 1;
    if (hs.link) keysIn(); else dprintf(2, "WIFI keys held until the join is reported\n");
  } else if (hs.keyed && !groupIn(plain, pl, p + 65)) {  // the network changed its shared key
    reply(0x0302, p + 9, 0, 0, 0); pthread_mutex_lock(&wm); view.rekeys++; pthread_mutex_unlock(&wm); dprintf(2, "WIFI shared key changed\n");
  }
}

// ---- an address ---------------------------------------------------------------------------------
int set_ip(const char *ifn, const char *ip, const char *mask, const char *gw) {
  int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), r; struct ifreq q; struct sockaddr_in *a = (void *)&q.ifr_addr;
  memset(&q, 0, sizeof q); snprintf(q.ifr_name, IFNAMSIZ, "%s", ifn); a->sin_family = AF_INET; inet_aton(ip, &a->sin_addr); r = ioctl(s, SIOCSIFADDR, &q);
  if (!r && mask) { inet_aton(mask, &a->sin_addr); ioctl(s, SIOCSIFNETMASK, &q); }
  if (!r && strcmp(ip, "0.0.0.0") && !ioctl(s, SIOCGIFFLAGS, &q) && !(q.ifr_flags & IFF_UP)) { q.ifr_flags |= IFF_UP; ioctl(s, SIOCSIFFLAGS, &q); }
  if (!r && gw) {
    struct rtentry rt; memset(&rt, 0, sizeof rt); ((struct sockaddr_in *)&rt.rt_dst)->sin_family = AF_INET; ((struct sockaddr_in *)&rt.rt_genmask)->sin_family = AF_INET;
    a = (void *)&rt.rt_gateway; a->sin_family = AF_INET; inet_aton(gw, &a->sin_addr); rt.rt_flags = RTF_UP | RTF_GATEWAY;
    if (ioctl(s, SIOCADDRT, &rt) && errno != EEXIST) r = -1;
  }
  close(s); return r;
}
static int ifUp(const char *ifn, int up) {
  int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0); struct ifreq q; memset(&q, 0, sizeof q); snprintf(q.ifr_name, IFNAMSIZ, "%s", ifn);
  ioctl(s, SIOCGIFFLAGS, &q); if (up) q.ifr_flags |= IFF_UP; else q.ifr_flags &= ~IFF_UP;
  int r = ioctl(s, SIOCSIFFLAGS, &q); if (!r && !ioctl(s, SIOCGIFHWADDR, &q)) memcpy(mac, q.ifr_hwaddr.sa_data, 6); close(s); return r;
}
static const char *IFN = "wlan0"; static long long renewAt, dhcpNext; static int dhcpFd = -1, dhcpStep, dhcpTries; static u32 xid; static u8 offer[4], server[4];
static void dhcpSend(int type) {
  u8 p[300] = { 1, 1, 6, 0 }; memcpy(p + 4, &xid, 4); p[10] = 0x80; memcpy(p + 28, mac, 6); static const u8 ck[4] = { 99, 130, 83, 99 }; memcpy(p + 236, ck, 4);
  u8 *o = p + 240; *o++ = 53; *o++ = 1; *o++ = type; *o++ = 61; *o++ = 7; *o++ = 1; memcpy(o, mac, 6); o += 6;
  if (type == 3) { *o++ = 50; *o++ = 4; memcpy(o, offer, 4); o += 4; *o++ = 54; *o++ = 4; memcpy(o, server, 4); o += 4; }
  *o++ = 12; *o++ = 7; memcpy(o, "starnet", 7); o += 7; *o++ = 55; *o++ = 3; *o++ = 1; *o++ = 3; *o++ = 51; *o++ = 255;
  struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(67) }; to.sin_addr.s_addr = INADDR_BROADCAST;
  if (sendto(dhcpFd, p, sizeof p, 0, (void *)&to, sizeof to) < 0) dprintf(2, "WIFI address ask: %s\n", strerror(errno));
}
static void dhcpStart(void) {
  if (dhcpFd < 0) {
    int on = 1; struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(68) };
    dhcpFd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0); setsockopt(dhcpFd, SOL_SOCKET, SO_BROADCAST, &on, 4); setsockopt(dhcpFd, SOL_SOCKET, SO_REUSEADDR, &on, 4);
    setsockopt(dhcpFd, SOL_SOCKET, SO_BINDTODEVICE, IFN, strlen(IFN)); if (bind(dhcpFd, (void *)&a, sizeof a)) dprintf(2, "WIFI address socket: %s\n", strerror(errno));
  }
  if (getrandom(&xid, 4, 0) != 4) xid ^= 0x5a5a; dhcpStep = 1; dhcpTries = 0; dhcpSend(1); dhcpNext = now_ms() + 2000;
}
static void dhcpStop(void) { if (dhcpFd >= 0) close(dhcpFd); dhcpFd = -1; dhcpStep = 0; renewAt = 0; }
static void dhcpRead(void) {
  u8 p[1024]; int n;
  while ((n = recv(dhcpFd, p, sizeof p, 0)) > 0) {
    if (n < 244 || p[0] != 2 || memcmp(p + 4, &xid, 4) || memcmp(p + 28, mac, 6)) continue;
    int type = 0; u8 mask[4] = { 255, 255, 255, 0 }, gw[4] = { 0 }, sid[4] = { 0 }; u32 lease = 3600;
    for (u8 *o = p + 240; o < p + n && *o != 255;) { if (!*o) { o++; continue; } if (o + 2 > p + n || o + 2 + o[1] > p + n) break;
      if (o[0] == 53) type = o[2]; else if (o[1] >= 4) { if (o[0] == 1) memcpy(mask, o + 2, 4); if (o[0] == 3) memcpy(gw, o + 2, 4); if (o[0] == 54) memcpy(sid, o + 2, 4); if (o[0] == 51) lease = (u32)o[2] << 24 | o[3] << 16 | o[4] << 8 | o[5]; }
      o += 2 + o[1]; }
    if (dhcpStep == 1 && type == 2) { memcpy(offer, p + 16, 4); memcpy(server, sid, 4); dhcpStep = 2; dhcpTries = 0; dhcpSend(3); dhcpNext = now_ms() + 2000; }
    else if (dhcpStep == 2 && type == 6) { dhcpStep = 1; dhcpNext = now_ms() + 2000; }
    else if (dhcpStep == 2 && type == 5) {
      char ip[20], m[20], g[20]; snprintf(ip, 20, "%d.%d.%d.%d", p[16], p[17], p[18], p[19]); snprintf(m, 20, "%d.%d.%d.%d", mask[0], mask[1], mask[2], mask[3]); snprintf(g, 20, "%d.%d.%d.%d", gw[0], gw[1], gw[2], gw[3]);
      dhcpStep = 0; if (lease < 60) lease = 60; if (lease > 86400) lease = 86400; renewAt = now_ms() + lease * 500LL;
      pthread_mutex_lock(&wm); int same = !strcmp(view.ip, ip) && view.state == WIFI_ON; snprintf(view.ip, sizeof view.ip, "%s", ip); pthread_mutex_unlock(&wm);
      if (!same) { set_ip(IFN, ip, m, gw[0] ? g : 0); say(WIFI_ON, ip); }
      if (!proven) { proven = 1; store(); }
    }
  }
}

// ---- the thread ---------------------------------------------------------------------------------
static long long scanAt, scanEnd, retryAt, joinEnd; static int scanning, fails;
static void scanGo(void) {
  mNew(fam, NLM_F_ACK, NL80211_CMD_TRIGGER_SCAN); m32(NL80211_ATTR_IFINDEX, ifx);
  struct nlattr e = { NLA_HDRLEN, 1 }; mPut(NL80211_ATTR_SCAN_SSIDS | NLA_F_NESTED, &e, NLA_HDRLEN);
  int r = ask(0); scanning = !r || r == -EBUSY; scanEnd = now_ms() + 12000; scanAt = 0; if (r && r != -EBUSY) dprintf(2, "WIFI look: %s\n", strerror(-r));
}
static void scanRead(void) {
  scanning = 0; nFound = 0; mNew(fam, NLM_F_DUMP, NL80211_CMD_GET_SCAN); m32(NL80211_ATTR_IFINDEX, ifx); ask(onBss);
  pthread_mutex_lock(&wm); view.scans++; int st = view.state; pthread_mutex_unlock(&wm); publish();
  scanAt = nFound ? 0 : now_ms() + 8000;             // nothing heard: look again, the screen permitting
  if (st == WIFI_LOOKING) say(WIFI_OFF, "");
}
static void dropLink(void) {
  if (hs.link || joinEnd) { mNew(fam, NLM_F_ACK, NL80211_CMD_DISCONNECT); m32(NL80211_ATTR_IFINDEX, ifx); ask(0); }
  memset(&hs, 0, sizeof hs); hs.gidx = -1; joinedNow = 0; joinEnd = 0; dhcpStop(); set_ip(IFN, "0.0.0.0", 0, 0);
  pthread_mutex_lock(&wm); view.ip[0] = 0; pthread_mutex_unlock(&wm);
}
static void joinGo(void) {
  dropLink(); retryAt = 0; say(WIFI_JOINING, mem.ssid);
  mNew(fam, NLM_F_ACK, NL80211_CMD_CONNECT); m32(NL80211_ATTR_IFINDEX, ifx); mPut(NL80211_ATTR_SSID, mem.ssid, strlen(mem.ssid)); m32(NL80211_ATTR_AUTH_TYPE, NL80211_AUTHTYPE_OPEN_SYSTEM);
  if (!mem.open) { mPut(NL80211_ATTR_PRIVACY, 0, 0); m32(NL80211_ATTR_WPA_VERSIONS, NL80211_WPA_VERSION_2); m32(NL80211_ATTR_CIPHER_SUITES_PAIRWISE, CCMP); m32(NL80211_ATTR_CIPHER_SUITE_GROUP, CCMP);
    m32(NL80211_ATTR_AKM_SUITES, AKM_PSK); mPut(NL80211_ATTR_IE, OURIE, sizeof OURIE); mPut(NL80211_ATTR_CONTROL_PORT, 0, 0); }
  int r = ask(0); joinEnd = now_ms() + 7000; if (r) dprintf(2, "WIFI join: %s\n", strerror(-r));
}
static void gone(const char *why) {
  int bad = !mem.open && hs.sentTwo && !hs.keyed && !proven;
  dropLink();
  if (bad) { want = 0; memset(&mem, 0, sizeof mem); say(WIFI_WRONG, "Wrong password"); publish(); return; }
  fails++; retryAt = now_ms() + (fails < 3 ? 3000 : fails < 6 ? 10000 : 30000); say(WIFI_LOST, why);
}
static void onEvent(void) {
  static char b[8192]; int n;
  while ((n = recv(es, b, sizeof b, 0)) > 0) for (struct nlmsghdr *h = (void *)b; NLMSG_OK(h, (unsigned)n); h = NLMSG_NEXT(h, n)) {
    if (h->nlmsg_type != fam) continue;
    struct genlmsghdr *g = NLMSG_DATA(h); const u8 *a = (u8 *)g + GENL_HDRLEN; int al = h->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN);
    struct nlattr *i = attr(a, al, NL80211_ATTR_IFINDEX); if (!i || *(int *)AD(i) != ifx) continue;
    if (g->cmd == NL80211_CMD_NEW_SCAN_RESULTS || g->cmd == NL80211_CMD_SCAN_ABORTED) scanRead();
    else if (g->cmd == NL80211_CMD_CONNECT && want) {
      struct nlattr *s = attr(a, al, NL80211_ATTR_STATUS_CODE), *m = attr(a, al, NL80211_ATTR_MAC);
      if (!s || *(uint16_t *)AD(s) || !m) { gone("Could not find it"); continue; }
      hs.link = 1; joinEnd = now_ms() + 15000; if (hs.hold && memcmp(hs.ap, AD(m), 6)) hs.hold = 0;   // held keys for another box are dropped
      memcpy(hs.ap, AD(m), 6); if (mem.open) joinedNow = 1;
      if (hs.hold) keysIn();
    } else if (g->cmd == NL80211_CMD_DISCONNECT && want && hs.link) gone("Signal lost");
  }
}
static void *loop(void *x) {
  (void)x; aesTables();
  // the phone's radio appears only once its driver has loaded the chip's firmware, seconds after Starnet OS starts
  // (brcmfmac, 3 Dec): so up to a minute, saying so after two seconds
  for (int i = 0; i < 600 && !(ifx = if_nametoindex(IFN)); i++) { if (i == 20) say(WIFI_NONE, "Waking the WiFi radio"); usleep(100000); }
  if (!ifx || nlOpen() || ifUp(IFN, 1)) { say(WIFI_NONE, "No WiFi radio here"); return 0; }
  struct sockaddr_ll la = { .sll_family = AF_PACKET, .sll_protocol = htons(PAE), .sll_ifindex = ifx };
  pae = socket(AF_PACKET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, htons(PAE)); if (pae < 0 || bind(pae, (void *)&la, sizeof la)) { say(WIFI_NONE, "The radio will not take keys"); return 0; }
  hs.gidx = -1; recall_(); say(WIFI_LOOKING, builtin ? "Looking for the built-in network" : "Looking"); scanGo(); if (want) retryAt = now_ms() + 2500;
  for (;;) {
    struct pollfd p[4] = { { es, POLLIN, 0 }, { pae, POLLIN, 0 }, { cmdPipe[0], POLLIN, 0 }, { dhcpFd, POLLIN, 0 } };
    long long t = now_ms(), next = t + 60000; pthread_mutex_lock(&wm); int aw = awake, st = view.state; pthread_mutex_unlock(&wm);
    long long due[] = { aw ? scanAt : 0, scanning ? scanEnd : 0, aw ? retryAt : 0, joinEnd, dhcpStep ? dhcpNext : 0, renewAt };
    for (int i = 0; i < 6; i++) if (due[i] && due[i] < next) next = due[i];
    poll(p, dhcpFd >= 0 ? 4 : 3, next > t ? (int)(next - t) : 0);
    if (p[0].revents) onEvent();
    if (p[1].revents) { u8 b[1024]; struct sockaddr_ll f; socklen_t l = sizeof f; int n; while ((n = recvfrom(pae, b, sizeof b, 0, (void *)&f, &l)) > 0) { if (want) onEapol(b, n, f.sll_addr); l = sizeof f; } }
    if (dhcpFd >= 0 && p[3].revents) dhcpRead();
    if (joinedNow) { joinedNow = 0; joinEnd = 0; fails = 0; say(WIFI_ADDRESS, "Getting an address"); dhcpStart(); }
    if (p[2].revents) {
      char c[16]; int n = read(cmdPipe[0], c, sizeof c);
      for (int i = 0; i < n; i++) {
        if (c[i] == 's') { if (!scanning) scanGo(); }
        else if (c[i] == 'f') { want = proven = 0; memset(&mem, 0, sizeof mem); store(); dropLink(); retryAt = 0; say(WIFI_OFF, ""); publish(); }
        else if (c[i] == 'n') { if (want && retryAt && !joinEnd) joinGo(); }
        else if (c[i] == 'w') { if (want && retryAt) retryAt = now_ms(); }
        else if (c[i] == 'j') {
          char s[33], w[65]; pthread_mutex_lock(&wm); strcpy(s, askSsid); strcpy(w, askPass); memset(askPass, 0, sizeof askPass); pthread_mutex_unlock(&wm);
          int again = want && proven && !strcmp(s, mem.ssid) && !w[0];
          if (!again) { dropLink(); memset(&mem, 0, sizeof mem); snprintf(mem.ssid, sizeof mem.ssid, "%s", s); mem.open = !w[0]; want = 1; proven = 0; say(WIFI_JOINING, s); if (w[0]) pmkOf(w, s, mem.pmk); }
          memset(w, 0, sizeof w); fails = 0; pthread_mutex_lock(&wm); strcpy(view.ssid, s); pthread_mutex_unlock(&wm); joinGo(); publish();
        }
      }
    }
    t = now_ms();
    if (scanning && t > scanEnd) scanRead();
    if (aw && scanAt && t >= scanAt) scanGo();
    if (joinEnd && t > joinEnd) gone("It did not answer");
    if (aw && want && retryAt && t >= retryAt) { pthread_mutex_lock(&wm); strcpy(view.ssid, mem.ssid); pthread_mutex_unlock(&wm); joinGo(); }
    if (dhcpStep && t >= dhcpNext) {
      if (++dhcpTries > 5) { if (st == WIFI_ON) { dhcpStep = 0; renewAt = t + 30000; } else { gone("It gave no address"); } }
      else { dhcpSend(dhcpStep == 1 ? 1 : 3); dhcpNext = t + 2000; }
    }
    if (renewAt && t >= renewAt && !dhcpStep) { renewAt = 0; dhcpStart(); }
  }
}
static void poke(char c) { (void)!write(cmdPipe[1], &c, 1); }
void wifi_start(void (*f)(void)) {
  changed = f; if (pipe2(cmdPipe, O_CLOEXEC | O_NONBLOCK)) return;
  pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 32768); pthread_t th; pthread_create(&th, &at, loop, 0);
}
void wifi_look(struct wifi_view *o) { pthread_mutex_lock(&wm); *o = view; pthread_mutex_unlock(&wm); }
void wifi_scan(void) { poke('s'); }
void wifi_forget(void) { poke('f'); }
void wifi_join(const char *s, const char *w) { pthread_mutex_lock(&wm); snprintf(askSsid, sizeof askSsid, "%s", s); snprintf(askPass, sizeof askPass, "%s", w); pthread_mutex_unlock(&wm); poke('j'); }
void wifi_nudge(void) { poke('n'); }
void wifi_awake(int on) { pthread_mutex_lock(&wm); awake = on; pthread_mutex_unlock(&wm); poke(on ? 'w' : 'z'); }
