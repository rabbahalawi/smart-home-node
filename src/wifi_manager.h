#pragma once
#include <stdbool.h>
#include "freertos/FreeRTOS.h"

void wifi_manager_start(void);                       // NVS + Wi-Fi station + auto-reconnect
bool wifi_manager_wait_connected(TickType_t timeout);
bool wifi_manager_is_connected(void);
bool wifi_manager_get_rssi(int *rssi_dbm);
bool time_is_synced(void);                           // true once SNTP set the clock