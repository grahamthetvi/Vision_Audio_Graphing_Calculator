/*
 * Turns USB keyboard reports from a number pad into calculator keys.
 * No ESP-IDF dependencies, so host_tests can run it on a computer.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    KEY_NONE = 0,
    KEY_0, KEY_1, KEY_2, KEY_3, KEY_4,
    KEY_5, KEY_6, KEY_7, KEY_8, KEY_9,
    KEY_00,
    KEY_DOT,
    KEY_DIVIDE,
    KEY_MULTIPLY,
    KEY_MINUS,
    KEY_PLUS,
    KEY_ENTER,
    KEY_BACKSPACE,
    KEY_2ND,          /* Num Lock */
    KEY_CONNECTED,    /* number pad plugged in */
    KEY_DISCONNECTED, /* number pad unplugged */
} key_code_t;

/* Many pads send "00" as two fast 0 presses. People cannot double-tap this quickly. */
#define NUMPAD_DOUBLE_ZERO_MS 60

typedef struct {
    uint8_t prev[6];
    bool zero_pending;
    uint32_t zero_ms;
    key_code_t queue[16];
    uint8_t head, count;
} numpad_decoder_t;

void numpad_reset(numpad_decoder_t *d);

/** Feed one 8-byte USB boot-protocol keyboard report. */
void numpad_feed(numpad_decoder_t *d, const uint8_t *report, size_t len, uint32_t now_ms);

/** Next decoded key, or KEY_NONE. Call regularly so a single 0 is released on time. */
key_code_t numpad_next(numpad_decoder_t *d, uint32_t now_ms);

#ifdef __cplusplus
}
#endif
