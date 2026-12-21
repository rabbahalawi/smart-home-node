#include <stdint.h>
#include <sys/time.h>
#include <string.h>
#include "app_config.h"
#include "door_control.h"
#include "influx_client.h"
#include "mqtt_service.h"
#include "sensors.h"
#include "wifi_manager.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "main";

static QueueHandle_t s_record_queue;
static char s_batch[UPLOAD_BUFFER_SIZE];            // lines waiting to be uploaded
static volatile uint32_t s_dropped_records = 0;     // lost because queue/buffer was full
static volatile uint32_t s_invalid_dht_reads = 0;   // DHT11 reads rejected

/* ---------------------------------------------------------------------------
   sensor_task: runs every 1 s (vTaskDelayUntil = fixed period, no drift).
   Pinned to core 1 so the short DHT11 timing window never disturbs the Wi-Fi
   stack, which normally runs on core 0.
   --------------------------------------------------------------------------- */
static void sensor_task(void *arg)
{
    TickType_t last_wake = xTaskGetTickCount();
    int64_t last_dht_us = -(int64_t)DHT11_MIN_INTERVAL_MS * 1000;   // read at once

    for (;;) {
        sensor_record_t rec;
        memset(&rec, 0, sizeof(rec));

        rec.motion = pir_motion_detected();
        rec.dark = ldr_is_dark();

        int64_t now_us = esp_timer_get_time();
        if ((now_us - last_dht_us) >= (int64_t)DHT11_MIN_INTERVAL_MS * 1000) {
            last_dht_us = now_us;
            float t = 0, h = 0;
            esp_err_t err = dht11_read(&t, &h);
            if (err == ESP_OK) {
                rec.dht_valid = true;
                rec.temperature_c = t;
                rec.humidity_pct = h;
            } else {
                s_invalid_dht_reads++;
                ESP_LOGW(TAG, "DHT11 read rejected (%s) - total rejected: %u",
                         esp_err_to_name(err), (unsigned)s_invalid_dht_reads);
            }
        }

        rec.rssi_valid = wifi_manager_get_rssi(&rec.rssi_dbm);

        struct timeval tv;
        gettimeofday(&tv, NULL);
        rec.timestamp_ms = (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;

        if (rec.dht_valid) {
            ESP_LOGI(TAG, "T=%.1f C  H=%.1f %%  motion=%d  dark=%d",
                     rec.temperature_c, rec.humidity_pct, rec.motion, rec.dark);
        } else {
            ESP_LOGI(TAG, "T/H: no valid read this cycle  motion=%d  dark=%d",
                     rec.motion, rec.dark);
        }

        if (!time_is_synced()) {
            ESP_LOGW(TAG, "Waiting for time sync - record not queued");
        } else if (xQueueSend(s_record_queue, &rec, 0) != pdTRUE) {
            s_dropped_records++;
            ESP_LOGW(TAG, "Queue full - record dropped (total dropped: %u)",
                     (unsigned)s_dropped_records);
        }

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(SENSOR_PERIOD_MS));
    }
}

/* ---------------------------------------------------------------------------
   upload_task: takes records from the queue, groups them into batches and
   POSTs them to InfluxDB. If Wi-Fi or the server is down it keeps the data
   (up to the buffer size) and retries; it never blocks the sensor task.
   --------------------------------------------------------------------------- */
static void upload_task(void *arg)
{
    size_t batch_len = 0;
    int batch_count = 0;
    int64_t batch_start_us = 0;
    int64_t next_attempt_us = 0;

    for (;;) {
        sensor_record_t rec;
        if (xQueueReceive(s_record_queue, &rec, pdMS_TO_TICKS(1000)) == pdTRUE) {
            char line[256];
            size_t n = influx_format_record(line, sizeof(line), &rec);
            if (n > 0) {
                if (batch_len + n >= sizeof(s_batch)) {
                    /* Buffer full (offline for too long): discard the oldest batch. */
                    s_dropped_records += batch_count;
                    ESP_LOGW(TAG, "Upload buffer full - dropped %d old records", batch_count);
                    batch_len = 0;
                    batch_count = 0;
                }
                if (batch_count == 0) {
                    batch_start_us = esp_timer_get_time();
                }
                memcpy(s_batch + batch_len, line, n);
                batch_len += n;
                batch_count++;
            }
        }

        int64_t now_us = esp_timer_get_time();
        bool batch_old = batch_count > 0 &&
                         (now_us - batch_start_us) >= (int64_t)UPLOAD_MAX_WAIT_MS * 1000;
        bool ready = (batch_count >= UPLOAD_BATCH_SIZE) || batch_old;

        if (ready && now_us >= next_attempt_us) {
            if (!wifi_manager_is_connected()) {
                ESP_LOGW(TAG, "Wi-Fi down - holding %d records", batch_count);
                next_attempt_us = now_us + (int64_t)UPLOAD_RETRY_DELAY_MS * 1000;
            } else if (influx_post_lines(s_batch, batch_len) == ESP_OK) {
                ESP_LOGI(TAG, "Uploaded %d records (%u bytes) | dropped=%u rejected_dht=%u",
                         batch_count, (unsigned)batch_len,
                         (unsigned)s_dropped_records, (unsigned)s_invalid_dht_reads);
                batch_len = 0;
                batch_count = 0;
            } else {
                ESP_LOGW(TAG, "Upload failed - will retry in %d ms", UPLOAD_RETRY_DELAY_MS);
                next_attempt_us = now_us + (int64_t)UPLOAD_RETRY_DELAY_MS * 1000;
            }
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== Smart Home Node: %s (%s) ===", NODE_ROOM, DEVICE_NAME);

    sensors_init();

    s_record_queue = xQueueCreate(RECORD_QUEUE_LEN, sizeof(sensor_record_t));
    configASSERT(s_record_queue != NULL);

    wifi_manager_start();

    /* name, stack (bytes), param, priority, handle, core */
    xTaskCreatePinnedToCore(sensor_task, "sensor", 4096, NULL, 5, NULL, 1);
    xTaskCreate(upload_task, "upload", 10240, NULL, 4, NULL);

#if NODE_HAS_SERVO
    door_control_init();
    /* Give Wi-Fi a moment; the MQTT client retries by itself if it isn't ready. */
    wifi_manager_wait_connected(pdMS_TO_TICKS(20000));
    mqtt_service_start();
#endif
}