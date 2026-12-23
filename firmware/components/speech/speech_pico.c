/*
 * Speech backend: PicoTTS running on the ESP32-S3, played through audio_i2s.
 * Plain C because the PicoTTS headers use "this" as a parameter name.
 * Voice data (~1.4 MB) stays in flash; the engine needs ~1.1 MB of PSRAM.
 */
#include "speech.h"
#include "speech_text.h"
#include "audio_i2s.h"
#include "../../boards/board.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <assert.h>
#include <string.h>

#include "picoapi.h"
#include "picoapid.h"
#include "esp_picorsrc.h"

static_assert(BOARD_I2S_SAMPLE_RATE == 16000, "PicoTTS produces 16 kHz audio");

extern const char ta_start[] asm("_binary_picotts_ta_bin_start");
extern const char sg_start[] asm("_binary_picotts_sg_bin_start");

static const char *TAG = "speech";
#define ENGINE_MEM 1100000

static pico_System s_sys = NULL;
static pico_Engine s_engine = NULL;
static TaskHandle_t s_task = NULL;
static SemaphoreHandle_t s_lock = NULL;
static char s_pending[512];           /* guarded by s_lock */
static volatile bool s_abort = false; /* stop the current utterance */
static volatile bool s_busy = false;
static bool s_muted = false;

static bool ok(pico_Status status, const char *what) {
    if (status == PICO_OK) return true;
    pico_Retstring msg = {0};
    pico_getSystemStatusMessage(s_sys, status, msg);
    ESP_LOGE(TAG, "%s: %s", what, (const char *)msg);
    return false;
}

static bool add_resource(const void *data, const pico_Char *voice) {
    pico_Resource res = NULL;
    pico_Retstring name = {0};
    return ok(esp_pico_loadResource(s_sys, data, &res), "load voice data")
        && ok(pico_getResourceName(s_sys, res, name), "voice data name")
        && ok(pico_addResourceToVoiceDefinition(s_sys, voice, (const pico_Char *)name), "add voice data");
}

static bool start_engine(void) {
    void *mem = heap_caps_malloc(ENGINE_MEM, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!mem) {
        ESP_LOGE(TAG, "No speech: this needs PSRAM. Check the board has it and that "
                      "sdkconfig matches its type (octal or quad), see README");
        return false;
    }
    const pico_Char *voice = (const pico_Char *)"voice";
    return ok(pico_initialize(mem, ENGINE_MEM, &s_sys), "init")
        && ok(pico_createVoiceDefinition(s_sys, voice), "create voice")
        && add_resource(ta_start, voice)
        && add_resource(sg_start, voice)
        && ok(pico_newEngine(s_sys, voice, &s_engine), "engine");
}

/* Synthesize one text, ending early if s_abort is set. False on engine error. */
static bool say(const char *text) {
    int left = (int)strlen(text) + 1; /* the final NUL tells the engine to speak */
    while (left > 0) {
        pico_Int16 used = 0;
        if (pico_putTextUtf8(s_engine, (const pico_Char *)text, (pico_Int16)left, &used) != PICO_OK) return false;
        text += used;
        left -= used;

        pico_Status status;
        do {
            int16_t pcm[128];
            pico_Int16 bytes = 0, type = 0;
            status = pico_getData(s_engine, pcm, sizeof(pcm), &bytes, &type);
            if (s_abort) return true;
            if (bytes > 0) audio_write_speech(pcm, bytes / sizeof(int16_t));
        } while (status == PICO_STEP_BUSY);
        if (status != PICO_STEP_IDLE) return false;
    }
    return true;
}

static void speech_task(void *arg) {
    (void)arg;
    static char text[sizeof(s_pending)];
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        while (true) {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            strcpy(text, s_pending);
            s_pending[0] = '\0';
            s_abort = false;
            s_busy = text[0] != '\0';
            xSemaphoreGive(s_lock);
            if (!text[0]) break;

            const bool good = say(text);
            if (!good) ESP_LOGE(TAG, "speech engine error, resetting");
            if (!good || s_abort) {
                audio_flush_speech();
                pico_resetEngine(s_engine, good ? PICO_RESET_SOFT : PICO_RESET_FULL);
            }
        }
    }
}

esp_err_t speech_init(void) {
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;
    /* Without speech the graph and tones still work, so do not stop the boot. */
    if (!start_engine()) return ESP_OK;
    if (xTaskCreatePinnedToCore(speech_task, "speech", 8192, NULL, 3, &s_task, 1) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "built-in voice ready");
    return ESP_OK;
}

esp_err_t speech_speak(const char *text, bool interrupt) {
    if (s_muted || !text || !s_task) return ESP_OK;
    char words[256];
    speech_prepare_text(text, words, sizeof(words));
    if (!words[0]) return ESP_OK;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (interrupt) {
        s_pending[0] = '\0';
        s_abort = true;
        audio_flush_speech();
    } else if (s_pending[0]) {
        strlcat(s_pending, ". ", sizeof(s_pending));
    }
    strlcat(s_pending, words, sizeof(s_pending));
    s_busy = true;
    xSemaphoreGive(s_lock);
    xTaskNotifyGive(s_task);
    ESP_LOGI(TAG, "speak: %s", words);
    return ESP_OK;
}

void speech_set_muted(bool muted) { s_muted = muted; }

bool speech_wait(uint32_t timeout_ms) {
    const int64_t end = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    while (s_busy || audio_speech_playing()) {
        if (esp_timer_get_time() > end) return false;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return true;
}
