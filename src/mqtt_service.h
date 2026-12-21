#pragma once

void mqtt_service_start(void);                          // connect, subscribe, validate commands
void mqtt_service_publish_status(const char *status);   // "UNLOCKED" / "LOCKED"