/*
 * Calculator behaviour on a 19-key USB number pad. Every press is spoken.
 * Key commands are listed in firmware/README.md; keep the two in step.
 */
#include "ui.h"

#include "audio_i2s.h"
#include "calc_engine.h"
#include "display.h"
#include "equation_editor.h"
#include "expr_adapter.h"
#include "graph_engine.h"
#include "keypad.h"
#include "sonification_math.h"
#include "speech.h"
#include "../../boards/board.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cmath>
#include <cstdio>
#include <cstring>

static const char *TAG = "ui";

static ui_mode_t s_mode = UI_MODE_GRAPH;
static bool s_second = false;
static bool s_muted = false;
static angle_mode_t s_angle = ANGLE_RAD;

static graph_window_t s_win;
static char s_expr[BOARD_EXPR_MAX_LEN] = "sin(x)";
static expr_handle_t *s_compiled = nullptr;
static graph_sample_t s_samples[BOARD_CURVE_SAMPLES];
static double s_cursor_x = 0.0;
static double s_cursor_y = 0.0;
static bool s_cursor_ok = false;

ui_mode_t ui_get_mode(void) { return s_mode; }

static void say(const char *text) { speech_speak(text, true); }

static void redraw(void) {
    display_draw_graph(&s_win, s_compiled ? s_samples : nullptr, s_compiled ? BOARD_CURVE_SAMPLES : 0,
                       s_cursor_x, s_cursor_y, s_cursor_ok);
}

static void update_cursor(void) {
    s_cursor_y = s_compiled ? calc_evaluate_at(s_compiled, s_cursor_x, s_angle) : NAN;
    s_cursor_ok = std::isfinite(s_cursor_y);
}

static void resample_and_draw(void) {
    if (s_compiled) {
        graph_sample_y(&s_win, s_compiled, s_angle, BOARD_LCD_WIDTH, BOARD_LCD_HEIGHT,
                       s_samples, BOARD_CURVE_SAMPLES);
    }
    update_cursor();
    redraw();
}

/* Compile the typed equation. On error the previous graph stays. */
static bool compile_equation(void) {
    char full[BOARD_EXPR_MAX_LEN * 2];
    char err[64];
    if (!eq_finalize(s_expr, full, sizeof(full))) return false;
    expr_handle_t *compiled = expr_compile(full, err, sizeof(err));
    if (!compiled) return false;
    expr_free(s_compiled);
    s_compiled = compiled;
    resample_and_draw();
    return true;
}

static void update_trace_audio(void) {
    if (!s_cursor_ok) {
        audio_update_tone(NAN, 0, false);
        return;
    }
    const float freq = (float)sonify_map_y_to_freq(s_cursor_y, s_win.y_min, s_win.y_max);
    const float pan = (float)sonify_map_x_to_pan(s_cursor_x, s_win.x_min, s_win.x_max);
    audio_update_tone(freq, pan, s_cursor_y < 0.0);
}

/* Two decimals without trailing zeros, so 3.50 is spoken "3.5" and -0.00 is "0". */
static void format_number(double v, char *out, size_t cap) {
    if (std::fabs(v) < 0.005) v = 0.0;
    std::snprintf(out, cap, "%.2f", v);
    char *end = out + std::strlen(out) - 1;
    while (*end == '0') *end-- = '\0';
    if (*end == '.') *end = '\0';
}

static void announce_cursor(void) {
    char x[32], y[340], msg[400];
    format_number(s_cursor_x, x, sizeof(x));
    if (s_cursor_ok) {
        format_number(s_cursor_y, y, sizeof(y));
        std::snprintf(msg, sizeof(msg), "X equals %s, Y equals %s", x, y);
    } else {
        std::snprintf(msg, sizeof(msg), "X equals %s, Y undefined", x);
    }
    say(msg);
}

static void announce_equation(void) {
    char msg[BOARD_EXPR_MAX_LEN + 32];
    if (s_expr[0]) std::snprintf(msg, sizeof(msg), "Y 1 equals %s", s_expr);
    else std::snprintf(msg, sizeof(msg), "Y 1 is empty");
    say(msg);
}

static void set_mode(ui_mode_t mode) {
    s_mode = mode;
    if (mode == UI_MODE_TRACE) {
        update_trace_audio();
        audio_start();
    } else {
        audio_stop();
    }
}

static void enter_equation_mode(void) {
    set_mode(UI_MODE_EQUATION);
    char msg[BOARD_EXPR_MAX_LEN + 32];
    std::snprintf(msg, sizeof(msg), "Equation entry. %s", s_expr[0] ? s_expr : "Empty");
    say(msg);
}

/* Sweep the graph left to right as sound. Any key stops it. */
static void hear_graph(void) {
    if (!s_compiled) return;
    const double old_x = s_cursor_x;
    say("Hearing graph");
    speech_wait(4000);

    s_cursor_x = s_win.x_min;
    update_cursor();
    update_trace_audio();
    audio_start();
    const int64_t kSweepUs = 2500000;
    const int64_t start = esp_timer_get_time();
    bool stopped = false;
    key_code_t key;
    for (int64_t t = 0; t < kSweepUs && !stopped; t = esp_timer_get_time() - start) {
        s_cursor_x = s_win.x_min + (s_win.x_max - s_win.x_min) * (double)t / (double)kSweepUs;
        update_cursor();
        update_trace_audio();
        redraw();
        vTaskDelay(pdMS_TO_TICKS(10));
        stopped = keypad_poll(&key);
    }
    s_cursor_x = old_x;
    update_cursor();
    redraw();
    set_mode(s_mode);
    say(stopped ? "Stopped" : "End of graph");
}

static void insert_token(const char *token, const char *spoken) {
    if (eq_append(s_expr, sizeof(s_expr), token)) say(spoken);
    else say("Equation is full");
}

static void move_cursor(double x) {
    if (x < s_win.x_min) x = s_win.x_min;
    if (x > s_win.x_max) x = s_win.x_max;
    s_cursor_x = x;
    update_cursor();
    if (s_compiled && sonify_check_critical(s_cursor_x, s_compiled, s_angle).type != CRIT_NONE) {
        audio_play_click();
    }
    redraw();
    if (s_mode == UI_MODE_TRACE) update_trace_audio();
    announce_cursor();
}

/* scale < 1 zooms in, > 1 zooms out, centred on the current view. */
static void zoom(double scale, const char *spoken) {
    const double cx = (s_win.x_min + s_win.x_max) / 2, hx = (s_win.x_max - s_win.x_min) / 2 * scale;
    const double cy = (s_win.y_min + s_win.y_max) / 2, hy = (s_win.y_max - s_win.y_min) / 2 * scale;
    if (hx < 0.01 || hx > 1e6) { say("Zoom limit"); return; }
    graph_window_init(&s_win, cx - hx, cx + hx, cy - hy, cy + hy, hx / 10, hy / 10);
    if (s_cursor_x < s_win.x_min) s_cursor_x = s_win.x_min;
    if (s_cursor_x > s_win.x_max) s_cursor_x = s_win.x_max;
    resample_and_draw();
    if (s_mode == UI_MODE_TRACE) update_trace_audio();
    char lo[32], hi[32], msg[128];
    format_number(s_win.x_min, lo, sizeof(lo));
    format_number(s_win.x_max, hi, sizeof(hi));
    std::snprintf(msg, sizeof(msg), "%s. X from %s to %s", spoken, lo, hi);
    say(msg);
}

static void change_volume(int delta) {
    char msg[32];
    std::snprintf(msg, sizeof(msg), "Volume %d", audio_change_volume(delta));
    say(msg);
}

/* Commands that work everywhere: 2nd, then the key. False if not one of them. */
static bool on_second_command(key_code_t key) {
    switch (key) {
        case KEY_1:
            set_mode(UI_MODE_TRACE);
            announce_cursor();
            return true;
        case KEY_2: hear_graph(); return true;
        case KEY_3:
            s_muted = !s_muted;
            audio_set_muted(s_muted);
            speech_set_muted(false); /* so the change itself is always spoken */
            say(s_muted ? "Muted" : "Sound on");
            speech_set_muted(s_muted);
            return true;
        case KEY_0:
            s_angle = (s_angle == ANGLE_RAD) ? ANGLE_DEG : ANGLE_RAD;
            resample_and_draw();
            if (s_mode == UI_MODE_TRACE) update_trace_audio();
            say(s_angle == ANGLE_DEG ? "Degrees" : "Radians");
            return true;
        case KEY_DOT:
            if (s_mode == UI_MODE_EQUATION) announce_equation();
            else announce_cursor();
            return true;
        case KEY_PLUS: change_volume(1); return true;
        case KEY_MINUS: change_volume(-1); return true;
        case KEY_ENTER:
            if (s_mode == UI_MODE_GRAPH) { enter_equation_mode(); return true; }
            set_mode((ui_mode_t)((s_mode + 1) % UI_MODE_COUNT));
            say(s_mode == UI_MODE_TRACE ? "Trace" : "Graph");
            return true;
        default: return false;
    }
}

static void on_equation_key(key_code_t key, bool second) {
    static const char *const kDigits[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
    if (second) {
        switch (key) {
            case KEY_4: insert_token("(", "open paren"); return;
            case KEY_5: insert_token("x", "x"); return;
            case KEY_6: insert_token(")", "close paren"); return;
            case KEY_7: insert_token("sin(", "sine, open paren"); return;
            case KEY_8: insert_token("cos(", "cosine, open paren"); return;
            case KEY_9: insert_token("tan(", "tangent, open paren"); return;
            case KEY_MULTIPLY: insert_token("^", "to the power of"); return;
            case KEY_DIVIDE: insert_token("sqrt(", "square root, open paren"); return;
            case KEY_00: insert_token("pi", "pi"); return;
            case KEY_BACKSPACE: s_expr[0] = '\0'; say("Cleared"); return;
            default: return;
        }
    }
    if (key >= KEY_0 && key <= KEY_9) {
        insert_token(kDigits[key - KEY_0], kDigits[key - KEY_0]);
        return;
    }
    switch (key) {
        case KEY_00: insert_token("x", "x"); return;
        case KEY_DOT: insert_token(".", "point"); return;
        case KEY_PLUS: insert_token("+", "plus"); return;
        case KEY_MINUS: insert_token("-", "minus"); return;
        case KEY_MULTIPLY: insert_token("*", "times"); return;
        case KEY_DIVIDE: insert_token("/", "divided by"); return;
        case KEY_BACKSPACE: {
            char removed[8], msg[24];
            if (!eq_backspace(s_expr, removed, sizeof(removed))) { say("Empty"); return; }
            std::snprintf(msg, sizeof(msg), "Deleted %s", std::strcmp(removed, "-") == 0 ? "minus" : removed);
            say(msg);
            return;
        }
        case KEY_ENTER:
            if (!s_expr[0]) { say("Equation is empty"); return; }
            if (!compile_equation()) { say("There is a mistake in the equation. Still editing."); return; }
            set_mode(UI_MODE_GRAPH);
            announce_equation();
            return;
        default: return;
    }
}

static void on_graph_key(key_code_t key, bool second) {
    if (second) { say("Only in equation entry"); return; }
    const double step = (s_win.x_max - s_win.x_min) / 40.0;
    switch (key) {
        case KEY_4: move_cursor(s_cursor_x - step); return;
        case KEY_6: move_cursor(s_cursor_x + step); return;
        case KEY_7: move_cursor(s_win.x_min); return;
        case KEY_1: move_cursor(s_win.x_max); return;
        case KEY_5: announce_cursor(); return;
        case KEY_PLUS: zoom(0.5, "Zoom in"); return;
        case KEY_MINUS: zoom(2.0, "Zoom out"); return;
        case KEY_ENTER: enter_equation_mode(); return;
        case KEY_BACKSPACE:
            graph_window_init(&s_win, -10, 10, -10, 10, 1, 1);
            s_cursor_x = 0;
            resample_and_draw();
            if (s_mode == UI_MODE_TRACE) update_trace_audio();
            say("Standard window");
            return;
        default: say("Not used here"); return;
    }
}

static void on_key(key_code_t key) {
    if (key == KEY_CONNECTED) { say("Number pad connected"); return; }
    if (key == KEY_DISCONNECTED) { s_second = false; say("Number pad disconnected"); return; }
    if (key == KEY_2ND) {
        s_second = !s_second;
        say(s_second ? "Second" : "Second off");
        return;
    }
    const bool second = s_second;
    s_second = false; /* applies to one key only */
    if (second && on_second_command(key)) return;
    if (s_mode == UI_MODE_EQUATION) on_equation_key(key, second);
    else on_graph_key(key, second);
}

esp_err_t ui_init(void) {
    graph_window_init(&s_win, -10, 10, -10, 10, 1, 1);
    compile_equation();
    say("Vision audio graphs ready.");
    ESP_LOGI(TAG, "UI ready expr=%s", s_expr);
    return ESP_OK;
}

void ui_task(void *arg) {
    (void)arg;
    while (true) {
        key_code_t key;
        while (keypad_poll(&key)) on_key(key);
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
