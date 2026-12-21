#pragma once
#include "driver/gpio.h"
#include "secrets.h"

/* ---------- Node identity (selected by -DNODE_ID in platformio.ini) ---------- */
#ifndef NODE_ID
#error "NODE_ID not defined. Build with one of the PlatformIO environments."
#endif

#define NODE_KITCHEN    1
#define NODE_BATHROOM   2
#define NODE_BEDROOM    3
#define NODE_LIVINGROOM 4

#if NODE_ID == NODE_KITCHEN
  #define NODE_ROOM "kitchen"
#elif NODE_ID == NODE_BATHROOM
  #define NODE_ROOM "bathroom"
#elif NODE_ID == NODE_BEDROOM
  #define NODE_ROOM "bedroom"
#elif NODE_ID == NODE_LIVINGROOM
  #define NODE_ROOM "livingroom"
#else
  #error "NODE_ID must be 1..4"
#endif

#define DEVICE_NAME      "esp32-" NODE_ROOM
#define NODE_HAS_SERVO   (NODE_ID == NODE_LIVINGROOM)

/* ---------- Pin map (same on all boards; valid on ESP32 and ESP32-S3) ---------- */
#define PIN_DHT11     GPIO_NUM_4
#define PIN_PIR       GPIO_NUM_13
#define PIN_LDR_DO    GPIO_NUM_16
#define PIN_SERVO     GPIO_NUM_18   // living room only

/* ---------- Sensor settings ---------- */
#define SENSOR_PERIOD_MS        1000   // PIR/LDR sampled every 1 s
#define DHT11_MIN_INTERVAL_MS   2000   // DHT11 read at most every 2 s (safe margin)
#define LDR_DARK_LEVEL          1      // level on LDR DO that means "dark".
                                       // If your module is opposite, change to 0.

/* ---------- Upload settings ---------- */
#define RECORD_QUEUE_LEN        30
#define UPLOAD_BATCH_SIZE       5       // send when this many records are waiting
#define UPLOAD_MAX_WAIT_MS      10000   // ...or when the oldest is this old
#define UPLOAD_RETRY_DELAY_MS   3000
#define UPLOAD_BUFFER_SIZE      4096

/* ---------- Servo / door settings ---------- */
#define SERVO_LOCKED_ANGLE      20      // degrees (resting / locked)
#define SERVO_UNLOCKED_ANGLE    110     // degrees (unlocked)
#define SERVO_MIN_PULSE_US      500     // pulse for 0 degrees
#define SERVO_MAX_PULSE_US      2400    // pulse for 180 degrees
#define SERVO_MOVE_TIME_MS      700     // time allowed for the horn to arrive
#define DOOR_UNLOCK_HOLD_MS     5000    // auto-relock delay

/* ---------- MQTT topics ---------- */
#define MQTT_TOPIC_CMD     MQTT_TOPIC_BASE "/cmd"
#define MQTT_TOPIC_SUB     MQTT_TOPIC_CMD  "/#"   // lets us demonstrate rejecting extra topics
#define MQTT_TOPIC_STATUS  MQTT_TOPIC_BASE "/status"