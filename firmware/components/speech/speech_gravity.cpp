/*
 * Speech backend: DFRobot Gravity module (DFR0760) over UART.
 * Selected with "idf.py menuconfig" -> Speech output. Default is speech_pico.c.
 */
#include "speech.h"
#include "speech_text.h"
#include "../../boards/board.h"

#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cstring>

static const char *TAG = "speech";
static bool s_muted = false;

/* Poll module status until it reports idle (0x4F), up to ~2 s while it boots. */
static bool wait_for_module(void) {
    const uart_port_t port = (uart_port_t)BOARD_TTS_UART_NUM;
    const uint8_t query[] = {0xFD, 0x00, 0x01, 0x21};
    for (int i = 0; i < 20; ++i) {
        uart_write_bytes(port, (const char *)query, sizeof(query));
        uint8_t reply[16];
        const int n = uart_read_bytes(port, reply, sizeof(reply), pdMS_TO_TICKS(100));
        for (int k = 0; k < n; ++k) {
            if (reply[k] == 0x4F) return true;
        }
    }
    return false;
}

esp_err_t speech_init(void) {
    uart_config_t cfg = {};
    cfg.baud_rate = BOARD_TTS_BAUD;
    cfg.data_bits = UART_DATA_8_BITS;
    cfg.parity = UART_PARITY_DISABLE;
    cfg.stop_bits = UART_STOP_BITS_1;
    cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    cfg.source_clk = UART_SCLK_DEFAULT;
    ESP_ERROR_CHECK(uart_driver_install((uart_port_t)BOARD_TTS_UART_NUM, 1024, 0, 0, nullptr, 0));
    ESP_ERROR_CHECK(uart_param_config((uart_port_t)BOARD_TTS_UART_NUM, &cfg));
    ESP_ERROR_CHECK(uart_set_pin((uart_port_t)BOARD_TTS_UART_NUM, BOARD_TTS_TX_PIN, BOARD_TTS_RX_PIN,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    if (wait_for_module()) {
        ESP_LOGI(TAG, "Gravity TTS ready");
    } else {
        ESP_LOGW(TAG, "No reply from Gravity TTS: check its I2C/UART switch is on UART, "
                      "C/R to GPIO%d, D/T to GPIO%d, VCC and GND",
                 (int)BOARD_TTS_TX_PIN, (int)BOARD_TTS_RX_PIN);
    }
    return ESP_OK;
}

esp_err_t speech_speak(const char *text, bool interrupt) {
    if (s_muted || !text) return ESP_OK;

    char cleaned[256];
    speech_prepare_text(text, cleaned, sizeof(cleaned));

    if (interrupt) {
        // Gravity stop frame (module-specific; harmless if ignored)
        const uint8_t stop[] = {0xFD, 0x00, 0x01, 0x02};
        uart_write_bytes((uart_port_t)BOARD_TTS_UART_NUM, (const char *)stop, sizeof(stop));
    }

    const size_t n = std::strlen(cleaned);
    if (n == 0) return ESP_OK;

    // Gravity UART frame: FD lenH lenL 01 <encoding> <text>; len counts 01 + encoding + text
    uint8_t hdr[5];
    hdr[0] = 0xFD;
    const uint16_t len = (uint16_t)(n + 2);
    hdr[1] = (uint8_t)((len >> 8) & 0xFF);
    hdr[2] = (uint8_t)(len & 0xFF);
    hdr[3] = 0x01; // speak command
    hdr[4] = BOARD_TTS_TEXT_ENCODING;
    uart_write_bytes((uart_port_t)BOARD_TTS_UART_NUM, (const char *)hdr, sizeof(hdr));
    uart_write_bytes((uart_port_t)BOARD_TTS_UART_NUM, cleaned, n);
    ESP_LOGI(TAG, "speak: %s", cleaned);
    return ESP_OK;
}

void speech_set_muted(bool muted) {
    s_muted = muted;
}

bool speech_wait(uint32_t timeout_ms) {
    const uart_port_t port = (uart_port_t)BOARD_TTS_UART_NUM;
    const uint8_t query[] = {0xFD, 0x00, 0x01, 0x21};
    vTaskDelay(pdMS_TO_TICKS(100));
    for (uint32_t waited = 100; waited < timeout_ms; waited += 50) {
        uart_flush_input(port);
        uart_write_bytes(port, (const char *)query, sizeof(query));
        uint8_t reply = 0;
        if (uart_read_bytes(port, &reply, 1, pdMS_TO_TICKS(50)) == 1 && reply == 0x4F) return true;
    }
    return false;
}
