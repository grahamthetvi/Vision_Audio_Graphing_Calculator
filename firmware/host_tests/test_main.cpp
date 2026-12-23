#include "calc_engine.h"
#include "equation_editor.h"
#include "expr_adapter.h"
#include "graph_engine.h"
#include "numpad_decoder.h"
#include "sonification_math.h"
#include "speech_text.h"
#include "stat_engine.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int g_fails = 0;

static void expect_true(bool cond, const char *msg) {
    if (!cond) {
        std::printf("FAIL: %s\n", msg);
        ++g_fails;
    } else {
        std::printf("ok: %s\n", msg);
    }
}

static void expect_close(double a, double b, double tol, const char *msg) {
    if (!std::isfinite(a) || std::fabs(a - b) > tol) {
        std::printf("FAIL: %s (got %g expected %g)\n", msg, a, b);
        ++g_fails;
    } else {
        std::printf("ok: %s\n", msg);
    }
}

static void press(numpad_decoder_t *d, uint8_t usage, uint32_t ms) {
    const uint8_t down[8] = {0, 0, usage, 0, 0, 0, 0, 0};
    const uint8_t up[8] = {};
    numpad_feed(d, down, 8, ms);
    numpad_feed(d, up, 8, ms + 8);
}

static void test_numpad(void) {
    numpad_decoder_t d;
    numpad_reset(&d);

    /* Every key on the pad, using standard USB keypad codes */
    const struct { uint8_t usage; key_code_t key; } keys[] = {
        {0x53, KEY_2ND}, {0x54, KEY_DIVIDE}, {0x55, KEY_MULTIPLY}, {0x2A, KEY_BACKSPACE},
        {0x5F, KEY_7}, {0x60, KEY_8}, {0x61, KEY_9}, {0x56, KEY_MINUS},
        {0x5C, KEY_4}, {0x5D, KEY_5}, {0x5E, KEY_6}, {0x57, KEY_PLUS},
        {0x59, KEY_1}, {0x5A, KEY_2}, {0x5B, KEY_3}, {0x58, KEY_ENTER},
        {0xB0, KEY_00}, {0x63, KEY_DOT},
    };
    bool all = true;
    uint32_t t = 1000;
    for (const auto &k : keys) {
        press(&d, k.usage, t);
        all = all && numpad_next(&d, t + 8) == k.key && numpad_next(&d, t + 8) == KEY_NONE;
        t += 200;
    }
    expect_true(all, "numpad: every key maps once");

    press(&d, 0x62, 5000);
    expect_true(numpad_next(&d, 5030) == KEY_NONE, "numpad: single 0 waits briefly");
    expect_true(numpad_next(&d, 5061) == KEY_0, "numpad: single 0 arrives");

    press(&d, 0x62, 6000);
    press(&d, 0x62, 6020);
    expect_true(numpad_next(&d, 6030) == KEY_00 && numpad_next(&d, 6200) == KEY_NONE, "numpad: fast 0 0 is the 00 key");

    press(&d, 0x62, 7000);
    press(&d, 0x62, 7150);
    expect_true(numpad_next(&d, 7300) == KEY_0 && numpad_next(&d, 7300) == KEY_0, "numpad: 0 typed twice by hand is 0 0");

    press(&d, 0x62, 8000);
    press(&d, 0x59, 8030);
    expect_true(numpad_next(&d, 8040) == KEY_0 && numpad_next(&d, 8040) == KEY_1, "numpad: 0 then 1 keeps order");

    const uint8_t held[8] = {0, 0, 0x5D, 0, 0, 0, 0, 0};
    const uint8_t two[8] = {0, 0, 0x5D, 0x5E, 0, 0, 0, 0};
    numpad_feed(&d, held, 8, 9000);
    numpad_feed(&d, held, 8, 9010);
    numpad_feed(&d, two, 8, 9020);
    expect_true(numpad_next(&d, 9030) == KEY_5 && numpad_next(&d, 9030) == KEY_6 && numpad_next(&d, 9030) == KEY_NONE,
                "numpad: held key does not repeat");
}

static void expect_final(const char *typed, const char *want) {
    char out[128];
    expect_true(eq_finalize(typed, out, sizeof(out)) && std::strcmp(out, want) == 0, typed);
}

static void test_equation_editor(void) {
    expect_final("2x", "2*x");
    expect_final("2x^2-3x+1.5", "2*x^2-3*x+1.5");
    expect_final("3sin(2x", "3*sin(2*x)");
    expect_final("(x+1)(x-1)", "(x+1)*(x-1)");
    expect_final("xsin(x)", "x*sin(x)");
    expect_final("2pix", "2*pi*x");
    expect_final("sqrt(x)2", "sqrt(x)*2");
    expect_final("cos(sin(x", "cos(sin(x))");
    expect_final("10.25+x", "10.25+x");

    char out[8];
    expect_true(!eq_finalize("2x2x2x2x", out, sizeof(out)), "eq: overflow refused");

    char e[16] = "";
    char gone[8];
    eq_append(e, sizeof(e), "2");
    eq_append(e, sizeof(e), "sin(");
    expect_true(eq_backspace(e, gone, sizeof(gone)) && std::strcmp(gone, "sin(") == 0 && std::strcmp(e, "2") == 0,
                "eq: backspace removes whole function");
    expect_true(!eq_append(e, sizeof(e), "123456789012345"), "eq: full buffer refused");

    expect_close(expr_eval_string("-x^2", 3, ANGLE_RAD), -9, 1e-12, "-x^2 at 3 is -9");
    expect_close(expr_eval_string("2^3^2", 0, ANGLE_RAD), 512, 1e-9, "2^3^2 is 512");
}

static void expect_spoken(const char *in, const char *want) {
    char out[256], squeezed[256];
    speech_prepare_text(in, out, sizeof(out));
    size_t n = 0;
    for (const char *p = out; *p; ++p) {
        if (*p == ' ' && (n == 0 || squeezed[n - 1] == ' ')) continue;
        squeezed[n++] = *p;
    }
    while (n && squeezed[n - 1] == ' ') --n;
    squeezed[n] = '\0';
    if (std::strcmp(squeezed, want) != 0) std::printf("  spoken: \"%s\"\n", squeezed);
    expect_true(std::strcmp(squeezed, want) == 0, in);
}

static void test_speech_text(void) {
    expect_spoken("sin(x)", "sine open paren x close paren");
    expect_spoken("(x)-3", "open paren x close paren minus 3");
    expect_spoken("X equals -3.5", "X equals negative 3.5");
    expect_spoken("3sin(2pix)", "3 sine open paren 2 pi x close paren");
    expect_spoken("xsqrt(x)", "x square root open paren x close paren");
    expect_spoken("Deleted pi", "Deleted pi");
    expect_spoken("2x-3", "2 x minus 3");
    expect_spoken("2*x^2", "2 times x to the power of 2");
}

int main() {
    test_numpad();
    test_equation_editor();
    test_speech_text();

    std::printf("=== Vision Audio Graphs host golden tests (NO CAS) ===\n");

    // StatEngine
    expect_close(stat_erf(0), 0, 1e-12, "erf(0)");
    expect_close(stat_erf(1), 0.84270079, 1e-5, "erf(1)");
    expect_close(stat_Phi(0), 0.5, 1e-9, "Phi(0)");
    expect_close(stat_normalcdf(-1, 1, 0, 1), 0.682689, 1e-3, "normalcdf(-1,1)");
    expect_close(stat_invNorm(0.5, 0, 1), 0, 1e-9, "invNorm(0.5)");

    double data[] = {1, 2, 3, 4, 5};
    stat_1var_t s1 = stat_compute_1var(data, 5);
    expect_true(s1.n == 5, "1var n");
    expect_close(s1.mean, 3.0, 1e-9, "1var mean");
    expect_close(s1.median, 3.0, 1e-9, "1var median");

    double xs[] = {1, 2, 3, 4, 5};
    double ys[] = {2, 4, 5, 4, 5};
    stat_linreg_t lr = stat_compute_linreg(xs, ys, 5);
    expect_true(lr.n == 5, "linreg n");
    expect_true(std::fabs(lr.r) > 0.5, "linreg correlation");

    // Expr / CalcEngine
    char err[64];
    expr_handle_t *e = expr_compile("x^2 - 4", err, sizeof(err));
    expect_true(e != nullptr, "compile x^2-4");
    expect_close(calc_evaluate_at(e, 3, ANGLE_RAD), 5.0, 1e-9, "eval (3)^2-4");
    double root = 0;
    expect_true(calc_find_root(e, -10, 10, ANGLE_RAD, 3, &root), "findRoot");
    expect_close(root, 2.0, 1e-5, "root near 2");
    expect_close(calc_derivative(e, 3, ANGLE_RAD), 6.0, 1e-3, "dy/dx x^2-4 @3");
    expr_handle_t *ex = expr_compile("x", err, sizeof(err));
    expect_true(ex != nullptr, "compile x");
    expect_close(calc_integrate(ex, 0, 1, ANGLE_RAD), 0.5, 1e-3, "integral x 0..1");
    expr_free(ex);
    expr_free(e);

    expr_handle_t *sin_e = expr_compile("sin(x)", err, sizeof(err));
    expect_true(sin_e != nullptr, "compile sin(x)");
    expect_close(calc_evaluate_at(sin_e, 90, ANGLE_DEG), 1.0, 1e-6, "sin(90) deg");
    expect_close(calc_evaluate_at(sin_e, M_PI / 2, ANGLE_RAD), 1.0, 1e-6, "sin(pi/2) rad");

    calc_point_t ext{};
    expect_true(calc_find_extremum(sin_e, 0, 180, ANGLE_DEG, true, 90, &ext), "max sin deg");
    expect_close(ext.x, 90.0, 1.0, "max near 90 deg");

    // GraphEngine
    graph_window_t w;
    graph_window_init(&w, -10, 10, -10, 10, 1, 1);
    float px, py;
    graph_math_to_pixel(&w, 0, 0, 320, 240, &px, &py);
    double bx, by;
    graph_pixel_to_math(&w, px, py, 320, 240, &bx, &by);
    expect_close(bx, 0, 1e-6, "roundtrip x");
    expect_close(by, 0, 1e-6, "roundtrip y");

    graph_sample_t samples[160];
    int n = graph_sample_y(&w, sin_e, ANGLE_RAD, 320, 240, samples, 160);
    expect_true(n == 160, "sample count");
    int valid = 0;
    for (int i = 0; i < n; ++i) if (samples[i].valid) ++valid;
    expect_true(valid > 100, "most sin samples valid");

    // SonificationMath
    expect_close(sonify_map_y_to_freq(-10, -10, 10), 200, 1e-6, "freq ymin");
    expect_close(sonify_map_y_to_freq(10, -10, 10), 1000, 1e-6, "freq ymax");
    expect_close(sonify_map_x_to_pan(0, -10, 10), 0, 1e-9, "pan mid");

    crit_point_t crit = sonify_check_critical(90, sin_e, ANGLE_DEG);
    expect_true(crit.type == CRIT_MAXIMUM, "critical max sin@90 deg");

    expr_handle_t *negx2 = expr_compile("-(x^2)", err, sizeof(err));
    expect_true(negx2 != nullptr, "compile -(x^2)");
    crit = sonify_check_critical(0, negx2, ANGLE_RAD);
    expect_true(crit.type == CRIT_MAXIMUM, "critical max -(x^2)");

    expr_free(sin_e);
    expr_free(negx2);

    // NaN gate style
    expect_true(std::isnan(expr_eval_string("sqrt(x)", -1, ANGLE_RAD)) ||
                !std::isfinite(expr_eval_string("sqrt(x)", -1, ANGLE_RAD)),
                "sqrt(-1) non-finite");

    std::printf("=== %s (%d failures) ===\n", g_fails ? "FAILED" : "PASSED", g_fails);
    return g_fails ? 1 : 0;
}
