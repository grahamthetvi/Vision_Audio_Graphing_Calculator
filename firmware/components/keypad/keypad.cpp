/*
 * USB number pad on the ESP32-S3 native USB pins (GPIO19 D-, GPIO20 D+).
 * USB callbacks only queue data; decoding happens in keypad_poll().
 */
#include "keypad.h"

#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "usb/hid_host.h"
#include "usb/usb_host.h"

#include <cstring>

static const char *TAG = "keypad";

typedef struct {
    key_code_t link; /* KEY_CONNECTED, KEY_DISCONNECTED, or KEY_NONE for a report */
    uint32_t ms;
    uint8_t report[8];
} raw_event_t;

static QueueHandle_t s_raw = nullptr;
static QueueHandle_t s_new_devices = nullptr;
static numpad_decoder_t s_decoder;

static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static void queue_link_event(key_code_t link) {
    raw_event_t ev = {};
    ev.link = link;
    ev.ms = now_ms();
    xQueueSend(s_raw, &ev, 0);
}

static void on_interface_event(hid_host_device_handle_t dev, const hid_host_interface_event_t event, void *arg) {
    (void)arg;
    if (event == HID_HOST_INTERFACE_EVENT_INPUT_REPORT) {
        raw_event_t ev = {};
        ev.ms = now_ms();
        size_t len = 0;
        if (hid_host_device_get_raw_input_report_data(dev, ev.report, sizeof(ev.report), &len) == ESP_OK
            && len == sizeof(ev.report)) {
            xQueueSend(s_raw, &ev, 0);
        }
    } else if (event == HID_HOST_INTERFACE_EVENT_DISCONNECTED) {
        hid_host_device_close(dev);
        queue_link_event(KEY_DISCONNECTED);
    }
}

static void on_driver_event(hid_host_device_handle_t dev, const hid_host_driver_event_t event, void *arg) {
    (void)arg;
    if (event == HID_HOST_DRIVER_EVENT_CONNECTED) xQueueSend(s_new_devices, &dev, 0);
}

static esp_err_t open_keyboard(hid_host_device_handle_t dev) {
    hid_host_dev_params_t params;
    ESP_RETURN_ON_ERROR(hid_host_device_get_params(dev, &params), TAG, "params");
    if (params.sub_class != HID_SUBCLASS_BOOT_INTERFACE || params.proto != HID_PROTOCOL_KEYBOARD) {
        return ESP_OK; /* e.g. a media-key interface on the same pad */
    }
    hid_host_device_config_t cfg = {};
    cfg.callback = on_interface_event;
    ESP_RETURN_ON_ERROR(hid_host_device_open(dev, &cfg), TAG, "open");
    ESP_RETURN_ON_ERROR(hid_class_request_set_protocol(dev, HID_REPORT_PROTOCOL_BOOT), TAG, "boot protocol");
    /* The next two are optional features; some pads refuse them and still work. */
    hid_class_request_set_idle(dev, 0, 0);
    /* Keep the Num Lock light on: with it off, some pads wrap every digit in Num Lock presses. */
    uint8_t num_lock_on = 0x01;
    hid_class_request_set_report(dev, HID_REPORT_TYPE_OUTPUT, 0, &num_lock_on, 1);
    ESP_RETURN_ON_ERROR(hid_host_device_start(dev), TAG, "start");
    ESP_LOGI(TAG, "number pad connected");
    queue_link_event(KEY_CONNECTED);
    return ESP_OK;
}

static void usb_events_task(void *arg) {
    (void)arg;
    while (true) {
        uint32_t flags;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
    }
}

static void open_devices_task(void *arg) {
    (void)arg;
    hid_host_device_handle_t dev;
    while (true) {
        if (xQueueReceive(s_new_devices, &dev, portMAX_DELAY) && open_keyboard(dev) != ESP_OK) {
            ESP_LOGW(TAG, "could not start this USB device");
        }
    }
}

esp_err_t keypad_init(void) {
    numpad_reset(&s_decoder);
    s_raw = xQueueCreate(32, sizeof(raw_event_t));
    s_new_devices = xQueueCreate(4, sizeof(hid_host_device_handle_t));
    if (!s_raw || !s_new_devices) return ESP_ERR_NO_MEM;

    usb_host_config_t host_cfg = {};
    host_cfg.intr_flags = ESP_INTR_FLAG_LEVEL1;
    ESP_RETURN_ON_ERROR(usb_host_install(&host_cfg), TAG, "usb host");
    xTaskCreatePinnedToCore(usb_events_task, "usb_events", 4096, nullptr, 6, nullptr, 0);

    hid_host_driver_config_t hid_cfg = {};
    hid_cfg.create_background_task = true;
    hid_cfg.task_priority = 6;
    hid_cfg.stack_size = 4096;
    hid_cfg.core_id = 0;
    hid_cfg.callback = on_driver_event;
    ESP_RETURN_ON_ERROR(hid_host_install(&hid_cfg), TAG, "hid host");
    xTaskCreatePinnedToCore(open_devices_task, "usb_open", 4096, nullptr, 5, nullptr, 0);
    ESP_LOGI(TAG, "waiting for USB number pad");
    return ESP_OK;
}

bool keypad_poll(key_code_t *out) {
    if (!out) return false;
    /* Drain queued reports before letting time release a lone 0, so a busy UI never splits "00". */
    uint32_t t = now_ms();
    raw_event_t ev;
    while (s_decoder.count == 0 && xQueueReceive(s_raw, &ev, 0)) {
        t = ev.ms;
        if (ev.link != KEY_NONE) {
            numpad_reset(&s_decoder);
            *out = ev.link;
            return true;
        }
        ESP_LOGD(TAG, "report %02x %02x %02x %02x", ev.report[0], ev.report[2], ev.report[3], ev.report[4]);
        numpad_feed(&s_decoder, ev.report, sizeof(ev.report), ev.ms);
    }
    if (s_decoder.count == 0) t = now_ms();
    *out = numpad_next(&s_decoder, t);
    return *out != KEY_NONE;
}
