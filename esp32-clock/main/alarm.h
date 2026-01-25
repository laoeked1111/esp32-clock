#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "input.h"

#define BUZZER_PIN                  GPIO_NUM_17
#define BUZZER_TIMER                LEDC_TIMER_1
#define BUZZER_CHANNEL              LEDC_CHANNEL_1
#define BUZZER_FREQ                 1000
#define BUZZER_DUTY_RES             LEDC_TIMER_8_BIT
#define BUZZER_DUTY_50_PERCENT      128 
#define BUZZER_MODE                 LEDC_LOW_SPEED_MODE

char alarm_time[6] = "0700"; // 7AM by default
char last_alarm_time[6];
bool is_setting_alarm = false;
bool alarm_enabled; // active low
bool alarm_dismissed_today = false;
bool alarm_active = false;
int snooze_time = -1;
int last_handled_minute = -1;

TaskHandle_t alarm_task_handle = NULL;

int time_to_mins(char* time_str) {
    int h = (time_str[0] - '0') * 10 + (time_str[1] - '0');
    int m = (time_str[2] - '0') * 10 + (time_str[3] - '0');
    return 60 * h + m;
}

void setup_alarm()
{
    gpio_set_direction(BTN_SET_ALARM, GPIO_MODE_INPUT);
    gpio_set_direction(BTN_SNOOZE, GPIO_MODE_INPUT);
    gpio_set_direction(BTN_OK, GPIO_MODE_INPUT);
    gpio_set_direction(SWITCH_ALARM_ON, GPIO_MODE_INPUT);
    alarm_enabled = !gpio_get_level(SWITCH_ALARM_ON);

    ledc_timer_config_t buzzer_timer = {
        .speed_mode         = BUZZER_MODE,
        .timer_num          = BUZZER_TIMER,
        .duty_resolution    = BUZZER_DUTY_RES,
        .freq_hz            = BUZZER_FREQ,
        .clk_cfg            = LEDC_AUTO_CLK
    };
    ledc_timer_config(&buzzer_timer);

    ledc_channel_config_t buzzer_channel = {
        .speed_mode = BUZZER_MODE,
        .channel = BUZZER_CHANNEL, 
        .timer_sel = BUZZER_TIMER,
        .intr_type = LEDC_INTR_DISABLE,
        .gpio_num = BUZZER_PIN,
        .duty = 0,
        .hpoint = 0
    };
    ledc_channel_config(&buzzer_channel);
}

void set_alarm_task(void *pvParameters)
{
    ESP_LOGI("ALARM", "Set alarm button held! Entering alarm mode...");
    bool user_is_done = false;
    uint8_t setting_step = 0; // 0, 1 = hours, minutes

    int mins_past_midnight = time_to_mins(alarm_time);
    int hours = mins_past_midnight / 60;
    int mins = mins_past_midnight % 60;

    uint32_t last_blink_time = xTaskGetTickCount();
    bool show_text = true;

    while (!user_is_done) {

        if (!debounce(BTN_SET_ALARM, 50)) {
            if (setting_step == 0) {
                hours = (hours + 1) % 24;
            } else {
                mins = (mins + 1) % 60;
            }

            while(!gpio_get_level(BTN_SET_ALARM)) vTaskDelay(pdMS_TO_TICKS(10));
        }

        if (!debounce(BTN_OK, 50)) {
            setting_step++;
            if (setting_step > 1) user_is_done = true;
            while(!gpio_get_level(BTN_OK)) vTaskDelay(pdMS_TO_TICKS(10));
        }

        sprintf(alarm_time, "%02d%02d", hours, mins);

        if ((xTaskGetTickCount() - last_blink_time) > pdMS_TO_TICKS(500)) {
            show_text = !show_text;
            last_blink_time = xTaskGetTickCount();
        }

        // blink either hours or minutes depending on which is being edited
        if (show_text) {
            disp_str(alarm_time);
        } else {
            char blink_buf[5];
            strcpy(blink_buf, alarm_time);
            if (setting_step == 0) {
                blink_buf[0] = ' ';
                blink_buf[1] = ' ';
            } else {
                blink_buf[2] = ' ';
                blink_buf[3] = ' ';
            }
            disp_str(blink_buf);
        }
        draw_buffer();
        vTaskDelay(20);
    }
    
    is_setting_alarm = false;
    ESP_LOGI("ALARM", "Returning to time mode...");
    vTaskDelete(NULL);
}

void sound_alarm_task(void *pvParameters)
{
    uint32_t start_tick = xTaskGetTickCount();

    while (alarm_active) {
        // beep on
        ledc_set_duty(BUZZER_MODE, BUZZER_CHANNEL, BUZZER_DUTY_50_PERCENT);
        ledc_update_duty(BUZZER_MODE, BUZZER_CHANNEL);

        // wait 200 ms while checking buttons
        for (int i = 0; i < 20; i ++) {
            if (!gpio_get_level(BTN_SNOOZE)) goto snooze;
            if (!gpio_get_level(BTN_OK)) goto dismiss;
            vTaskDelay(pdMS_TO_TICKS(10));
        }

        // beep off
        ledc_set_duty(BUZZER_MODE, BUZZER_CHANNEL, 0);
        ledc_update_duty(BUZZER_MODE, BUZZER_CHANNEL);

        for (int i = 0; i < 30; i ++) {
            if (!gpio_get_level(BTN_SNOOZE)) goto snooze;
            if (!gpio_get_level(BTN_OK)) goto dismiss;
            vTaskDelay(pdMS_TO_TICKS(10));
        }

        // time out after 300s
        if ((xTaskGetTickCount() - start_tick) > pdMS_TO_TICKS(300000)) goto dismiss;
    }

snooze:
    ESP_LOGI("ALARM", "Snoozing for 5 mins");
    while(!gpio_get_level(BTN_SNOOZE)) vTaskDelay(pdMS_TO_TICKS(10));

    time_t now_t;
    struct tm ti;
    time(&now_t);
    localtime_r(&now_t, &ti);
    snooze_time = (ti.tm_hour * 60 + ti.tm_min) + 5;
    goto cleanup;

dismiss:
    ESP_LOGI("ALARM", "Alarm dismissed");
    while(!gpio_get_level(BTN_OK)) vTaskDelay(pdMS_TO_TICKS(10));
    alarm_dismissed_today = true;

cleanup:
    ledc_set_duty(BUZZER_MODE, BUZZER_CHANNEL, 0);
    ledc_update_duty(BUZZER_MODE, BUZZER_CHANNEL);
    alarm_active = false;
    alarm_task_handle = NULL;
    vTaskDelete(NULL);
}