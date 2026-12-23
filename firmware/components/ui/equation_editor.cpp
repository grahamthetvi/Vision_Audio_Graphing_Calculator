#include "equation_editor.h"

#include <cctype>
#include <cstring>

static const char *const kWords[] = {"sqrt(", "sin(", "cos(", "tan(", "pi"};

/* Length of the token at p: a number, a word from kWords, or one character. */
static size_t token_len(const char *p) {
    for (const char *w : kWords) {
        const size_t n = std::strlen(w);
        if (std::strncmp(p, w, n) == 0) return n;
    }
    size_t n = 0;
    while (std::isdigit((unsigned char)p[n]) || p[n] == '.') ++n;
    return n ? n : 1;
}

bool eq_append(char *expr, size_t cap, const char *token) {
    if (std::strlen(expr) + std::strlen(token) + 1 > cap) return false;
    std::strcat(expr, token);
    return true;
}

bool eq_backspace(char *expr, char *removed, size_t removed_cap) {
    const size_t len = std::strlen(expr);
    if (len == 0) return false;
    size_t cut = 1;
    for (const char *w : kWords) {
        const size_t n = std::strlen(w);
        if (len >= n && std::strcmp(expr + len - n, w) == 0) { cut = n; break; }
    }
    if (removed && removed_cap) {
        std::strncpy(removed, expr + len - cut, removed_cap - 1);
        removed[removed_cap - 1] = '\0';
    }
    expr[len - cut] = '\0';
    return true;
}

bool eq_finalize(const char *expr, char *out, size_t out_cap) {
    size_t n = 0;
    int open = 0;
    bool prev_value = false;  /* previous token could end a factor: number, x, pi, ) */
    bool prev_number = false;
    for (const char *p = expr; *p;) {
        const size_t len = token_len(p);
        const bool number = std::isdigit((unsigned char)*p) || *p == '.';
        const bool starts_value = number || std::isalpha((unsigned char)*p) || *p == '(';
        if (prev_value && starts_value && !(prev_number && number)) {
            if (n + 1 >= out_cap) return false;
            out[n++] = '*';
        }
        if (n + len >= out_cap) return false;
        std::memcpy(out + n, p, len);
        n += len;
        const char last = p[len - 1];
        if (last == '(') ++open;
        if (last == ')') --open;
        prev_number = number;
        prev_value = number || last == ')' || last == 'x' || last == 'i';
        p += len;
    }
    for (; open > 0; --open) {
        if (n + 1 >= out_cap) return false;
        out[n++] = ')';
    }
    out[n] = '\0';
    return true;
}
