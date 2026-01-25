#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>
#include <sys/time.h>
#include "nvs_flash.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "driver/gpio.h"

#include "display.h"
#include "blink.h"
#include "alarm.h"

#define WIFI_SSID "Sample SSID"
#define WIFI_PASS "Sample Pass"

static const char* TAG = "ESP CLOCK";

static EventGroupHandle_t s_wifi_event_group;
#define WIFI_CONNECTED_BIT BIT0

// handler to connect to WAP
static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        esp_wifi_connect();
        ESP_LOGI(TAG, "Retrying WiFi connection...");
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) { 
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "Got IP:" IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

static void wifi_init(void)
{
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);

    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL);

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
        },
    };

    esp_wifi_set_mode(WIFI_MODE_STA); // station mode
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    esp_wifi_start();
}

static void init_sntp(void)
{
    ESP_LOGI(TAG, "Initializing SNTP.");
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    sntp_set_sync_interval(3600000); // sync every hour
    esp_sntp_init();
}

static struct tm get_time(void)
{
    init_sntp();

    time_t curr_time = 0;
    struct tm timeinfo = { 0 };
    while (timeinfo.tm_year < 2016 - 1900) {
        ESP_LOGI(TAG, "Waiting for time to be set...");
        vTaskDelay(pdMS_TO_TICKS(2000));
        time(&curr_time);
        localtime_r(&curr_time, &timeinfo);
    }

    // set time zone to eastern time
    setenv("TZ", "EST5EDT,M3.2.0,M11.1.0", 1);
    tzset();

    time(&curr_time);
    localtime_r(&curr_time, &timeinfo);

    return timeinfo;
}

enum State {
    TIME,
    ALARM
};

void app_main(void)
{
    // make the connection 
    nvs_flash_init();
    s_wifi_event_group = xEventGroupCreate();
    wifi_init();

    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group, WIFI_CONNECTED_BIT, pdFALSE, pdFALSE, portMAX_DELAY);

    if (bits & WIFI_CONNECTED_BIT) ESP_LOGI(TAG, "Connected to WIFI and got IP.");

    time_t now;
    struct tm timeinfo = get_time();

    char strftime_buf[6];
    char prevtime_buf[6];
    strftime(strftime_buf, sizeof(strftime_buf), "%H:%M", &timeinfo);
    strcpy(prevtime_buf, strftime_buf);
    ESP_LOGI(TAG, "Current time: %s.", strftime_buf);

    // setup display
    setup_display();
    erase_buffer();
    enum State state = TIME;
    
    // pot for adjusting brightness on pin 34
    adc_oneshot_unit_handle_t adc1_handle;
    adc_oneshot_unit_init_cfg_t init_config1 = {
        .unit_id = ADC_UNIT_1,
    };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_config1, &adc1_handle));
    adc_oneshot_chan_cfg_t config = {
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .atten = ADC_ATTEN_DB_12,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc1_handle, ADC_CHANNEL_6, &config));
    int raw_adc_val;

    // setup ledc
    ledc_init();
    xTaskCreate(led_blink_task, "LED_Blink", 2048, NULL, 5, NULL);

    // setup alarm
    setup_alarm();

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(50));

        // get current time
        time(&now);
        localtime_r(&now, &timeinfo);
        strftime(strftime_buf, sizeof(strftime_buf), "%H%M", &timeinfo); // get hours and minutes

        ESP_ERROR_CHECK(adc_oneshot_read(adc1_handle, BRIGHTNESS_POT_ADC_CHANNEL, &raw_adc_val));
        disp_intensity = raw_adc_val >> 8;

        if (state == TIME) {                    // normal operation: display time

             if (!debounce(BTN_SET_ALARM, 2000)) {              // switch to setting alarm

                state = ALARM;
                is_setting_alarm = true;

                while(gpio_get_level(BTN_SET_ALARM) == 0) vTaskDelay(pdMS_TO_TICKS(10));

                xTaskCreate(set_alarm_task, "Set_Alarm", 2048, NULL, 5, NULL);
                continue;
            }

            if (strcmp(prevtime_buf, strftime_buf) != 0 || prev_disp_intensity != disp_intensity) {
                disp_str(strftime_buf);
                strcpy(prevtime_buf, strftime_buf);
                draw_buffer();
            }

        } else if (state == ALARM) {                            // setting alarm gets its own display logic
            if (!is_setting_alarm) {
                state = TIME;
                memset(prevtime_buf, 0, sizeof(prevtime_buf));
            }
        }

        // sound the alarm
        int curr_mins = time_to_mins(strftime_buf);
        int alarm_mins = time_to_mins(alarm_time);

        if (!is_setting_alarm) alarm_enabled = !gpio_get_level(SWITCH_ALARM_ON);
        if (alarm_enabled) {
            if (curr_mins == alarm_mins && !alarm_dismissed_today && !alarm_active && curr_mins != last_handled_minute) {
                last_handled_minute = curr_mins;
                alarm_active = true;
                xTaskCreate(sound_alarm_task, "Sound_Alarm", 2048, NULL, 5, &alarm_task_handle);
            } 

            if (snooze_time == curr_mins && !alarm_active) {
                alarm_active = true;
                snooze_time = -1;
                xTaskCreate(sound_alarm_task, "Sound_Alarm", 2048, NULL, 5, &alarm_task_handle);
            }
        } else {
            if (alarm_task_handle != NULL) {
                vTaskDelete(alarm_task_handle);
                alarm_task_handle = NULL;
                alarm_active = false;
            }

            alarm_dismissed_today = false;
            snooze_time = -1;
        }

        if (!curr_mins) alarm_dismissed_today = false;
    }
}
