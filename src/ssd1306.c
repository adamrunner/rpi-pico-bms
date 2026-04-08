/**
 * SSD1306 OLED Driver for Raspberry Pi Pico
 * 
 * Implementation for 128x32 OLED via I2C
 */

#include "ssd1306.h"
#include <string.h>
#include <stdio.h>

// Screen buffer
// Pages: 4 pages of 128 bytes each for 128x32 (or 8 for 128x64)
// Each byte represents a vertical column of 8 pixels
static uint8_t ssd1306_buffer[SSD1306_WIDTH * SSD1306_HEIGHT / 8];

// Basic 5x7 Font (ASCII 32-126)
static const uint8_t font5x7[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, // SPACE
    0x00, 0x00, 0x5F, 0x00, 0x00, // !
    0x00, 0x07, 0x00, 0x07, 0x00, // "
    0x14, 0x7F, 0x14, 0x7F, 0x14, // #
    0x24, 0x2A, 0x7F, 0x2A, 0x12, // $
    0x23, 0x13, 0x08, 0x64, 0x62, // %
    0x36, 0x49, 0x55, 0x22, 0x50, // &
    0x00, 0x05, 0x03, 0x00, 0x00, // '
    0x00, 0x1C, 0x22, 0x41, 0x00, // (
    0x00, 0x41, 0x22, 0x1C, 0x00, // )
    0x14, 0x08, 0x3E, 0x08, 0x14, // *
    0x08, 0x08, 0x3E, 0x08, 0x08, // +
    0x00, 0x50, 0x30, 0x00, 0x00, // ,
    0x08, 0x08, 0x08, 0x08, 0x08, // -
    0x00, 0x60, 0x60, 0x00, 0x00, // .
    0x20, 0x10, 0x08, 0x04, 0x02, // /
    0x3E, 0x51, 0x49, 0x45, 0x3E, // 0
    0x00, 0x42, 0x7F, 0x40, 0x00, // 1
    0x42, 0x61, 0x51, 0x49, 0x46, // 2
    0x21, 0x41, 0x45, 0x4B, 0x31, // 3
    0x18, 0x14, 0x12, 0x7F, 0x10, // 4
    0x27, 0x45, 0x45, 0x45, 0x39, // 5
    0x3C, 0x4A, 0x49, 0x49, 0x30, // 6
    0x01, 0x71, 0x09, 0x05, 0x03, // 7
    0x36, 0x49, 0x49, 0x49, 0x36, // 8
    0x06, 0x49, 0x49, 0x29, 0x1E, // 9
    0x00, 0x36, 0x36, 0x00, 0x00, // :
    0x00, 0x56, 0x36, 0x00, 0x00, // ;
    0x08, 0x14, 0x22, 0x41, 0x00, // <
    0x14, 0x14, 0x14, 0x14, 0x14, // =
    0x00, 0x41, 0x22, 0x14, 0x08, // >
    0x02, 0x01, 0x51, 0x09, 0x06, // ?
    0x32, 0x49, 0x79, 0x41, 0x3E, // @
    0x7E, 0x11, 0x11, 0x11, 0x7E, // A
    0x7F, 0x49, 0x49, 0x49, 0x36, // B
    0x3E, 0x41, 0x41, 0x41, 0x22, // C
    0x7F, 0x41, 0x41, 0x22, 0x1C, // D
    0x7F, 0x49, 0x49, 0x49, 0x41, // E
    0x7F, 0x09, 0x09, 0x09, 0x01, // F
    0x3E, 0x41, 0x49, 0x49, 0x7A, // G
    0x7F, 0x08, 0x08, 0x08, 0x7F, // H
    0x00, 0x41, 0x7F, 0x41, 0x00, // I
    0x20, 0x40, 0x41, 0x3F, 0x01, // J
    0x7F, 0x08, 0x14, 0x22, 0x41, // K
    0x7F, 0x40, 0x40, 0x40, 0x40, // L
    0x7F, 0x02, 0x0C, 0x02, 0x7F, // M
    0x7F, 0x04, 0x08, 0x10, 0x7F, // N
    0x3E, 0x41, 0x41, 0x41, 0x3E, // O
    0x7F, 0x09, 0x09, 0x09, 0x06, // P
    0x3E, 0x41, 0x51, 0x21, 0x5E, // Q
    0x7F, 0x09, 0x19, 0x29, 0x46, // R
    0x46, 0x49, 0x49, 0x49, 0x31, // S
    0x01, 0x01, 0x7F, 0x01, 0x01, // T
    0x3F, 0x40, 0x40, 0x40, 0x3F, // U
    0x1F, 0x20, 0x40, 0x20, 0x1F, // V
    0x3F, 0x40, 0x38, 0x40, 0x3F, // W
    0x63, 0x14, 0x08, 0x14, 0x63, // X
    0x07, 0x08, 0x70, 0x08, 0x07, // Y
    0x61, 0x51, 0x49, 0x45, 0x43, // Z
    0x00, 0x7F, 0x41, 0x41, 0x00, // [
    0x02, 0x04, 0x08, 0x10, 0x20, // backslash
    0x00, 0x41, 0x41, 0x7F, 0x00, // ]
    0x04, 0x02, 0x01, 0x02, 0x04, // ^
    0x40, 0x40, 0x40, 0x40, 0x40, // _
    0x00, 0x01, 0x02, 0x04, 0x00, // `
    0x20, 0x54, 0x54, 0x54, 0x78, // a
    0x7F, 0x48, 0x44, 0x44, 0x38, // b
    0x38, 0x44, 0x44, 0x44, 0x20, // c
    0x38, 0x44, 0x44, 0x48, 0x7F, // d
    0x38, 0x54, 0x54, 0x54, 0x18, // e
    0x08, 0x7E, 0x09, 0x01, 0x02, // f
    0x0C, 0x52, 0x52, 0x52, 0x3E, // g
    0x7F, 0x08, 0x04, 0x04, 0x78, // h
    0x00, 0x44, 0x7D, 0x40, 0x00, // i
    0x20, 0x40, 0x44, 0x3D, 0x00, // j
    0x7F, 0x10, 0x28, 0x44, 0x00, // k
    0x00, 0x41, 0x7F, 0x40, 0x00, // l
    0x7C, 0x04, 0x18, 0x04, 0x78, // m
    0x7C, 0x08, 0x04, 0x04, 0x78, // n
    0x38, 0x44, 0x44, 0x44, 0x38, // o
    0x7C, 0x14, 0x14, 0x14, 0x08, // p
    0x08, 0x14, 0x14, 0x18, 0x7C, // q
    0x7C, 0x08, 0x04, 0x04, 0x08, // r
    0x48, 0x54, 0x54, 0x54, 0x20, // s
    0x04, 0x3F, 0x44, 0x40, 0x20, // t
    0x3C, 0x40, 0x40, 0x20, 0x7C, // u
    0x1C, 0x20, 0x40, 0x20, 0x1C, // v
    0x3C, 0x40, 0x30, 0x40, 0x3C, // w
    0x44, 0x28, 0x10, 0x28, 0x44, // x
    0x0C, 0x50, 0x50, 0x50, 0x3C, // y
    0x44, 0x64, 0x54, 0x4C, 0x44, // z
    0x08, 0x36, 0x41, 0x00, 0x00, // {
    0x00, 0x00, 0x77, 0x00, 0x00, // |
    0x00, 0x41, 0x36, 0x08, 0x00, // }
    0x08, 0x08, 0x2A, 0x1C, 0x08  // ~
};

static void ssd1306_send_cmd(uint8_t cmd) {
    uint8_t buf[2] = {0x00, cmd};
    int ret = i2c_write_blocking(SSD1306_I2C_PORT, SSD1306_I2C_ADDR, buf, 2, false);
    if (ret != 2) {
        printf("SSD1306 CMD Fail: 0x%02X (Ret: %d)\n", cmd, ret);
    }
}

void ssd1306_init_i2c(void) {
    // Initialize I2C port
    i2c_init(SSD1306_I2C_PORT, SSD1306_I2C_CLK_KHZ * 1000);
    
    // Set up pins
    gpio_set_function(SSD1306_I2C_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(SSD1306_I2C_SCL_PIN, GPIO_FUNC_I2C);
    
    // Pull-ups are usually needed on I2C
    gpio_pull_up(SSD1306_I2C_SDA_PIN);
    gpio_pull_up(SSD1306_I2C_SCL_PIN);

    // Initialize Control Pins
    gpio_init(SSD1306_PIN_DC);
    gpio_set_dir(SSD1306_PIN_DC, GPIO_OUT);
    gpio_put(SSD1306_PIN_DC, 0); // Low for Addr 0x3C (if used as SA0)

    gpio_init(SSD1306_PIN_RST);
    gpio_set_dir(SSD1306_PIN_RST, GPIO_OUT);
    gpio_put(SSD1306_PIN_RST, 1); // Default High
}

void ssd1306_reset(void) {
    // Hardware Reset Sequence
    gpio_put(SSD1306_PIN_RST, 1);
    sleep_ms(1);
    gpio_put(SSD1306_PIN_RST, 0);
    sleep_ms(10);
    gpio_put(SSD1306_PIN_RST, 1);
    sleep_ms(10);
}

void ssd1306_init(void) {
    ssd1306_init_i2c();
    ssd1306_reset();
    
    // Init sequence
    ssd1306_send_cmd(0xAE); // Display Off
    
    ssd1306_send_cmd(0xD5); // Set Display Clock Divide Ratio
    ssd1306_send_cmd(0x80); // Suggested ratio 0x80
    
    ssd1306_send_cmd(0xA8); // Set Multiplex Ratio
    ssd1306_send_cmd(SSD1306_HEIGHT - 1); // 1/32 duty (for 32 lines) or 1/64 for 64 lines
    
    ssd1306_send_cmd(0xD3); // Set Display Offset
    ssd1306_send_cmd(0x00); // No offset
    
    ssd1306_send_cmd(0x40); // Set Start Line (0)
    
    ssd1306_send_cmd(0x8D); // Charge Pump
    ssd1306_send_cmd(0x14); // Enable Charge Pump
    
    ssd1306_send_cmd(0x20); // Memory Addressing Mode
    ssd1306_send_cmd(0x00); // Horizontal Addressing Mode
    
    ssd1306_send_cmd(0xA1); // Segment Remap (Column 127 mapped to SEG0)
    
    ssd1306_send_cmd(0xC8); // COM Output Scan Direction (COM63 to COM0)
    
    ssd1306_send_cmd(0xDA); // Set COM Pins configuration
    ssd1306_send_cmd(0x02); // Sequential COM pin config for 128x32
    
    ssd1306_send_cmd(0x81); // Set Contrast Control
    ssd1306_send_cmd(0xCF);
    
    ssd1306_send_cmd(0xD9); // Set Pre-charge Period
    ssd1306_send_cmd(0xF1);
    
    ssd1306_send_cmd(0xDB); // Set VCOMH Deselect Level
    ssd1306_send_cmd(0x40);
    
    ssd1306_send_cmd(0xA4); // Resume to RAM content display
    
    ssd1306_send_cmd(0xA6); // Normal display (not inverted)
    
    ssd1306_send_cmd(0xAF); // Display On
    
    ssd1306_clear();
    ssd1306_show();
}

void ssd1306_clear(void) {
    memset(ssd1306_buffer, 0, sizeof(ssd1306_buffer));
}

void ssd1306_fill(bool on) {
    memset(ssd1306_buffer, on ? 0xFF : 0x00, sizeof(ssd1306_buffer));
}

void ssd1306_show(void) {
    // Set column address range (0-127)
    ssd1306_send_cmd(0x21);  // Set Column Address
    ssd1306_send_cmd(0);     // Start column
    ssd1306_send_cmd(SSD1306_WIDTH - 1);  // End column
    
    // Set page address range (0-3 for 32 lines, 0-7 for 64 lines)
    ssd1306_send_cmd(0x22);  // Set Page Address
    ssd1306_send_cmd(0);     // Start page
    ssd1306_send_cmd((SSD1306_HEIGHT / 8) - 1);  // End page
    
    uint8_t payload[sizeof(ssd1306_buffer) + 1];
    payload[0] = 0x40; // Data byte
    memcpy(&payload[1], ssd1306_buffer, sizeof(ssd1306_buffer));
    
    int ret = i2c_write_blocking(SSD1306_I2C_PORT, SSD1306_I2C_ADDR, payload, sizeof(payload), false);
    if (ret != sizeof(payload)) {
        printf("SSD1306 Data Fail (Ret: %d)\n", ret);
    }
}

void ssd1306_draw_pixel(int x, int y, bool on) {
    if (x < 0 || x >= SSD1306_WIDTH || y < 0 || y >= SSD1306_HEIGHT) return;
    
    // Map x, y to buffer index
    // Horizontal addressing mode: bytes go left-right, then down
    // BUT each byte is a column of 8 pixels.
    // Wait, memory addr mode 0x00 (Horizontal) means:
    // "Col address increments... after end col, page addr increments"
    // The standard map for SSD1306 libraries (like Adafruit) is:
    // buffer size = 128 * 64 / 8 = 1024 bytes.
    // x determines the column (0-127).
    // y determines the page (y/8) and bit (y%8).
    // index = x + (y/8) * 128
    
    int index = x + (y / 8) * SSD1306_WIDTH;
    uint8_t bit = 1 << (y % 8);
    
    if (on) {
        ssd1306_buffer[index] |= bit;
    } else {
        ssd1306_buffer[index] &= ~bit;
    }
}

void ssd1306_draw_char(int x, int y, char c) {
    if (c < 32 || c > 126) c = '?';
    
    int font_idx = (c - 32) * 5;
    
    for (int i = 0; i < 5; i++) {
        uint8_t line = font5x7[font_idx + i];
        for (int j = 0; j < 8; j++) {
            if (line & (1 << j)) {
                ssd1306_draw_pixel(x + i, y + j, true);
            }
        }
    }
}

void ssd1306_draw_string(int x, int y, const char *str) {
    int cur_x = x;
    while (*str) {
        ssd1306_draw_char(cur_x, y, *str);
        cur_x += 6; // 5 width + 1 spacing
        str++;
    }
}

void ssd1306_set_display(bool on) {
    ssd1306_send_cmd(on ? 0xAF : 0xAE);
}

void ssd1306_test_pattern(void) {
    ssd1306_clear();
    ssd1306_draw_string(0, 0, "Pico W Battery");
    ssd1306_draw_string(0, 12, "Monitor v1.0");
    ssd1306_draw_string(0, 24, "Initializing...");
    ssd1306_show();
}

void ssd1306_show_bms_data(float voltage, float current, int soc, float temp) {
    char buf[22];  // Max 21 chars for 128px width (128/6=21)
    
    ssd1306_clear();
    
    // Line 1: Voltage and Current
    snprintf(buf, sizeof(buf), "%.2fV  %.2fA", voltage, current);
    ssd1306_draw_string(0, 0, buf);
    
    // Line 2: SOC and Temperature  
    snprintf(buf, sizeof(buf), "SOC:%d%%  %.1fC", soc, temp);
    ssd1306_draw_string(0, 12, buf);
    
    // Line 3: Status indicator with wattage
    const char *status = "Idle";
    float power_w = 0.0f;
    if (current > 0.1f) {
        status = "Charging";
        power_w = voltage * current;
    } else if (current < -0.1f) {
        status = "Discharging";
        power_w = voltage * current;
    }
    snprintf(buf, sizeof(buf), "%s %.1fW", status, power_w);
    ssd1306_draw_string(0, 24, buf);
    
    ssd1306_show();
}

void ssd1306_show_ip_data(const char *ip_addr) {
    char buf[22];  // Max 21 chars for 128px width (128/6=21)

    ssd1306_clear();

    // Line 1: Label
    ssd1306_draw_string(0, 0, "IP Address:");

    // Line 2: IP address value
    snprintf(buf, sizeof(buf), "%s", ip_addr ? ip_addr : "No IP");
    ssd1306_draw_string(0, 12, buf);

    // Line 3: Uptime
    uint32_t uptime_s = to_ms_since_boot(get_absolute_time()) / 1000;
    uint32_t hours = uptime_s / 3600;
    uint32_t mins = (uptime_s % 3600) / 60;
    uint32_t secs = uptime_s % 60;
    snprintf(buf, sizeof(buf), "Up: %02uh %02um %02us", hours, mins, secs);
    ssd1306_draw_string(0, 24, buf);

    ssd1306_show();
}
