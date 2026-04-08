/**
 * SSD1306 OLED Driver for Raspberry Pi Pico
 * 
 * Interface: I2C
 * Resolution: 128x32
 */

#ifndef SSD1306_H
#define SSD1306_H

#include "pico/stdlib.h"
#include "hardware/i2c.h"

// Configuration
#define SSD1306_WIDTH       128
#define SSD1306_HEIGHT      32
#define SSD1306_I2C_ADDR    0x3C

// I2C Configuration for this project
// Using I2C1 on GP6 (SDA) and GP7 (SCL)
#define SSD1306_I2C_PORT    i2c1
#define SSD1306_I2C_SDA_PIN 6
#define SSD1306_I2C_SCL_PIN 7
#define SSD1306_I2C_CLK_KHZ 400

// Control Pins
#define SSD1306_PIN_DC      4  // Data/Command (or Address Select in I2C)
#define SSD1306_PIN_RST     5  // Reset

// Public Functions
void ssd1306_init(void);
void ssd1306_clear(void);
void ssd1306_show(void);
void ssd1306_draw_pixel(int x, int y, bool on);
void ssd1306_draw_char(int x, int y, char c);
void ssd1306_draw_string(int x, int y, const char *str);
void ssd1306_set_display(bool on);

// Basic drawing helpers
void ssd1306_fill(bool on);
void ssd1306_test_pattern(void);
void ssd1306_show_bms_data(float voltage, float current, int soc, float temp);
void ssd1306_show_ip_data(const char *ip_addr);

#endif // SSD1306_H
