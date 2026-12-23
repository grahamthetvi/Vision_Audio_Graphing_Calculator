#pragma once

#include "esp_err.h"
#include "numpad_decoder.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Start the USB host and wait for a number pad in the background. */
esp_err_t keypad_init(void);

/** Next key press or connect/disconnect event; false when there is none. */
bool keypad_poll(key_code_t *out);

#ifdef __cplusplus
}
#endif
