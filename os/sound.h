// Starnet OS's sound (sound.c) and its one light (light.c): what the rest of it asks of them.
#pragma once
enum { S_TICK, S_VOL, S_SENT, S_REPLY, S_ALERT, S_LOW, S_WRONG, S_HELLO, S_N };
extern const char *SOUND_NAME[S_N];
void sound_start(void (*changed)(void));
void sound(int which);                 // from any thread; nothing while the volume is 0
void sound_volume(int v);              // 0 silent to 10
void sound_keys(int on);               // 0: touches and keys make no sound (S_TICK, S_VOL, S_SENT); alerts still do
void sound_try(int which);             // TRY THE SOUNDS: heard whatever sound_keys says
int sound_here(void);                  // 1 if there is a speaker to play to
// The microphone: open only between mic_on and the end of the recording, four seconds at most.
enum { MIC_NONE, MIC_OFF, MIC_ON, MIC_PLAYING, MIC_FAILED };
int mic_on(void);                      // 0 if it could not be asked
void mic_off(void);
int mic_state(int *level, int *heard); // level 0 to 100 as it listens; heard: the loudest of the last recording

// The light: what it means, the most pressing last. light_want says which of them are true now.
enum { L_NONE, L_FULL, L_LOW, L_CRIT, L_THINK, L_MESSAGE, L_ALERT, L_MIC, L_UPDATE, L_N };
extern const char *LIGHT_NAME[L_N], *LIGHT_LOOK[L_N];
int light_start(void);                 // 1 if the phone has a light
int light_set(int which);              // shows it; returns how many ms until light_tick must run, or -1
int light_tick(void);
void light_hold(int which);            // one look shown by hand for ten minutes; -1 gives the light back
