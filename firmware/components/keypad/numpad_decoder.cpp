#include "numpad_decoder.h"

#include <cstring>

static key_code_t map_usage(uint8_t u) {
    /* Keypad digits 1-9 and 0 */
    if (u >= 0x59 && u <= 0x61) return (key_code_t)(KEY_1 + (u - 0x59));
    /* Main-row digits, sent by some pads */
    if (u >= 0x1E && u <= 0x26) return (key_code_t)(KEY_1 + (u - 0x1E));
    switch (u) {
        case 0x62: case 0x27: case 0x49: return KEY_0;   /* 0, Insert */
        case 0xB0: return KEY_00;
        case 0x63: case 0x4C: return KEY_DOT;            /* ., Delete */
        case 0x54: return KEY_DIVIDE;
        case 0x55: return KEY_MULTIPLY;
        case 0x56: return KEY_MINUS;
        case 0x57: return KEY_PLUS;
        case 0x58: case 0x28: return KEY_ENTER;
        case 0x2A: case 0xBB: return KEY_BACKSPACE;
        case 0x53: return KEY_2ND;
        /* Pads that handle Num Lock internally may send navigation codes instead */
        case 0x4A: return KEY_7; /* Home */
        case 0x52: return KEY_8; /* Up */
        case 0x4B: return KEY_9; /* Page Up */
        case 0x50: return KEY_4; /* Left */
        case 0x4F: return KEY_6; /* Right */
        case 0x4D: return KEY_1; /* End */
        case 0x51: return KEY_2; /* Down */
        case 0x4E: return KEY_3; /* Page Down */
        default: return KEY_NONE;
    }
}

static void push(numpad_decoder_t *d, key_code_t k) {
    const uint8_t cap = sizeof(d->queue) / sizeof(d->queue[0]);
    if (d->count >= cap) return;
    d->queue[(d->head + d->count) % cap] = k;
    ++d->count;
}

static void release_zero(numpad_decoder_t *d) {
    if (d->zero_pending) {
        d->zero_pending = false;
        push(d, KEY_0);
    }
}

void numpad_reset(numpad_decoder_t *d) { std::memset(d, 0, sizeof(*d)); }

void numpad_feed(numpad_decoder_t *d, const uint8_t *report, size_t len, uint32_t now_ms) {
    if (!report || len < 8) return;
    const uint8_t *keys = report + 2;
    if (keys[0] == 0x01) return; /* rollover error: too many keys held */

    for (int i = 0; i < 6; ++i) {
        const uint8_t u = keys[i];
        if (u == 0 || std::memchr(d->prev, u, sizeof(d->prev))) continue; /* empty or still held */
        const key_code_t k = map_usage(u);
        if (k == KEY_NONE) continue;
        if (k == KEY_0) {
            if (d->zero_pending && now_ms - d->zero_ms <= NUMPAD_DOUBLE_ZERO_MS) {
                d->zero_pending = false;
                push(d, KEY_00);
            } else {
                release_zero(d);
                d->zero_pending = true;
                d->zero_ms = now_ms;
            }
            continue;
        }
        release_zero(d);
        push(d, k);
    }
    std::memcpy(d->prev, keys, sizeof(d->prev));
}

key_code_t numpad_next(numpad_decoder_t *d, uint32_t now_ms) {
    if (d->zero_pending && now_ms - d->zero_ms > NUMPAD_DOUBLE_ZERO_MS) release_zero(d);
    if (d->count == 0) return KEY_NONE;
    const key_code_t k = d->queue[d->head];
    d->head = (uint8_t)((d->head + 1) % (sizeof(d->queue) / sizeof(d->queue[0])));
    --d->count;
    return k;
}
