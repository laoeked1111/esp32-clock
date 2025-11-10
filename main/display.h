#include <stdio.h>
#include <stdint.h>
#include <time.h>
#include <sys/time.h>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// set spi pins
#define MOSI GPIO_NUM_23
#define CS GPIO_NUM_5
#define CLK GPIO_NUM_18

#define LED_INTENSITY 0 // intensity can range from 0 to 15

// bitmap patterns
// bitmap patterns from https://wiki.cdot.senecapolytechnic.ca/wiki/8x8_Bitmap_Patterns_for_Digits

uint8_t bitmap_0[8] = {
    0b00111100,
    0b01100110,
    0b01101110,
    0b01110110,
    0b01100110,
    0b01100110,
    0b00111100,
    0b00000000,
};

uint8_t bitmap_1[8] = {
    0b00011000,
    0b00011000,
    0b00111000,
    0b00011000,
    0b00011000,
    0b00011000,
    0b01111110,
    0b00000000,
};

uint8_t bitmap_2[8] = {
    0b00111100,
    0b01100110,
    0b00000110,
    0b00001100,
    0b00110000,
    0b01100000,
    0b01111110,
    0b00000000,
};

uint8_t bitmap_3[8] = {
    0b00111100,
    0b01100110,
    0b00000110,
    0b00011100,
    0b00000110,
    0b01100110,
    0b00111100,
    0b00000000,
};

uint8_t bitmap_4[8] = {
    0b00000110,
    0b00001110,
    0b00011110,
    0b01100110,
    0b01111111,
    0b00000110,
    0b00000110,
    0b00000000,
};

uint8_t bitmap_5[8] = {
    0b01111110,
    0b01100000,
    0b01111100,
    0b00000110,
    0b00000110,
    0b01100110,
    0b00111100,
    0b00000000,
};

uint8_t bitmap_6[8] = {
    0b00111100,
    0b01100110,
    0b01100000,
    0b01111100,
    0b01100110,
    0b01100110,
    0b00111100,
    0b00000000,
};

uint8_t bitmap_7[8] = {
    0b01111110,
    0b01100110,
    0b00001100,
    0b00011000,
    0b00011000,
    0b00011000,
    0b00011000,
    0b00000000,
};

uint8_t bitmap_8[8] = {
    0b00111100,
    0b01100110,
    0b01100110,
    0b00111100,
    0b01100110,
    0b01100110,
    0b00111100,
    0b00000000,
};

uint8_t bitmap_9[8] = {
    0b00111100,
    0b01100110,
    0b01100110,
    0b00111110,
    0b00000110,
    0b01100110,
    0b00111100,
    0b00000000,
};

uint8_t bitmap_empty[8] = {
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
};

void spi_write(uint8_t addr, uint8_t data)
{
    // each command to the MAX7219 is an address + data
    // since we're sending in serially, we have to do it backwards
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

void spi_update()
{
    gpio_set_level(CS, 1);
    gpio_set_level(CS, 0);
}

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
    for (uint8_t i = 0; i < 4; i ++) spi_write(0x0A, LED_INTENSITY); // Intensity (brightness)
    spi_update();
    for (uint8_t i = 0; i < 4; i ++) spi_write(0x0F, 0x00); // Display test off
    spi_update();
}

uint32_t screen_buffer [8];

void erase_buffer()
{
    for (uint8_t i = 0; i < 8; i ++) {
        screen_buffer[i] = 0;
    }
}

uint8_t reverse_byte(uint8_t val)
{
    uint8_t ret = 0;
    for (uint8_t i = 0; i < 8; i++) {
        ret = (ret<<1) | ((val >> i) & 1);
    }
    return ret;
}

void draw_buffer()
{
    // to write ot the 8x32 matrix, must load an entire row, then toggle CS 
    for (uint8_t row = 0; row < 8; row++) {
        for (uint8_t chunk = 0; chunk < 4; chunk++) {
            spi_write(row + 1, reverse_byte((screen_buffer[7 - row] >> (8 * chunk)) & 0xFF));
        }
        spi_update();
    }
}