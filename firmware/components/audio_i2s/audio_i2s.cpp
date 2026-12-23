#include "audio_i2s.h"
#include "../../boards/board.h"

#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

#include <cmath>

static const char *TAG = "audio_i2s";

static constexpr int kBlock = 128;            /* 8 ms at 16 kHz */
static constexpr float kToneGain = 0.3f;
static constexpr float kDuckedToneGain = 0.06f; /* tone level under speech */
static constexpr float kClickGain = 0.25f;
static constexpr int kClickSamples = BOARD_I2S_SAMPLE_RATE / 40; /* 25 ms */
static constexpr int kMaxVolume = 10;

static i2s_chan_handle_t s_tx = nullptr;
static StreamBufferHandle_t s_speech = nullptr;
static volatile bool s_tone_on = false;
static volatile bool s_tone_valid = false;
static volatile bool s_muted = false;
static volatile bool s_flush = false;
static volatile bool s_speech_active = false;
static volatile float s_freq = 440.0f;
static volatile int s_volume = 6;
static volatile int s_click_left = 0;

static constexpr int kLutSize = 256;
static int16_t s_sine[kLutSize];

static void build_lut(void) {
    for (int i = 0; i < kLutSize; ++i) {
        s_sine[i] = (int16_t)(32767.0 * sin(2.0 * M_PI * i / kLutSize));
    }
}

static inline int16_t osc(uint32_t *phase, float freq) {
    const int16_t v = s_sine[(*phase >> 16) & (kLutSize - 1)];
    *phase += (uint32_t)(freq / BOARD_I2S_SAMPLE_RATE * (float)(1u << 24));
    return v;
}

static void audio_task(void *arg) {
    (void)arg;
    static int16_t speech[kBlock];
    static int16_t out[kBlock];
    uint32_t tone_phase = 0, click_phase = 0;
    float gain = 0.0f;

    while (true) {
        if (s_flush) {
            while (xStreamBufferReceive(s_speech, speech, sizeof(speech), 0) > 0) {}
            s_flush = false;
        }
        const size_t got = xStreamBufferReceive(s_speech, speech, sizeof(speech), 0) / sizeof(int16_t);
        s_speech_active = got > 0;

        const bool audible = s_tone_on && s_tone_valid && !s_muted;
        const float target = !audible ? 0.0f : (got > 0 ? kDuckedToneGain : kToneGain);
        const float freq = s_freq;
        const float volume = (float)(s_volume * s_volume) / (kMaxVolume * kMaxVolume);

        for (int i = 0; i < kBlock; ++i) {
            gain += (target - gain) * 0.01f; /* ~6 ms fade avoids pops */
            float mix = osc(&tone_phase, freq) * gain;
            if (i < (int)got) mix += speech[i];
            if (s_click_left > 0) {
                mix += osc(&click_phase, 1800.0f) * kClickGain;
                s_click_left = s_click_left - 1;
            }
            mix *= volume;
            if (mix > 32767.0f) mix = 32767.0f;
            if (mix < -32768.0f) mix = -32768.0f;
            out[i] = (int16_t)mix;
        }
        size_t written = 0;
        i2s_channel_write(s_tx, out, sizeof(out), &written, portMAX_DELAY);
    }
}

esp_err_t audio_init(void) {
    build_lut();
    s_speech = xStreamBufferCreate(8192, 1);
    if (!s_speech) return ESP_ERR_NO_MEM;

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    chan_cfg.auto_clear = true;   // silence rather than a repeated buffer if we ever fall behind
    chan_cfg.dma_desc_num = 4;    // short queue: interrupted speech stops within ~32 ms
    chan_cfg.dma_frame_num = kBlock;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan_cfg, &s_tx, nullptr), TAG, "channel");

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(BOARD_I2S_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = BOARD_I2S_BCLK,
            .ws = BOARD_I2S_LRCLK,
            .dout = BOARD_I2S_DOUT,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {false, false, false},
        },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_tx, &std_cfg), TAG, "std mode");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_tx), TAG, "enable");
    if (xTaskCreatePinnedToCore(audio_task, "audio", 4096, nullptr, 7, nullptr, 0) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "MAX98357A I2S ready @ %d Hz", BOARD_I2S_SAMPLE_RATE);
    return ESP_OK;
}

void audio_start(void) { s_tone_on = true; }
void audio_stop(void) { s_tone_on = false; }
void audio_set_muted(bool muted) { s_muted = muted; }

int audio_change_volume(int delta) {
    int v = s_volume + delta;
    if (v < 0) v = 0;
    if (v > kMaxVolume) v = kMaxVolume;
    s_volume = v;
    return v;
}

void audio_update_tone(float freq_hz, float pan, bool is_negative) {
    (void)pan;
    (void)is_negative;
    const bool valid = std::isfinite(freq_hz) && freq_hz >= 20.0f && freq_hz <= 4000.0f;
    if (valid) s_freq = freq_hz;
    s_tone_valid = valid;
}

void audio_play_click(void) {
    if (!s_muted) s_click_left = kClickSamples;
}

void audio_write_speech(const int16_t *samples, size_t count) {
    xStreamBufferSend(s_speech, samples, count * sizeof(int16_t), portMAX_DELAY);
}

void audio_flush_speech(void) { s_flush = true; }

bool audio_speech_playing(void) {
    return s_speech_active || xStreamBufferBytesAvailable(s_speech) > 0;
}
