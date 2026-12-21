#include "influx_client.h"
#include "app_config.h"
#include <stdarg.h>
#include <stdio.h>
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "influx";

static bool append(char *buf, size_t size, size_t *used, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(buf + *used, size - *used, fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= size - *used) {
        return false;
    }
    *used += (size_t)n;
    return true;
}

size_t influx_format_record(char *buf, size_t size, const sensor_record_t *r)
{
    size_t used = 0;

    if (!append(buf, size, &used, "home_env,room=%s,device=%s,chip=%s ",
                NODE_ROOM, DEVICE_NAME, CONFIG_IDF_TARGET)) {
        return 0;
    }

    bool first = true;
    /* Rejected DHT11 reads are NEVER written as measurements. */
    if (r->dht_valid) {
        if (!append(buf, size, &used, "temperature=%.1f,humidity=%.1f",
                    r->temperature_c, r->humidity_pct)) {
            return 0;
        }
        first = false;
    }
    if (!append(buf, size, &used, "%smotion=%di,dark=%di",
                first ? "" : ",", r->motion ? 1 : 0, r->dark ? 1 : 0)) {
        return 0;
    }
    if (r->rssi_valid) {
        if (!append(buf, size, &used, ",rssi=%di", r->rssi_dbm)) {
            return 0;
        }
    }

#if USE_GRAFANA_CLOUD_BACKEND
    long long ts = (long long)r->timestamp_ms * 1000000LL;   /* nanoseconds */
#else
    long long ts = (long long)r->timestamp_ms;               /* milliseconds */
#endif
    if (!append(buf, size, &used, " %lld\n", ts)) {
        return 0;
    }
    return used;
}

esp_err_t influx_post_lines(const char *body, size_t len)
{
    char url[320];
    char auth[512];

#if USE_GRAFANA_CLOUD_BACKEND
    snprintf(url, sizeof(url), "%s", GRAFANA_INFLUX_URL);
    snprintf(auth, sizeof(auth), "Bearer %s:%s", GRAFANA_USER_ID, GRAFANA_TOKEN);
#else
    snprintf(url, sizeof(url), "%s/api/v2/write?org=%s&bucket=%s&precision=ms",
             INFLUX_URL, INFLUX_ORG, INFLUX_BUCKET);
    snprintf(auth, sizeof(auth), "Token %s", INFLUX_TOKEN);
#endif

    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 10000,
        .crt_bundle_attach = esp_crt_bundle_attach,   // verifies the server certificate
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        return ESP_FAIL;
    }
    esp_http_client_set_header(client, "Authorization", auth);
    esp_http_client_set_header(client, "Content-Type", "text/plain; charset=utf-8");
    esp_http_client_set_post_field(client, body, (int)len);

    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK) {
        int status = esp_http_client_get_status_code(client);
        if (status < 200 || status > 299) {      // 204 (Influx) or any 2xx
            ESP_LOGW(TAG, "Server replied HTTP %d (expected 2xx)", status);
            err = ESP_FAIL;
        }
    } else {
        ESP_LOGW(TAG, "HTTP error: %s", esp_err_to_name(err));
    }
    esp_http_client_cleanup(client);
    return err;
}