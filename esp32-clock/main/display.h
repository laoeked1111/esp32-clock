#include <stdio.h>
#include <stdint.h>
#include <time.h>
#include <sys/time.h>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"

// VSPI pins
#define CS              GPIO_NUM_5
#define CLK             GPIO_NUM_18
#define MOSI            GPIO_NUM_23
#define MISO            GPIO_NUM_19

#define BRIGHTNESS_POT_ADC_CHANNEL ADC_CHANNEL_6

int disp_intensity = 0x0; // ranges 0 to 15
int prev_disp_intensity = 0x0;

// bitmap patterns
// bitmap patterns from https://wiki.cdot.senecapolytechnic.ca/wiki/8x8_Bitmap_Patterns_for_Digits

uint8_t bitmap_0[8] = {0x3C, 0x66, 0x6E, 0x76, 0x66, 0x66, 0x3C, 0x00};
uint8_t bitmap_1[8] = {0x18, 0x18, 0x38, 0x18, 0x18, 0x18, 0x7E, 0x00};
uint8_t bitmap_2[8] = {0x3C, 0x66, 0x06, 0x0C, 0x30, 0x60, 0x7E, 0x00};
uint8_t bitmap_3[8] = {0x3C, 0x66, 0x06, 0x1C, 0x06, 0x66, 0x3C, 0x00};
uint8_t bitmap_4[8] = {0x06, 0x0E, 0x1E, 0x66, 0x7F, 0x06, 0x06, 0x00};
uint8_t bitmap_5[8] = {0x7E, 0x60, 0x7C, 0x06, 0x06, 0x66, 0x3C, 0x00};
uint8_t bitmap_6[8] = {0x3C, 0x66, 0x60, 0x7C, 0x66, 0x66, 0x3C, 0x00};
uint8_t bitmap_7[8] = {0x7E, 0x66, 0x0C, 0x18, 0x18, 0x18, 0x18, 0x00};
uint8_t bitmap_8[8] = {0x3C, 0x66, 0x66, 0x3C, 0x66, 0x66, 0x3C, 0x00};
uint8_t bitmap_9[8] = {0x3C, 0x66, 0x66, 0x3E, 0x06, 0x66, 0x3C, 0x00};
uint8_t bitmap_empty[8] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

uint8_t* bitmaps[] = {
    bitmap_0, bitmap_1, bitmap_2, bitmap_3, bitmap_4, 
    bitmap_5, bitmap_6, bitmap_7, bitmap_8, bitmap_9
};

////////////////////////////////////////////
// spi functions
////////////////////////////////////////////

// each command to the MAX7219 is an address + data
// since we're sending in serially, we have to do it backwards
void spi_write(uint8_t addr, uint8_t data)
{
    for (int j = 7; j >= 0; j --){
        gpio_set_level(MOSI, (addr >> j) & 1);
        gpio_set_level(CLK, 1);
        gpio_set_level(CLK, 0);
    }
    for (int j = 7; j >= 0; j --){
        gpio_set_level(MOSI, (data >> j) & 1);
        gpio_set_level(CLK, 1);
        gpio_set_level(CLK, 0);
    }
    gpio_set_level(MOSI, 0);
}

// toggle CS pin
void spi_update()
{
    gpio_set_level(CS, 1);
    gpio_set_level(CS, 0);
}

////////////////////////////////////////////
// led matrix display functions
////////////////////////////////////////////

uint32_t screen_buffer [8];

void setup_display()
{
    gpio_set_direction(MOSI, GPIO_MODE_OUTPUT);
    gpio_set_direction(CS, GPIO_MODE_OUTPUT);
    gpio_set_direction(CLK, GPIO_MODE_OUTPUT);

    gpio_set_level(CS, 0);
    gpio_set_level(MOSI, 0);
    gpio_set_level(CLK, 0);

    // set up all 4 LED matrices
    for (uint8_t i = 0; i < 4; i ++) spi_write(0x0C, 0x01); // Exit shutdown mode
    spi_update();
    for (uint8_t i = 0; i < 4; i ++) spi_write(0x0B, 0x07); // Scan limit: 8 LEDs
    spi_update();
    for (uint8_t i = 0; i < 4; i ++) spi_write(0x09, 0x00); // No decode mode
    spi_update();
    for (uint8_t i = 0; i < 4; i ++) spi_write(0x0A, disp_intensity); // Intensity (brightness)
    spi_update();
    for (uint8_t i = 0; i < 4; i ++) spi_write(0x0F, 0x00); // Display test off
    spi_update();
}

// create screen buffer, but does not display
void write_tile(uint8_t* data, uint8_t tile)
{
    // tile goes from 3 to 0 from left to right
    for (uint8_t i = 0; i < 8; i ++) {
        screen_buffer[i] &= ~(0xFF << (8*tile));
        screen_buffer[i] += (((uint32_t) data[i]) << (8*tile));
    }
}

// set screen buffer to all empty
void erase_buffer()
{
    for (uint8_t i = 0; i < 4; i ++) write_tile(bitmap_empty, i);
}

uint8_t reverse_byte(uint8_t val)
{
    uint8_t ret = 0;
    for (uint8_t i = 0; i < 8; i ++) {
        ret = (ret<<1) | ((val >> i) & 1);
    }
    return ret;
}

// dispaly on the led matrix via spi
void draw_buffer()
{  
    for (uint8_t i = 0; i < 4; i ++) spi_write(0x0A, disp_intensity);
    spi_update();
    prev_disp_intensity = disp_intensity;

    // to write ot the 8x32 matrix, must load an entire row, then toggle CS 
    for (uint8_t row = 0; row < 8; row++) {
        for (uint8_t chunk = 0; chunk < 4; chunk++) {
            spi_write(row + 1, reverse_byte((screen_buffer[7 - row] >> (8 * chunk)) & 0xFF));
        }
        spi_update();
    }
}

void disp_str(char str[])
{
    for (int i = 0; str[i] != '\0'; i ++) {
        int index = 3 - i;
        if (index >= 0 && str[index] >= '0' && str[index] <= '9') {
            int num = str[index] - '0';
            write_tile(bitmaps[num], i);
        } else {
            write_tile(bitmap_empty, i);
        }
    }
}
