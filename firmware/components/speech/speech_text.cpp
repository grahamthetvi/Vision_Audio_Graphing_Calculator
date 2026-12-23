/* Turns math shorthand into spoken words. No ESP-IDF dependencies (host-testable). */
#include "speech_text.h"

#include <cctype>
#include <cstdio>
#include <cstring>

static void append(char **dst, size_t *rem, const char *s) {
    if (!dst || !*dst || !rem || *rem == 0) return;
    while (*s && *rem > 1) {
        **dst = *s++;
        ++(*dst);
        --(*rem);
    }
    **dst = '\0';
}

void speech_prepare_text(const char *in, char *out, size_t out_len) {
    if (!out || out_len == 0) return;
    out[0] = '\0';
    if (!in) return;

    char *dst = out;
    size_t rem = out_len;
    const char *p = in;
    while (*p && rem > 1) {
        if (std::strncmp(p, "NaN", 3) == 0 && !std::isalnum((unsigned char)p[3])) {
            append(&dst, &rem, "undefined");
            p += 3;
            continue;
        }
        if ((p[0] == 'y' || p[0] == 'Y') && p[1] >= '1' && p[1] <= '4' && !std::isalnum((unsigned char)p[2])) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "Y %c", p[1]);
            append(&dst, &rem, buf);
            p += 2;
            continue;
        }
        if (std::strncmp(p, "sin", 3) == 0 && !std::isalnum((unsigned char)p[3])) {
            append(&dst, &rem, " sine");
            p += 3;
            continue;
        }
        if (std::strncmp(p, "cos", 3) == 0 && !std::isalnum((unsigned char)p[3])) {
            append(&dst, &rem, " cosine");
            p += 3;
            continue;
        }
        if (std::strncmp(p, "tan", 3) == 0 && !std::isalnum((unsigned char)p[3])) {
            append(&dst, &rem, " tangent");
            p += 3;
            continue;
        }
        if (std::strncmp(p, "sqrt", 4) == 0 && !std::isalnum((unsigned char)p[4])) {
            append(&dst, &rem, " square root");
            p += 4;
            continue;
        }
        if (*p == '+') { append(&dst, &rem, " plus "); ++p; continue; }
        if (*p == '*') { append(&dst, &rem, " times "); ++p; continue; }
        if (*p == '/') { append(&dst, &rem, " divided by "); ++p; continue; }
        if (*p == '^') { append(&dst, &rem, " to the power of "); ++p; continue; }
        /* Separate factors so "2x" and "2pix" are read as "2 x" and "2 pi x". */
        const bool after_factor = p != in && (std::isdigit((unsigned char)p[-1]) || p[-1] == 'x');
        if (*p == 'x' && after_factor) { append(&dst, &rem, " x"); ++p; continue; }
        if (std::strncmp(p, "pi", 2) == 0 && (p == in || after_factor || !std::isalpha((unsigned char)p[-1]))
            && (!std::isalpha((unsigned char)p[2]) || p[2] == 'x')) {
            append(&dst, &rem, " pi ");
            p += 2;
            continue;
        }
        if (*p == '(') { append(&dst, &rem, " open paren "); ++p; continue; }
        if (*p == ')') { append(&dst, &rem, " close paren "); ++p; continue; }
        if (*p == '-' && (p == in || !(std::isalnum((unsigned char)p[-1]) || p[-1] == ')'))) {
            append(&dst, &rem, " negative ");
            ++p;
            continue;
        }
        if (*p == '-') { append(&dst, &rem, " minus "); ++p; continue; }

        *dst++ = *p++;
        --rem;
        *dst = '\0';
    }
}
