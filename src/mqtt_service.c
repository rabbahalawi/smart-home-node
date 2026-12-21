#include "mqtt_service.h"
#include "app_config.h"
#include "door_control.h"
#include <ctype.h>
#include <string.h>
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "mqtt_client.h"

static const char *TAG = "mqtt";
static esp_mqtt_client_handle_t s_client = NULL;
static volatile bool s_connected = false;

/* Runs inside the MQTT task: must be quick. It only validates the message and
   drops a command into the door queue. No delays, no servo movement here. */
static void handle_incoming(esp_mqtt_event_handle_t ev)
{
    /* Reject fragments of long messages (topic only comes in the first one). */
    if (ev->topic_len == 0 || ev->current_data_offset != 0 ||
        ev->data_len != ev->total_data_len) {
        ESP_LOGW(TAG, "IGNORED: fragmented or oversized message");
        return;
    }

    /* Validation 1: exact topic */
    if (ev->topic_len != (int)strlen(MQTT_TOPIC_CMD) ||
        strncmp(ev->topic, MQTT_TOPIC_CMD, ev->topic_len) != 0) {
        ESP_LOGW(TAG, "IGNORED: unexpected topic '%.*s'", ev->topic_len, ev->topic);
        return;
    }

    /* Validation 2: payload length */
    if (ev->data_len <= 0 || ev->data_len > 15) {
        ESP_LOGW(TAG, "IGNORED: bad payload length (%d)", ev->data_len);
        return;
    }
    char payload[16];
    int len = ev->data_len;
    memcpy(payload, ev->data, len);
    while (len > 0 && isspace((unsigned char)payload[len - 1])) {
        len--;                       // trim trailing newline/spaces
    }
    payload[len] = '\0';

    /* Validation 3: supported commands only (case-sensitive) */
    door_cmd_t cmd;
    if (strcmp(payload, "UNLOCK") == 0) {
        cmd = DOOR_CMD_UNLOCK;
    } else if (strcmp(payload, "LOCK") == 0) {
        cmd = DOOR_CMD_LOCK;
    } else {
        ESP_LOGW(TAG, "IGNORED: unsupported payload '%s'", payload);
        return;
    }

    if (door_control_submit(cmd)) {
        ESP_LOGI(TAG, "ACCEPTED command '%s'", payload);
    } else {
        ESP_LOGW(TAG, "IGNORED: door busy, command queue full");
    }
}

static void mqtt_event_handler(void *args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t ev = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        s_connected = true;
        ESP_LOGI(TAG, "MQTT CONNECTED. Subscribing to %s", MQTT_TOPIC_SUB);
        /* Subscribe on EVERY connect: after a reconnect the broker forgets us. */
        esp_mqtt_client_subscribe(s_client, MQTT_TOPIC_SUB, 1);
        esp_mqtt_client_publish(s_client, MQTT_TOPIC_STATUS, "ONLINE", 0, 1, 1);
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_connected = false;
        ESP_LOGW(TAG, "MQTT DISCONNECTED (client will retry automatically)");
        break;
    case MQTT_EVENT_SUBSCRIBED:
        ESP_LOGI(TAG, "Subscription confirmed (msg_id=%d)", ev->msg_id);
        break;
    case MQTT_EVENT_DATA:
        handle_incoming(ev);
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGW(TAG, "MQTT error event");
        break;
    default:
        break;
    }
}

void mqtt_service_start(void)
{
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = MQTT_BROKER_URI,
        .broker.verification.crt_bundle_attach = esp_crt_bundle_attach, // used for mqtts://
        .credentials.client_id = MQTT_CLIENT_ID,
        .session.keepalive = 30,
        .session.last_will.topic = MQTT_TOPIC_STATUS,
        .session.last_will.msg = "OFFLINE",
        .session.last_will.qos = 1,
        .session.last_will.retain = 1,
        .network.reconnect_timeout_ms = 5000,
        .network.timeout_ms = 10000,
    };
    if (strlen(MQTT_USERNAME) > 0) {
        cfg.credentials.username = MQTT_USERNAME;
        cfg.credentials.authentication.password = MQTT_PASSWORD;
    }

    s_client = esp_mqtt_client_init(&cfg);
    configASSERT(s_client != NULL);
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID,
                                                   mqtt_event_handler, NULL));
    ESP_ERROR_CHECK(esp_mqtt_client_start(s_client));
    ESP_LOGI(TAG, "MQTT client started, broker %s", MQTT_BROKER_URI);
}

void mqtt_service_publish_status(const char *status)
{
    if (s_client != NULL && s_connected) {
        esp_mqtt_client_publish(s_client, MQTT_TOPIC_STATUS, status, 0, 1, 1);
    }
}