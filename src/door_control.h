#pragma once
#include <stdbool.h>

typedef enum {
    DOOR_CMD_UNLOCK = 1,
    DOOR_CMD_LOCK   = 2,
} door_cmd_t;

void door_control_init(void);                 // sets up servo PWM, queue and door task
bool door_control_submit(door_cmd_t cmd);     // non-blocking; safe to call from MQTT handler