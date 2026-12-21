#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* One validated snapshot of a room's sensors. */
typedef struct {
    int64_t timestamp_ms;     // Unix time in milliseconds (UTC)
    bool    dht_valid;        // true only if the DHT11 read passed all checks
    float   temperature_c;
    float   humidity_pct;
    bool    motion;           // PIR: true = motion detected
    bool    dark;             // LDR: true = dark
    bool    rssi_valid;
    int     rssi_dbm;         // Wi-Fi signal strength (diagnostic)
} sensor_record_t;

void     sensors_init(void);
esp_err_t dht11_read(float *temperature_c, float *humidity_pct);
bool     pir_motion_detected(void);
bool     ldr_is_dark(void);