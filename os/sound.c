// Starnet OS's sound (1 Dec 2026, Vereonix: "build sound"): ALSA spoken straight, no library and no sound
// files. Every sound is a few notes worked out as they play. One thread; the speaker is opened to
// play and closed straight after, the microphone only while it is asked for.
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sound/asound.h>
#include "sound.h"
#include "codec.h"

const char *SOUND_NAME[S_N] = { "KEY", "VOLUME", "SENT", "ODIN ANSWERED", "ALERT", "BATTERY LOW", "SOMETHING WRONG", "HELLO" };
struct note { short hz, ms; };         // hz 0 is a rest, ms 0 the end
static const struct note TUNE[S_N][8] = {
  { { 1500, 14 } }, { { 880, 60 } }, { { 660, 70 }, { 990, 90 } }, { { 784, 110 }, { 1047, 110 }, { 1319, 220 } },
  { { 988, 140 }, { 0, 60 }, { 988, 140 }, { 0, 60 }, { 1319, 300 } }, { { 440, 180 }, { 0, 60 }, { 330, 320 } },
  { { 330, 120 }, { 233, 260 } }, { { 523, 90 }, { 659, 90 }, { 784, 90 }, { 1047, 240 } } };
static const short GAIN[11] = { 0, 400, 700, 1150, 1900, 3000, 4700, 7200, 11000, 16500, 24000 };

enum { PERIOD = 1024, VOICES = 4, RECRATE = 16000, RECMAX = RECRATE * 4 };
static pthread_mutex_t sm = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t sc = PTHREAD_COND_INITIALIZER;
static void (*changed)(void);
static int vol = 6, queue[VOICES], queued, wantMic, micStop, mic = MIC_NONE, level, heard, speaker;
static int16_t rec[RECMAX]; static int recN;
static int16_t pcm[PERIOD * 2];
static char outDev[32], inDev[32];
static int tones;                      // 1 on the Mozart: no sound card, the chip makes the notes itself (codec.c)

// ---- the sound card ------------------------------------------------------------------------
static struct snd_mask *mask(struct snd_pcm_hw_params *p, int n) { return &p->masks[n - SNDRV_PCM_HW_PARAM_FIRST_MASK]; }
static struct snd_interval *ival(struct snd_pcm_hw_params *p, int n) { return &p->intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL]; }
static void only(struct snd_pcm_hw_params *p, int n, unsigned bit) { struct snd_mask *m = mask(p, n); memset(m, 0, sizeof *m); m->bits[bit / 32] = 1u << bit % 32; }
static void exact(struct snd_pcm_hw_params *p, int n, unsigned v) { struct snd_interval *i = ival(p, n); memset(i, 0, sizeof *i); i->min = i->max = v; i->integer = 1; }
static int openPcm(const char *dev, int capture, int *rate, int *ch) {
  static const int R[] = { 48000, 44100, 16000, 8000 };
  int f = open(dev, (capture ? O_RDONLY : O_WRONLY) | O_CLOEXEC | O_NONBLOCK); if (f < 0) return -1;
  fcntl(f, F_SETFL, 0);                // asked without waiting (the card may be busy), then worked with waiting
  for (int r = 0; r < 4; r++) for (int c = 2, k = 0; k < 2; k++, c = 3 - c) {
    struct snd_pcm_hw_params p; memset(&p, 0, sizeof p);
    for (int i = SNDRV_PCM_HW_PARAM_FIRST_MASK; i <= SNDRV_PCM_HW_PARAM_LAST_MASK; i++) memset(mask(&p, i), 0xff, sizeof *mask(&p, i));
    for (int i = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; i <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL; i++) ival(&p, i)->max = UINT_MAX;
    p.rmask = p.info = ~0u;
    only(&p, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED); only(&p, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE); only(&p, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    exact(&p, SNDRV_PCM_HW_PARAM_RATE, R[r]); exact(&p, SNDRV_PCM_HW_PARAM_CHANNELS, c); exact(&p, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, PERIOD);
    ival(&p, SNDRV_PCM_HW_PARAM_PERIODS)->min = 2; ival(&p, SNDRV_PCM_HW_PARAM_PERIODS)->max = capture ? 4 : 8;
    if (ioctl(f, SNDRV_PCM_IOCTL_HW_PARAMS, &p)) continue;
    unsigned buf = ival(&p, SNDRV_PCM_HW_PARAM_BUFFER_SIZE)->min; struct snd_pcm_sw_params s; memset(&s, 0, sizeof s);
    s.period_step = 1; s.avail_min = PERIOD; s.start_threshold = capture ? 1 : 3 * PERIOD; s.stop_threshold = buf; s.boundary = buf; while (s.boundary * 2 <= (unsigned long)LONG_MAX - buf) s.boundary *= 2;
    if (ioctl(f, SNDRV_PCM_IOCTL_SW_PARAMS, &s) || ioctl(f, SNDRV_PCM_IOCTL_PREPARE)) continue;
    *rate = R[r]; *ch = c; return f;
  }
  close(f); errno = EINVAL; return -1;
}
// One period out. A card that stalls answers EIO after the kernel has waited a fifth of a second: asked again,
// then stopped and started afresh, then given up.
static int giveOut(int f, int ch) {
  int done = 0;
  for (int t = 0; t < 12 && done < PERIOD;) {
    struct snd_xferi x = { .buf = pcm + done * ch, .frames = PERIOD - done };
    if (!ioctl(f, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x)) { done += (int)x.result; if (x.result <= 0) t++; continue; }
    t++; if (errno != EPIPE && errno != EIO && errno != EINTR) return -1;
    if (errno == EPIPE || (errno == EIO && t % 3 == 0)) { if (errno == EIO) { dprintf(2, "SOUND started afresh\n"); ioctl(f, SNDRV_PCM_IOCTL_DROP); } if (ioctl(f, SNDRV_PCM_IOCTL_PREPARE)) return -1; }
  }
  return done < PERIOD ? -1 : 0;
}
// ---- the notes -------------------------------------------------------------------------------
static struct voice { const struct note *n; unsigned ph; int at; } v[VOICES];
// A sine near enough, from one turn of a 16 bit phase: two parabolas.
static int wave(unsigned ph) { int x = (int)((ph >> 16) & 0x7fff) - 0x4000, y = 32767 - (int)((long long)x * x * 32767 / (0x4000 * 0x4000)); return ph & 0x80000000u ? -y : y; }
static int next(struct voice *o, int rate) {
  while (o->n && o->n->ms && o->at >= o->n->ms * rate / 1000) { o->n++; o->at = 0; }
  if (!o->n || !o->n->ms) { o->n = 0; return 0; }
  int len = o->n->ms * rate / 1000, up = rate / 250, e = o->at < up ? o->at * 4096 / up : (len - o->at) * 4096 / (len - up + 1); o->at++;
  if (!o->n->hz) return 0;
  o->ph += (unsigned)(((unsigned long long)o->n->hz << 32) / rate);
  return wave(o->ph) * e / 4096;
}
static void addWaiting(void) {         // the lock is held
  while (queued) { int s = queue[--queued]; for (int i = 0; i < VOICES; i++) if (!v[i].n) { v[i] = (struct voice){ TUNE[s], 0, 0 }; break; } }
}
static int anyVoice(void) { for (int i = 0; i < VOICES; i++) if (v[i].n) return 1; return 0; }
static void play(int playRec) {
  int rate, ch, f = openPcm(outDev, 0, &rate, &ch); if (f < 0) { dprintf(2, "SOUND no speaker: %s\n", strerror(errno)); pthread_mutex_lock(&sm); queued = 0; pthread_mutex_unlock(&sm); return; }
  long pos = 0, tail = 0;
  for (;;) {
    pthread_mutex_lock(&sm); addWaiting(); int g = GAIN[vol], stop = playRec && micStop; pthread_mutex_unlock(&sm);
    int more = anyVoice() || (playRec && !stop && pos < (long long)recN * rate / RECRATE);
    if (!more && tail++) break;          // one quiet period last, so the end is not cut
    for (int i = 0; i < PERIOD; i++) {
      int s = 0; for (int k = 0; k < VOICES; k++) if (v[k].n) s += next(&v[k], rate);
      if (playRec && !stop) { long at = (long)((long long)pos * RECRATE / rate); if (at < recN) s += rec[at]; pos++; }
      s = (int)((long long)s * g / 32768); s = s > 32767 ? 32767 : s < -32768 ? -32768 : s;
      if (ch == 2) pcm[i * 2] = pcm[i * 2 + 1] = (int16_t)s; else pcm[i] = (int16_t)s;
    }
    if (giveOut(f, ch)) { dprintf(2, "SOUND lost: %s\n", strerror(errno)); memset(v, 0, sizeof v); break; }
  }
  ioctl(f, SNDRV_PCM_IOCTL_DRAIN); close(f);
}
// ---- the microphone --------------------------------------------------------------------------
static void listen_(void) {
  int rate, ch, f = openPcm(inDev, 1, &rate, &ch); recN = 0;
  if (f < 0) { dprintf(2, "MIC not opened: %s\n", strerror(errno)); pthread_mutex_lock(&sm); mic = MIC_FAILED; pthread_mutex_unlock(&sm); changed(); return; }
  pthread_mutex_lock(&sm); mic = MIC_ON; heard = 0; pthread_mutex_unlock(&sm); dprintf(2, "MIC ON\n"); changed();
  int got = 0, top = 0, bad = 0; long acc = 0; int n = 0; unsigned step = 0;
  while (recN < RECMAX) {
    pthread_mutex_lock(&sm); int stop = micStop; pthread_mutex_unlock(&sm); if (stop) break;
    if (!got) ioctl(f, SNDRV_PCM_IOCTL_START);
    struct pollfd p = { f, POLLIN, 0 }; if (poll(&p, 1, 400) <= 0) { if (++bad > 8) break; got = 1; continue; }
    struct snd_xferi x = { .buf = pcm, .frames = PERIOD };
    if (ioctl(f, SNDRV_PCM_IOCTL_READI_FRAMES, &x)) { if (errno == EPIPE && ++bad < 8 && !ioctl(f, SNDRV_PCM_IOCTL_PREPARE)) { got = 0; continue; } break; }
    got = 1; top = 0;
    for (int i = 0; i < (int)x.result && recN < RECMAX; i++) {
      int s = ch == 2 ? (pcm[i * 2] + pcm[i * 2 + 1]) / 2 : pcm[i]; if (abs(s) > top) top = abs(s);
      acc += s; n++; step += RECRATE; if (step >= (unsigned)rate) { step -= rate; rec[recN++] = (int16_t)(acc / n); acc = n = 0; }
    }
    pthread_mutex_lock(&sm); level = top * 100 / 32768; if (level > heard) heard = level; pthread_mutex_unlock(&sm); changed();
  }
  ioctl(f, SNDRV_PCM_IOCTL_DROP); close(f);
  pthread_mutex_lock(&sm); int stopped = micStop, h = heard; level = 0; mic = stopped || !recN ? recN ? MIC_OFF : MIC_FAILED : MIC_PLAYING; if (stopped) mic = MIC_OFF; int go = mic == MIC_PLAYING; pthread_mutex_unlock(&sm);
  dprintf(2, "MIC OFF %d ms, loudest %d\n", recN * 1000 / RECRATE, h); changed();
  if (go) { play(1); pthread_mutex_lock(&sm); mic = MIC_OFF; pthread_mutex_unlock(&sm); dprintf(2, "MIC PLAYED\n"); changed(); }
  memset(rec, 0, sizeof rec); recN = 0;  // nothing that was said is kept
}
// On the Mozart a tune is its notes one after another. A key's tick is quieter than the rest. The amplifier and the
// chip are left on for a while, so the next sound starts at once, then put to sleep.
static void playTones(void) {
  for (;;) {
    pthread_mutex_lock(&sm); int s = -1; if (queued) { s = queue[0]; memmove(queue, queue + 1, --queued * sizeof *queue); } int level_ = vol; pthread_mutex_unlock(&sm);
    if (s < 0) return;
    for (const struct note *n = TUNE[s]; level_ && n->ms; n++) {
      if (!n->hz) usleep(n->ms * 1000);
      else codec_note(n->hz, n->ms, (10 - level_) * 4 + (s == S_TICK ? 6 : 0));
    }
  }
}
static void *loop(void *x) {
  (void)x;
  for (;;) {
    pthread_mutex_lock(&sm);
    if (tones && !queued) {
      struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec += 8;
      while (!queued) if (pthread_cond_timedwait(&sc, &sm, &t) == ETIMEDOUT) break;
      if (!queued) { pthread_mutex_unlock(&sm); codec_rest(); pthread_mutex_lock(&sm); }
    }
    while (!queued && !wantMic) pthread_cond_wait(&sc, &sm);
    int m = wantMic; wantMic = 0; pthread_mutex_unlock(&sm);
    if (m) listen_(); else if (tones) playTones(); else play(0);
  }
  return 0;
}
static int find(char *o, char end) {
  for (int c = 0; c < 4; c++) for (int d = 0; d < 4; d++) { snprintf(o, 32, "/dev/snd/pcmC%dD%d%c", c, d, end); if (!access(o, F_OK)) return 1; }
  o[0] = 0; return 0;
}
void sound_start(void (*f)(void)) {
  changed = f; speaker = find(outDev, 'p'); if (find(inDev, 'c')) mic = MIC_OFF;
  if (!speaker && codec_here()) speaker = tones = 1;
  dprintf(2, "SOUND speaker %s, microphone %s\n", tones ? "yes (the chip's tones)" : speaker ? "yes" : "no", inDev[0] ? "yes" : "no");
  if (!speaker && !inDev[0]) return;
  pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 32768); pthread_t th; pthread_create(&th, &at, loop, 0);
}
// TAP SOUNDS (11 Dec): only what answers a touch or a key is held back. Alerts, and any playing of audio files to come, are not.
static int keysOn;
void sound_keys(int on) { pthread_mutex_lock(&sm); keysOn = on; pthread_mutex_unlock(&sm); }
void sound_try(int w) { pthread_mutex_lock(&sm); if (speaker && vol && mic != MIC_ON && queued < VOICES) { queue[queued++] = w; if (w != S_TICK) dprintf(2, "SOUND %s\n", SOUND_NAME[w]); pthread_cond_signal(&sc); } pthread_mutex_unlock(&sm); }
void sound(int w) { pthread_mutex_lock(&sm); int quiet = !keysOn && (w == S_TICK || w == S_VOL || w == S_SENT); pthread_mutex_unlock(&sm); if (!quiet) sound_try(w); }
void sound_volume(int n) { pthread_mutex_lock(&sm); vol = n < 0 ? 0 : n > 10 ? 10 : n; pthread_mutex_unlock(&sm); }
int sound_here(void) { return speaker; }
int mic_on(void) { pthread_mutex_lock(&sm); int ok = mic == MIC_OFF || mic == MIC_FAILED; if (ok) { micStop = 0; wantMic = 1; pthread_cond_signal(&sc); } pthread_mutex_unlock(&sm); return ok; }
void mic_off(void) { pthread_mutex_lock(&sm); micStop = 1; wantMic = 0; pthread_mutex_unlock(&sm); }
int mic_state(int *l, int *h) { pthread_mutex_lock(&sm); int s = mic; *l = level; *h = heard; pthread_mutex_unlock(&sm); return s; }
