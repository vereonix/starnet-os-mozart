// The Mozart's speaker (codec.c): a note at a time from the sound chip's own tone generator.
#pragma once
int codec_here(void);                          // 1 on the Mozart
void codec_note(int hz, int ms, int quieter);  // plays and waits; quieter in decibels, 0 to 63
void codec_rest(void);                         // amplifier off and the chip reset, after a quiet while
