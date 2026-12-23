#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Sanitize math shorthand into spoken words (port of prepareTextForSpeech). */
void speech_prepare_text(const char *in, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif
