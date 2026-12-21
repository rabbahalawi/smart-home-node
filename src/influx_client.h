#pragma once
#include <stddef.h>
#include "esp_err.h"
#include "sensors.h"

/* Writes one InfluxDB line-protocol line into buf. Returns length (0 on error). */
size_t influx_format_record(char *buf, size_t buf_size, const sensor_record_t *rec);

/* POSTs one or more lines to InfluxDB. ESP_OK only if the server answered 204. */
esp_err_t influx_post_lines(const char *body, size_t len);