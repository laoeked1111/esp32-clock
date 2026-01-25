#include <stdio.h>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BTN_SET_ALARM       GPIO_NUM_13
#define BTN_SNOOZE          GPIO_NUM_14
#define BTN_OK              GPIO_NUM_15
#define SWITCH_ALARM_ON     GPIO_NUM_16

int debounce(gpio_num_t btn, int duration_ms) // active low
{
    if (gpio_get_level(btn) == 0) {
        vTaskDelay(pdMS_TO_TICKS(duration_ms));
        if (gpio_get_level(btn) == 0) {
            return 0;
        }
    }
    return 1;
}
