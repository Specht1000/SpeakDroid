#ifndef DROID_AUDIO_H
#define DROID_AUDIO_H

#include <stdbool.h>

void droid_audio_init(void);
bool droid_audio_is_playing(void);

/* Play one embedded asset by its internal name, for example "roger-roger". */
bool droid_audio_play_sound(const char *name);
void droid_audio_print_sounds(void);

void droid_audio_play_wake(void);
void droid_audio_play_hi_droid(void);
void droid_audio_play_attack(void);
void droid_audio_play_stop(void);
void droid_audio_play_status(void);
void droid_audio_play_what_was_that(void);
void droid_audio_play_oh_no(void);
void droid_audio_play_ouch(void);
void droid_audio_play_roger_roger(void);
void droid_audio_play_no(void);
void droid_audio_play_astro_droid(void);
void droid_audio_play_random(void);

void droid_audio_volume_up(void);
void droid_audio_volume_down(void);

#endif /* DROID_AUDIO_H */
