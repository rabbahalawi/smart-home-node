#include "door_control.h"
#include "app_config.h"
#include "mqtt_service.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define SERVO_MODE        LEDC_LOW_SPEED_MODE
#define SERVO_TIMER       LEDC_TIMER_0
#define SERVO_CHANNEL     LEDC_CHANNEL_0
#define SERVO_DUTY_RES    LEDC_TIMER_14_BIT
#define SERVO_FREQ_HZ     50
#define SERVO_PERIOD_US   20000u

static const char *TAG = "door";
static QueueHandle_t s_cmd_queue;

static uint32_t pulse_to_duty(uint32_t pulse_us)
{
    return (pulse_us * (1u << 14)) / SERVO_PERIOD_US;
}

static void servo_pwm_init(void)
{
    ledc_timer_config_t timer = {
        .speed_mode = SERVO_MODE,
        .duty_resolution = SERVO_DUTY_RES,
        .timer_num = SERVO_TIMER,
        .freq_hz = SERVO_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t channel = {
        .gpio_num = PIN_SERVO,
        .speed_mode = SERVO_MODE,
        .channel = SERVO_CHANNEL,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = SERVO_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

/* Move to an angle, wait for the horn to arrive, then stop the PWM
   (stops jitter and saves current). Only the door task calls this. */
static void servo_move_to(int angle_deg)
{
    if (angle_deg < 0)   angle_deg = 0;
    if (angle_deg > 180) angle_deg = 180;
    uint32_t pulse_us = SERVO_MIN_PULSE_US +
        (uint32_t)angle_deg * (SERVO_MAX_PULSE_US - SERVO_MIN_PULSE_US) / 180;

    ledc_set_duty(SERVO_MODE, SERVO_CHANNEL, pulse_to_duty(pulse_us));
    ledc_update_duty(SERVO_MODE, SERVO_CHANNEL);
    vTaskDelay(pdMS_TO_TICKS(SERVO_MOVE_TIME_MS));

    ledc_set_duty(SERVO_MODE, SERVO_CHANNEL, 0);
    ledc_update_duty(SERVO_MODE, SERVO_CHANNEL);
}

static void door_task(void *arg)
{
    bool unlocked = false;
    door_cmd_t cmd;

    servo_move_to(SERVO_LOCKED_ANGLE);
    ESP_LOGI(TAG, "Door task started. Servo at LOCKED (%d deg)", SERVO_LOCKED_ANGLE);

    for (;;) {
        /* While locked: sleep until a command arrives.
           While unlocked: wait at most DOOR_UNLOCK_HOLD_MS, then auto-relock. */
        TickType_t wait = unlocked ? pdMS_TO_TICKS(DOOR_UNLOCK_HOLD_MS) : portMAX_DELAY;

        if (xQueueReceive(s_cmd_queue, &cmd, wait) == pdTRUE) {
            if (cmd == DOOR_CMD_UNLOCK) {
                if (!unlocked) {
                    ESP_LOGI(TAG, "UNLOCK -> servo %d deg", SERVO_UNLOCKED_ANGLE);
                    servo_move_to(SERVO_UNLOCKED_ANGLE);
                    unlocked = true;
                    mqtt_service_publish_status("UNLOCKED");
                } else {
                    ESP_LOGI(TAG, "UNLOCK received again: auto-relock timer restarted");
                }
            } else if (cmd == DOOR_CMD_LOCK) {
                if (unlocked) {
                    ESP_LOGI(TAG, "LOCK -> servo %d deg", SERVO_LOCKED_ANGLE);
                    servo_move_to(SERVO_LOCKED_ANGLE);
                    unlocked = false;
                    mqtt_service_publish_status("LOCKED");
                } else {
                    ESP_LOGI(TAG, "LOCK received but door already locked");
                }
            }
        } else if (unlocked) {
            ESP_LOGI(TAG, "Hold time over -> auto-relock, servo %d deg", SERVO_LOCKED_ANGLE);
            servo_move_to(SERVO_LOCKED_ANGLE);
            unlocked = false;
            mqtt_service_publish_status("LOCKED");
        }
    }
}

void door_control_init(void)
{
    s_cmd_queue = xQueueCreate(4, sizeof(door_cmd_t));
    configASSERT(s_cmd_queue != NULL);
    servo_pwm_init();
    xTaskCreate(door_task, "door", 3072, NULL, 4, NULL);
}

bool door_control_submit(door_cmd_t cmd)
{
    /* Timeout 0 = never block, so the MQTT callback returns immediately. */
    return xQueueSend(s_cmd_queue, &cmd, 0) == pdTRUE;
}