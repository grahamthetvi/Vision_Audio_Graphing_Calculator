#pragma once

#include "esp_err.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Start the amp output. Mixes speech, the graph tone and clicks. */
esp_err_t audio_init(void);

/** Turn the continuous graph tone on or off. */
void audio_start(void);
void audio_stop(void);

/** User mute for tone and clicks. */
void audio_set_muted(bool muted);

/** Change volume by steps (0-10). Returns the new level. */
int audio_change_volume(int delta);

/**
 * Update the continuous tone. An invalid or out-of-range freq_hz fades it to
 * silence until the next valid one. pan is reserved (mono amp).
 */
void audio_update_tone(float freq_hz, float pan, bool is_negative);

void audio_play_click(void);

/** Queue mono speech samples at BOARD_I2S_SAMPLE_RATE; blocks while the buffer is full. */
void audio_write_speech(const int16_t *samples, size_t count);

/** Drop speech that has been queued but not played. */
void audio_flush_speech(void);

bool audio_speech_playing(void);

#ifdef __cplusplus
}
#endif
