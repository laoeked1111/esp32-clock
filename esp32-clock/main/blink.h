#include <stdio.h>
#include <stdint.h>
#include <time.h>
#include <sys/time.h>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/ledc.h"
#include "esp_err.h"

// blinking LED
#define LED_PIN                 GPIO_NUM_4
#define LED_TIMER               LEDC_TIMER_0
#define LED_CHANNEL             LEDC_CHANNEL_0
#define LED_FREQ                1000
#define LED_DUTY_RES            LEDC_TIMER_8_BIT
#define LED_DUTY_100_PERCENT    256
#define LED_MODE                LEDC_LOW_SPEED_MODE

////////////////////////////////////////////
// blinking to show seconds passing
////////////////////////////////////////////
void ledc_init(void)
{
    ledc_timer_config_t timer_cfg = {
        .speed_mode       = LED_MODE,
        .timer_num        = LED_TIMER,
        .duty_resolution  = LED_DUTY_RES,
        .freq_hz          = LED_FREQ,
        .clk_cfg          = LEDC_AUTO_CLK
    };
    ledc_channel_config_t chan_cfg = {
        .speed_mode     = LED_MODE,
        .channel        = LED_CHANNEL,
        .timer_sel      = LED_TIMER,
        .intr_type      = LEDC_INTR_DISABLE,
        .gpio_num       = LED_PIN,
        .duty           = 0, 
        .hpoint         = 0
    };

    ESP_ERROR_CHECK(ledc_timer_config(&timer_cfg));
    ESP_ERROR_CHECK(ledc_channel_config(&chan_cfg));

    ledc_fade_func_install(0);
}

void led_blink_task(void *pvParameters)
{
    TickType_t xLastWakeTime = xTaskGetTickCount();
    const TickType_t xFrequency = pdMS_TO_TICKS(1000);

    while (true) {
        ledc_set_fade_with_time(LED_MODE, LED_CHANNEL, LED_DUTY_100_PERCENT, 500);
        ledc_fade_start(LED_MODE, LED_CHANNEL, LEDC_FADE_NO_WAIT);
        vTaskDelayUntil(&xLastWakeTime, xFrequency / 2);

        ledc_set_fade_with_time(LED_MODE, LED_CHANNEL, 0, 500);
        ledc_fade_start(LED_MODE, LED_CHANNEL, LEDC_FADE_NO_WAIT);
        vTaskDelayUntil(&xLastWakeTime, xFrequency / 2);
    }

    vTaskDelete(NULL);
}
