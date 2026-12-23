/*
 * Equation text editing for the number pad. No ESP-IDF dependencies (host-testable).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Append a token such as "7", "x" or "sin(". False if it does not fit. */
bool eq_append(char *expr, size_t cap, const char *token);

/** Remove the last whole token ("sin(" goes in one press). Copies it to removed. */
bool eq_backspace(char *expr, char *removed, size_t removed_cap);

/** Make typed text parseable: "2x" becomes "2*x", and missing ")" are added. */
bool eq_finalize(const char *expr, char *out, size_t out_cap);

#ifdef __cplusplus
}
#endif
