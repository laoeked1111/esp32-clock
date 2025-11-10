#include <stdio.h>
#include <string.h>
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

#define WIFI_SSID "Sample SSID"
#define WIFI_PASS "Sample Pass"

static const char* TAG = "ESP_CLOCK";

static EventGroupHandle_t s_wifi_event_group;
#define WIFI_CONNECTED_BIT BIT0


// connect to the wifi access point using this handler
static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        esp_wifi_connect();
        ESP_LOGI(TAG, "Retrying WiFi connection...");
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) { 
        // successfully connected
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "Got IP:" IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

// wifi
static void wifi_init(void)
{
    esp_netif_init(); // network stack
    esp_event_loop_create_default(); // default event loop for asynchronous events
    esp_netif_create_default_wifi_sta(); // default station network interface

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT(); // default configuration for wifi driver
    esp_wifi_init(&cfg);

    // register event handlers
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

// sntp
static void init_sntp(void)
{
    ESP_LOGI(TAG, "Initializing SNTP.");
    sntp_setoperatingmode(SNTP_OPMODE_POLL);
    sntp_setservername(0, "pool.ntp.org");
    sntp_set_sync_interval(3600000); // sync every hour
    sntp_init();
}

// get time
static struct tm get_time(void)
{
    init_sntp();

    // set the time
    time_t curr_time = 0;
    struct tm timeinfo = { 0 };
    while (timeinfo.tm_year < 2016 - 1900) {
        ESP_LOGI(TAG, "Waiting for time to be set...");
        vTaskDelay(2000 / portTICK_PERIOD_MS);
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

static void write_tile(uint8_t* data, uint8_t tile)
{
    // tile goes from 3 to 0 from left to right
    for (uint8_t i = 0; i < 8; i ++) {
        screen_buffer[i] &= ~(0xFF << (8*tile));
        screen_buffer[i] += (((uint32_t) data[i]) << (8*tile));
    }
}

// main
void app_main(void)
{
    // make the connection 
    nvs_flash_init();
    s_wifi_event_group = xEventGroupCreate();
    wifi_init();

    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group, WIFI_CONNECTED_BIT,
                                                pdFALSE, pdFALSE, portMAX_DELAY);

    if (bits & WIFI_CONNECTED_BIT) {
        ESP_LOGI(TAG, "Connected to WIFI and got IP.");
    }

    time_t now;
    struct tm timeinfo = get_time();

    char strftime_buf[64];
    strftime(strftime_buf, sizeof(strftime_buf), "%H:%M", &timeinfo);
    ESP_LOGI(TAG, "Current time: %s.", strftime_buf);

    // setup display
    setup_display();
    erase_buffer();

    while (true) {
        // get current time
        time(&now);
        localtime_r(&now, &timeinfo);
        strftime(strftime_buf, sizeof(strftime_buf), "%H%M", &timeinfo); // get hours and minutes

        // write correct digit to each tile
        for (int i = 0; strftime_buf[i] != '\0'; i ++) {
            switch (strftime_buf[3 - i]) {
                case '0':
                    write_tile(bitmap_0, i);
                    break;
                case '1':
                    write_tile(bitmap_1, i);
                    break;
                case '2':
                    write_tile(bitmap_2, i);
                    break;
                case '3':
                    write_tile(bitmap_3, i);
                    break;
                case '4':
                    write_tile(bitmap_4, i);
                    break;
                case '5':
                    write_tile(bitmap_5, i);
                    break;
                case '6':
                    write_tile(bitmap_6, i);
                    break;
                case '7':
                    write_tile(bitmap_7, i);
                    break;
                case '8':
                    write_tile(bitmap_8, i);
                    break;
                case '9':
                    write_tile(bitmap_9, i);
                    break;
            }
        }

        draw_buffer();
        vTaskDelay(2000 / portTICK_PERIOD_MS);

        // after displaying time, blink the minutes portion
        write_tile(bitmap_empty, 0);
        write_tile(bitmap_empty, 1);
        draw_buffer();
        vTaskDelay(2000 / portTICK_PERIOD_MS);
    }
}