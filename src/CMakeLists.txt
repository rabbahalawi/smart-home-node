idf_component_register(
    SRCS "main.c" "sensors.c" "wifi_manager.c" "influx_client.c"
         "door_control.c" "mqtt_service.c"
    INCLUDE_DIRS "."
    REQUIRES driver esp_wifi esp_event esp_netif nvs_flash esp_timer
             esp_http_client esp-tls mqtt lwip freertos log
)