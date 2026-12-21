#include "sensors.h"
#include "app_config.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "sensors";
static portMUX_TYPE s_dht_mux = portMUX_INITIALIZER_UNLOCKED;

void sensors_init(void)
{
    /* DHT11 data: open-drain so the sensor and ESP32 can share the one wire.
       The module has its own pull-up; the internal one is an extra backup. */
    gpio_config_t dht_cfg = {
        .pin_bit_mask = 1ULL << PIN_DHT11,
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&dht_cfg));
    gpio_set_level(PIN_DHT11, 1);   // idle high

    /* PIR output: plain input, pull-down keeps it LOW if the wire falls off. */
    gpio_config_t pir_cfg = {
        .pin_bit_mask = 1ULL << PIN_PIR,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&pir_cfg));

    /* LDR module digital output: plain input (module drives the level). */
    gpio_config_t ldr_cfg = {
        .pin_bit_mask = 1ULL << PIN_LDR_DO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&ldr_cfg));

    ESP_LOGI(TAG, "GPIO ready: DHT11=%d PIR=%d LDR=%d", PIN_DHT11, PIN_PIR, PIN_LDR_DO);
}

/* Wait until the DHT11 pin reaches 'level'. Returns microseconds waited,
   or -1 on timeout. */
static int wait_for_level(int level, int timeout_us)
{
    int64_t start = esp_timer_get_time();
    while (gpio_get_level(PIN_DHT11) != level) {
        if ((esp_timer_get_time() - start) > timeout_us) {
            return -1;
        }
    }
    return (int)(esp_timer_get_time() - start);
}

esp_err_t dht11_read(float *temperature_c, float *humidity_pct)
{
    uint8_t data[5] = {0};
    esp_err_t result = ESP_OK;

    /* Start signal: host pulls the line LOW for >= 18 ms, then releases it. */
    gpio_set_level(PIN_DHT11, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_DHT11, 1);

    /* The sensor's answer is timing-critical (microseconds), so we briefly
       stop interrupts on this core (about 4-5 ms). */
    portENTER_CRITICAL(&s_dht_mux);
    do {
        /* Sensor response: LOW ~80 us, HIGH ~80 us */
        if (wait_for_level(0, 100) < 0) { result = ESP_ERR_TIMEOUT; break; }
        if (wait_for_level(1, 120) < 0) { result = ESP_ERR_TIMEOUT; break; }
        if (wait_for_level(0, 120) < 0) { result = ESP_ERR_TIMEOUT; break; }

        /* 40 data bits. Each bit = LOW ~50 us, then HIGH:
           ~27 us means 0, ~70 us means 1. */
        for (int i = 0; i < 40; i++) {
            if (wait_for_level(1, 100) < 0) { result = ESP_ERR_TIMEOUT; break; }
            int high_us = wait_for_level(0, 120);
            if (high_us < 0) { result = ESP_ERR_TIMEOUT; break; }
            data[i / 8] <<= 1;
            if (high_us > 40) {
                data[i / 8] |= 1;
            }
        }
    } while (0);
    portEXIT_CRITICAL(&s_dht_mux);

    if (result != ESP_OK) {
        return result;
    }

    /* Validation 1: checksum */
    if (((data[0] + data[1] + data[2] + data[3]) & 0xFF) != data[4]) {
        return ESP_ERR_INVALID_CRC;
    }

    float humidity = data[0] + data[1] * 0.1f;
    float temperature = data[2] + (data[3] & 0x7F) * 0.1f;
    if (data[3] & 0x80) {
        temperature = -temperature;
    }

    /* Validation 2: plausible range (DHT11 works 0-50 C, 20-90 %RH).
       A read of all zeros has a valid checksum but is not a real reading. */
    if (humidity < 1.0f || humidity > 100.0f || temperature < -20.0f || temperature > 60.0f) {
        return ESP_ERR_INVALID_RESPONSE;
    }

    *humidity_pct = humidity;
    *temperature_c = temperature;
    return ESP_OK;
}

bool pir_motion_detected(void)
{
    return gpio_get_level(PIN_PIR) != 0;
}

bool ldr_is_dark(void)
{
    return gpio_get_level(PIN_LDR_DO) == LDR_DARK_LEVEL;
}