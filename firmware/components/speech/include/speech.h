#pragma once

#include "esp_err.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Call after audio_init(): the built-in voice plays through the I2S amp. */
esp_err_t speech_init(void);

/** Speak text. interrupt=true silences whatever is being spoken first. */
esp_err_t speech_speak(const char *text, bool interrupt);

/** While muted, new speech is ignored; anything already queued still finishes. */
void speech_set_muted(bool muted);

/** Wait until speech has finished. False on timeout. */
bool speech_wait(uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
