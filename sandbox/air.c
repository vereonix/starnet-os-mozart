// The sandbox's pretend air (1 Dec 2026). Runs before Starnet OS in the sandbox only: puts the
// drivers in, gives three pretend radios and the cable to a separate "access point" side, then
// hands over to /init. The phone's side is left with the radio alone, so anything it reaches, it
// reached over WiFi. The other side: hostapd (real), an address server, and a relay to the station.
// Control, from the PC, on 10.0.2.15:9100: "d" access points off, "u" on; "p" charging, "q" full, "b" low;
// the tilt sensor (3 Dec) "0" standing as it came, "2" upside down, "1" on its side, "f" flat.
// Its battery is files laid over where the kernel would put one: the phone reads them as its own.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <linux/genetlink.h>
#include <linux/if_link.h>
#include <linux/nl80211.h>
#include <linux/rtnetlink.h>
#include <linux/uinput.h>
#include <net/if.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>

static void mods(void) {
  char b[4096], p[128]; int f = open("/sandbox/list", O_RDONLY), n = read(f, b, sizeof b - 1); close(f); if (n < 0) return; b[n] = 0;
  for (char *s = strtok(b, "\n"); s; s = strtok(0, "\n")) { char *a = strchr(s, ' '); if (a) *a++ = 0; snprintf(p, sizeof p, "/mods/%s", s); int m = open(p, O_RDONLY); if (m < 0 || syscall(SYS_finit_module, m, a ? a : "", 0)) dprintf(2, "AIR driver %s: %s\n", s, strerror(errno)); close(m); }
}
static int nl(int proto, char *b, int n) {
  int s = socket(AF_NETLINK, SOCK_RAW, proto); struct sockaddr_nl a = { .nl_family = AF_NETLINK }; static char r[8192]; bind(s, (void *)&a, sizeof a);
  ((struct nlmsghdr *)b)->nlmsg_len = n; send(s, b, n, 0); n = recv(s, r, sizeof r, 0); close(s); memcpy(b, r, n < 2048 ? n : 2048);
  struct nlmsghdr *h = (void *)r; return h->nlmsg_type == NLMSG_ERROR ? ((struct nlmsgerr *)NLMSG_DATA(h))->error : n;
}
static int put(char *b, int n, int t, const void *d, int l) { struct nlattr *a = (void *)(b + n); a->nla_type = t; a->nla_len = NLA_HDRLEN + l; memcpy((char *)a + NLA_HDRLEN, d, l); return n + NLA_ALIGN(a->nla_len); }
static int gen(char *b, int fam, int cmd) { memset(b, 0, 2048); struct nlmsghdr *h = (void *)b; h->nlmsg_type = fam; h->nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK; h->nlmsg_seq = 1; struct genlmsghdr *g = NLMSG_DATA(h); g->cmd = cmd; g->version = 1; return NLMSG_LENGTH(GENL_HDRLEN); }
static void hand(pid_t to) {      // the three radios and the cable, to the other side
  static char b[2048]; int n = gen(b, GENL_ID_CTRL, CTRL_CMD_GETFAMILY), fam = 0; n = put(b, n, CTRL_ATTR_FAMILY_NAME, "nl80211", 8); n = nl(NETLINK_GENERIC, b, n);
  for (char *p = b + NLMSG_LENGTH(GENL_HDRLEN); n > 0 && p < b + 400;) { struct nlattr *a = (void *)p; if (a->nla_len < 4) break; if (a->nla_type == CTRL_ATTR_FAMILY_ID) fam = *(uint16_t *)(p + 4); p += NLA_ALIGN(a->nla_len); }
  for (int i = 1; i <= 3; i++) {
    char f[64], t[16] = ""; snprintf(f, sizeof f, "/sys/class/net/wlan%d/phy80211/index", i); int d = open(f, O_RDONLY); if (d < 0 || read(d, t, 15) < 1) { dprintf(2, "AIR no radio %d\n", i); continue; } close(d);
    uint32_t ph = atoi(t), pid = to; n = gen(b, fam, NL80211_CMD_SET_WIPHY_NETNS); n = put(b, n, NL80211_ATTR_WIPHY, &ph, 4); n = put(b, n, NL80211_ATTR_PID, &pid, 4); int r = nl(NETLINK_GENERIC, b, n); if (r < 0) dprintf(2, "AIR radio %d: %s\n", i, strerror(-r));
  }
  memset(b, 0, sizeof b); struct nlmsghdr *h = (void *)b; h->nlmsg_type = RTM_NEWLINK; h->nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK; struct ifinfomsg *m = NLMSG_DATA(h); m->ifi_index = if_nametoindex("eth0");
  uint32_t pid = to; n = put(b, NLMSG_LENGTH(sizeof *m), IFLA_NET_NS_PID, &pid, 4); int r = nl(NETLINK_ROUTE, b, n); if (r < 0) dprintf(2, "AIR cable: %s\n", strerror(-r));
}
static void up(const char *ifn, const char *ip) {
  int s = socket(AF_INET, SOCK_DGRAM, 0); struct ifreq q; memset(&q, 0, sizeof q); strcpy(q.ifr_name, ifn); struct sockaddr_in *a = (void *)&q.ifr_addr; a->sin_family = AF_INET;
  inet_aton(ip, &a->sin_addr); if (ioctl(s, SIOCSIFADDR, &q)) dprintf(2, "AIR %s: %s\n", ifn, strerror(errno)); inet_aton("255.255.255.0", &a->sin_addr); ioctl(s, SIOCSIFNETMASK, &q);
  q.ifr_flags = IFF_UP | IFF_RUNNING; ioctl(s, SIOCSIFFLAGS, &q); close(s);
}
static void route(const char *gw) {
  static char b[2048]; memset(b, 0, sizeof b); struct nlmsghdr *h = (void *)b; h->nlmsg_type = RTM_NEWROUTE; h->nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK | NLM_F_CREATE; struct rtmsg *r = NLMSG_DATA(h);
  r->rtm_family = AF_INET; r->rtm_table = RT_TABLE_MAIN; r->rtm_protocol = RTPROT_BOOT; r->rtm_type = RTN_UNICAST; struct in_addr g; inet_aton(gw, &g); int n = put(b, NLMSG_LENGTH(sizeof *r), RTA_GATEWAY, &g, 4); n = nl(NETLINK_ROUTE, b, n); if (n < 0) dprintf(2, "AIR way out: %s\n", strerror(-n));
}
static pid_t hostapd(void) {
  pid_t p = fork(); if (p) return p;
  int f = open("/hostapd.log", O_WRONLY | O_CREAT | O_APPEND, 0600); dup2(f, 1); dup2(f, 2);
  setenv("LD_LIBRARY_PATH", "/usr/lib", 1); execl("/usr/sbin/hostapd", "hostapd", "/sandbox/ap1.conf", "/sandbox/ap2.conf", "/sandbox/ap3.conf", (char *)0); _exit(1);
}
static void addresses(void) {     // hands 192.168.77.50 to whoever asks; one phone is all there is
  int s = socket(AF_INET, SOCK_DGRAM, 0), on = 1; struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(67) }; setsockopt(s, SOL_SOCKET, SO_BROADCAST, &on, 4); setsockopt(s, SOL_SOCKET, SO_BINDTODEVICE, "wlan1", 5); bind(s, (void *)&a, sizeof a);
  uint8_t p[600];
  for (;;) {
    int n = recv(s, p, sizeof p, 0), t = 0; if (n < 244) continue;
    for (uint8_t *o = p + 240; o < p + n && *o != 255; o += 2 + o[1]) if (*o == 53) t = o[2];
    if (t != 1 && t != 3) continue;
    p[0] = 2; memcpy(p + 16, "\xc0\xa8\x4d\x32", 4); memcpy(p + 20, "\xc0\xa8\x4d\x01", 4);
    static const uint8_t o[] = { 54, 4, 192, 168, 77, 1, 51, 4, 0, 0, 0, 120, 1, 4, 255, 255, 255, 0, 3, 4, 192, 168, 77, 1, 255 }; p[240] = 53; p[241] = 1; p[242] = t == 1 ? 2 : 5; memcpy(p + 243, o, sizeof o); memset(p + 243 + sizeof o, 0, 32);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(68) }; to.sin_addr.s_addr = INADDR_BROADCAST; sendto(s, p, 300, 0, (void *)&to, sizeof to);
  }
}
static int listenOn(const char *ip, int port) { int s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), on = 1; struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port) }; inet_aton(ip, &a.sin_addr); setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, 4); if (bind(s, (void *)&a, sizeof a) || listen(s, 8)) dprintf(2, "AIR listen %d: %s\n", port, strerror(errno)); return s; }
static void relay(const char *ip, int port) {
  int l = listenOn("192.168.77.1", 8098); signal(SIGCHLD, SIG_IGN);
  for (;;) {
    int c = accept(l, 0, 0); if (c < 0) continue;
    if (fork()) { close(c); continue; }
    int s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port) }; inet_aton(ip, &a.sin_addr); if (connect(s, (void *)&a, sizeof a)) _exit(1);
    struct pollfd p[2] = { { c, POLLIN, 0 }, { s, POLLIN, 0 } }; char b[4096];
    for (;;) { poll(p, 2, 60000); for (int i = 0; i < 2; i++) if (p[i].revents) { int n = read(p[i].fd, b, sizeof b); if (n <= 0) _exit(0); if (write(p[!i].fd, b, n) != n) _exit(0); } if (!p[0].revents && !p[1].revents) _exit(0); }
  }
}
// The pretend vibration motor (2 Dec): a force feedback device made through uinput, as gpio-vibrator is on the phone's
// Linux. Starnet OS finds it, uploads a rumble and plays it; each play is said on the console as "AIR MOTOR <ms> ms"
// with the length it was given, so a test reads what the motor was told, not what the phone says it did.
static void motor(int ready) {
  int u = open("/dev/uinput", O_RDWR | O_CLOEXEC), len[8] = { 0 };
  if (u < 0) { dprintf(2, "AIR no motor: %s\n", strerror(errno)); (void)!write(ready, "n", 1); _exit(0); }
  ioctl(u, UI_SET_EVBIT, EV_FF); ioctl(u, UI_SET_FFBIT, FF_RUMBLE);
  struct uinput_setup s; memset(&s, 0, sizeof s); s.id.bustype = BUS_VIRTUAL; s.id.vendor = 0x5354; s.id.product = 1; strcpy(s.name, "vibrator"); s.ff_effects_max = 8;
  if (ioctl(u, UI_DEV_SETUP, &s) || ioctl(u, UI_DEV_CREATE)) { dprintf(2, "AIR no motor: %s\n", strerror(errno)); (void)!write(ready, "n", 1); _exit(0); }
  (void)!write(ready, "m", 1); close(ready);
  for (struct input_event ev;;) {
    if (read(u, &ev, sizeof ev) != sizeof ev) continue;
    if (ev.type == EV_UINPUT && ev.code == UI_FF_UPLOAD) { struct uinput_ff_upload up; memset(&up, 0, sizeof up); up.request_id = ev.value; if (ioctl(u, UI_BEGIN_FF_UPLOAD, &up)) continue;
      if (up.effect.type == FF_RUMBLE && up.effect.id >= 0 && up.effect.id < 8 && (up.effect.u.rumble.strong_magnitude || up.effect.u.rumble.weak_magnitude)) len[up.effect.id] = up.effect.replay.length; else up.retval = -EINVAL;
      ioctl(u, UI_END_FF_UPLOAD, &up); }
    else if (ev.type == EV_UINPUT && ev.code == UI_FF_ERASE) { struct uinput_ff_erase er; memset(&er, 0, sizeof er); er.request_id = ev.value; if (!ioctl(u, UI_BEGIN_FF_ERASE, &er)) ioctl(u, UI_END_FF_ERASE, &er); }
    else if (ev.type == EV_FF && ev.value > 0 && ev.code < 8) dprintf(2, "AIR MOTOR %d ms\n", len[ev.code]);
  }
}
// The pretend tilt sensor (3 Dec): an accelerometer made through uinput, as the Mozart's will be once its driver is written.
// Read the Android way, 256 to a g: standing as it came Y is +256, upside down -256, lying on its back Z +256. Made by
// main before the access point side is forked, which keeps it and moves it; each move is said as "AIR TILT <how>".
static int tilt = -1;
static void tiltTo(int x, int y, int z, const char *how) {
  struct input_event e[4]; memset(e, 0, sizeof e); int v[3] = { x, y, z };
  for (int i = 0; i < 3; i++) { e[i].type = EV_ABS; e[i].code = ABS_X + i; e[i].value = v[i]; } e[3].type = EV_SYN; e[3].code = SYN_REPORT;
  if (tilt >= 0 && write(tilt, e, sizeof e) == sizeof e) dprintf(2, "AIR TILT %s\n", how);
}
static void tiltMake(void) {
  int u = open("/dev/uinput", O_RDWR | O_CLOEXEC); if (u < 0) { dprintf(2, "AIR no tilt sensor: %s\n", strerror(errno)); return; }
  ioctl(u, UI_SET_EVBIT, EV_ABS); ioctl(u, UI_SET_PROPBIT, INPUT_PROP_ACCELEROMETER);
  for (int a = ABS_X; a <= ABS_Z; a++) { struct uinput_abs_setup s; memset(&s, 0, sizeof s); s.code = a; s.absinfo.minimum = -512; s.absinfo.maximum = 511; s.absinfo.resolution = 256; ioctl(u, UI_SET_ABSBIT, a); ioctl(u, UI_ABS_SETUP, &s); }
  struct uinput_setup s; memset(&s, 0, sizeof s); s.id.bustype = BUS_VIRTUAL; s.id.vendor = 0x5354; s.id.product = 2; strcpy(s.name, "accelerometer");
  if (ioctl(u, UI_DEV_SETUP, &s) || ioctl(u, UI_DEV_CREATE)) { dprintf(2, "AIR no tilt sensor: %s\n", strerror(errno)); close(u); return; }
  tilt = u; tiltTo(0, 256, 0, "standing as it came");
}
static void word(const char *f, const char *v) { char p[64]; snprintf(p, sizeof p, "/sandbox/ps/battery/%s", f); int d = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644); (void)!write(d, v, strlen(v)); close(d); }
static void battery(const char *pc, const char *st) { word("capacity", pc); word("status", st); }
static void apSide(int go) {
  char c; unshare(CLONE_NEWNET | CLONE_NEWNS); (void)!write(go, "r", 1); if (read(go, &c, 1) != 1) _exit(1);
  mount(0, "/", 0, MS_REC | MS_PRIVATE, 0); mount("sys", "/sys", "sysfs", 0, 0);
  char cmd[1024] = "", st[64] = "10.0.2.2:8098"; int f = open("/proc/cmdline", O_RDONLY); (void)!read(f, cmd, 1023); close(f); char *p = strstr(cmd, "air.station="); if (p) { p += 12; int n = strcspn(p, " \n"); if (n > 63) n = 63; memcpy(st, p, n); st[n] = 0; }
  int port = 8098; if ((p = strchr(st, ':'))) { *p = 0; port = atoi(p + 1); }
  up("lo", "127.0.0.1"); up("eth0", "10.0.2.15"); route("10.0.2.2"); pid_t ap = hostapd(); sleep(1); up("wlan1", "192.168.77.1");
  if (!fork()) addresses();
  if (!fork()) relay(st, port);
  int l = listenOn("10.0.2.15", 9100);
  for (;;) { int k = accept4(l, 0, 0, SOCK_CLOEXEC); if (k < 0) continue; if (read(k, &c, 1) == 1) { if (c == 'd' && ap) { kill(ap, SIGTERM); waitpid(ap, 0, 0); ap = 0; dprintf(2, "AIR access points off\n"); } if (c == 'u' && !ap) { ap = hostapd(); sleep(1); up("wlan1", "192.168.77.1"); dprintf(2, "AIR access points on\n"); }
      if (c == 'p') battery("61", "Charging"); if (c == 'q') battery("100", "Full"); if (c == 'b') battery("9", "Discharging"); if (c == 'y') battery("20", "Discharging"); if (c == 'z') battery("20", "Charging"); if (c == 'n') battery("72", "Discharging");
      if (c == '0') tiltTo(0, 256, 0, "standing as it came"); if (c == '2') tiltTo(0, -256, 0, "upside down"); if (c == '1') tiltTo(256, 0, 0, "on its side"); if (c == '3') tiltTo(-256, 0, 0, "on its side, buttons left"); if (c == 'f') tiltTo(0, 0, 256, "flat");
      if (c == 'l') { char b[4096]; int f = open("/hostapd.log", O_RDONLY), n; lseek(f, -4000, SEEK_END); while ((n = read(f, b, sizeof b)) > 0) (void)!write(k, b, n); close(f); } } close(k); }
}
int main(void) {
  mkdir("/usr", 0755); mount("proc", "/proc", "proc", 0, 0); mount("sys", "/sys", "sysfs", 0, 0); mount("dev", "/dev", "devtmpfs", 0, 0);
  int con = open("/dev/console", O_RDWR); if (con >= 0) { dup2(con, 0); dup2(con, 1); dup2(con, 2); if (con > 2) close(con); }
  mkdir("/sandbox/ps", 0755); mount("ps", "/sandbox/ps", "tmpfs", 0, 0); mkdir("/sandbox/ps/battery", 0755); word("type", "Battery\n"); battery("72", "Discharging");
  if (mount("/sandbox/ps", "/sys/class/power_supply", 0, MS_BIND, 0)) dprintf(2, "AIR battery: %s\n", strerror(errno));
  mods(); for (int i = 0; i < 40 && !(if_nametoindex("wlan3") && if_nametoindex("eth0")); i++) usleep(50000);
  { int mp[2]; char m; if (!pipe(mp)) { if (!fork()) { close(mp[0]); motor(mp[1]); } close(mp[1]); (void)!read(mp[0], &m, 1); close(mp[0]); } }    // made before the phone looks for its inputs
  tiltMake();
  int sp[2]; char c; socketpair(AF_UNIX, SOCK_STREAM, 0, sp); pid_t k = fork(); if (!k) { close(sp[0]); apSide(sp[1]); }
  close(sp[1]); if (read(sp[0], &c, 1) == 1) hand(k); (void)!write(sp[0], "g", 1); close(sp[0]);
  execl("/init", "/init", (char *)0); dprintf(2, "AIR no /init\n"); for (;;) pause();
}
