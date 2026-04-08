/**
 * Pico W U1LiFe Battery Monitor with Charger Relay Control
 * 
 * WiFi-enabled web server displaying real-time battery data
 * - BMS on I2C0 (GP20=SDA, GP21=SCL)
 * - Charger relay on GP16
 * - HTTP server with live updating dashboard
 * - Persistent configuration in flash
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "pico/stdlib.h"
#include "hardware/timer.h"
#include "pico/cyw43_arch.h"
#include "lwip/apps/httpd.h"
#include "lwip/pbuf.h"
#include "lwip/netif.h"
#include "bms.h"
#include "relay.h"
#include "config.h"
#include "mqtt_ha.h"
#include "ssd1306.h"

// WiFi credentials (passed via CMake)
#ifndef WIFI_SSID
#define WIFI_SSID "your_ssid"
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD "your_password"
#endif

#define BUTTON_GPIO 1
#define BUTTON_DEBOUNCE_MS 200
#define OLED_SLEEP_TIMEOUT_MS 60000
#define OLED_NUM_SCREENS 2

typedef enum {
    SCREEN_BMS = 0,
    SCREEN_IP  = 1
} oled_screen_t;

static volatile bool button_wake_event = false;
static volatile uint64_t last_button_irq_us = 0;
static oled_screen_t current_screen = SCREEN_BMS;

static bool reserved_addr(uint8_t addr) {
    return (addr & 0x78) == 0 || (addr & 0x78) == 0x78;
}

// Global sensor data
static bms_data_t bms_data = {0};
static bool bms_ok = false;
static float min_voltage = 100.0f; // Start high
static float max_voltage = 0.0f;
static float min_current = 0.0f;
static float max_current = 0.0f;
static bool first_read = true;

static void button_irq_handler(uint gpio, uint32_t events) {
    if (gpio != BUTTON_GPIO || (events & GPIO_IRQ_EDGE_FALL) == 0) {
        return;
    }

    uint64_t now_us = time_us_64();
    if (now_us - last_button_irq_us < (BUTTON_DEBOUNCE_MS * 1000ULL)) {
        return;
    }

    last_button_irq_us = now_us;
    button_wake_event = true;
}

// SSI tag handlers - extended with relay tags
static const char *ssi_tags[] = {
    "volt",     // 0
    "curr",     // 1
    "temp",     // 2
    "soc",      // 3
    "rem",      // 4
    "full",     // 5
    "sn",       // 6
    "design",   // 7
    "soh",      // 8
    "cycle",    // 9
    "tte",      // 10
    "chg_v",    // 11
    "chg_i",    // 12
    "min_v",    // 13
    "max_v",    // 14
    "min_i",    // 15
    "max_i",    // 16
    "power",    // 17
    "chem",     // 18
    "avg_curr", // 19
    "max_err",  // 20
    "avg_tte",  // 21
    "avg_ttf",  // 22
    "status",   // 23
    "dvolt",    // 24
    "mfg_date", // 25
    "mfg_name", // 26
    "dev_name", // 27
    // Relay tags
    "relay",    // 28 - relay state (OPEN/CLOSED)
    "rmode",    // 29 - relay mode (0/1/2)
    "soc_lo",   // 30 - SOC low threshold
    "soc_hi",   // 31 - SOC high threshold
    "ac_pwr"    // 32 - AC power detected (0/1)
};

u16_t ssi_handler(int iIndex, char *pcInsert, int iInsertLen) {
    size_t printed = 0;
    
    switch (iIndex) {
        case 0: // volt
            printed = snprintf(pcInsert, iInsertLen, "%.2f", bms_data.voltage_v);
            break;
        case 1: // curr
            printed = snprintf(pcInsert, iInsertLen, "%.2f", bms_data.current_a);
            break;
        case 2: // temp
            printed = snprintf(pcInsert, iInsertLen, "%.1f", bms_data.temperature_c);
            break;
        case 3: // soc
            printed = snprintf(pcInsert, iInsertLen, "%d", bms_data.soc_percent);
            break;
        case 4: // rem
            printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.remaining_mah);
            break;
        case 5: // full
            printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.full_mah);
            break;
        case 6: // sn
            printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.serial_number);
            break;
        case 7: // design
            printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.design_mah);
            break;
        case 8: // soh
            if (bms_data.design_mah > 0) {
                int soh = (bms_data.full_mah * 100) / bms_data.design_mah;
                printed = snprintf(pcInsert, iInsertLen, "%d", soh);
            } else {
                printed = snprintf(pcInsert, iInsertLen, "--");
            }
            break;
        case 9: // cycle
            printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.cycle_count);
            break;
        case 10: // tte
            if (bms_data.run_time_empty == 65535) printed = snprintf(pcInsert, iInsertLen, "--");
            else printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.run_time_empty);
            break;
        case 11: // chg_v
            printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.charge_voltage_mv);
            break;
        case 12: // chg_i
            printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.charge_current_ma);
            break;
        case 13: // min_v
            printed = snprintf(pcInsert, iInsertLen, "%.2f", min_voltage);
            break;
        case 14: // max_v
            printed = snprintf(pcInsert, iInsertLen, "%.2f", max_voltage);
            break;
        case 15: // min_i
            printed = snprintf(pcInsert, iInsertLen, "%.2f", min_current);
            break;
        case 16: // max_i
            printed = snprintf(pcInsert, iInsertLen, "%.2f", max_current);
            break;
        case 17: // power
            {
                float power = bms_data.voltage_v * bms_data.current_a;
                printed = snprintf(pcInsert, iInsertLen, "%.2f", power);
            }
            break;
        case 18: // chem
            printed = snprintf(pcInsert, iInsertLen, "%s", bms_data.device_chemistry[0] ? bms_data.device_chemistry : "Unknown");
            break;
        case 19: // avg_curr
            printed = snprintf(pcInsert, iInsertLen, "%.2f", bms_data.average_current_a);
            break;
        case 20: // max_err
            printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.max_error_percent);
            break;
        case 21: // avg_tte
            if (bms_data.average_tte == 65535) printed = snprintf(pcInsert, iInsertLen, "--");
            else printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.average_tte);
            break;
        case 22: // avg_ttf
            if (bms_data.average_ttf == 65535) printed = snprintf(pcInsert, iInsertLen, "--");
            else printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.average_ttf);
            break;
        case 23: // status
            printed = snprintf(pcInsert, iInsertLen, "0x%04X", bms_data.battery_status);
            break;
        case 24: // dvolt
            printed = snprintf(pcInsert, iInsertLen, "%u", bms_data.design_voltage_mv);
            break;
        case 25: // mfg_date
            printed = snprintf(pcInsert, iInsertLen, "%04d-%02d-%02d", bms_data.mfg_year, bms_data.mfg_month, bms_data.mfg_day);
            break;
        case 26: // mfg_name
            printed = snprintf(pcInsert, iInsertLen, "%s", bms_data.mfg_name[0] ? bms_data.mfg_name : "Unknown");
            break;
        case 27: // dev_name
            printed = snprintf(pcInsert, iInsertLen, "%s", bms_data.device_name[0] ? bms_data.device_name : "Unknown");
            break;
        // Relay SSI tags
        case 28: // relay - state string
            printed = snprintf(pcInsert, iInsertLen, "%s", relay_state_str(relay_get_state()));
            break;
        case 29: // rmode - mode number
            printed = snprintf(pcInsert, iInsertLen, "%d", (int)relay_get_mode());
            break;
        case 30: // soc_lo
            printed = snprintf(pcInsert, iInsertLen, "%d", g_config.soc_low_threshold);
            break;
        case 31: // soc_hi
            printed = snprintf(pcInsert, iInsertLen, "%d", g_config.soc_high_threshold);
            break;
        case 32: // ac_pwr
            printed = snprintf(pcInsert, iInsertLen, "%d", relay_is_ac_power_present() ? 1 : 0);
            break;
        default:
            printed = snprintf(pcInsert, iInsertLen, "?");
            break;
    }
    
    return (u16_t)printed;
}

// =============================================================================
// POST Handler for Relay Control
// =============================================================================

#define POST_BUFFER_SIZE 256
static char post_buffer[POST_BUFFER_SIZE];
static uint16_t post_buffer_len = 0;

// Helper to parse URL-encoded form parameter
static bool parse_param(const char *data, const char *key, char *value, size_t value_len) {
    char search_key[32];
    snprintf(search_key, sizeof(search_key), "%s=", key);
    
    const char *start = strstr(data, search_key);
    if (!start) return false;
    
    start += strlen(search_key);
    const char *end = strchr(start, '&');
    if (!end) end = start + strlen(start);
    
    size_t len = end - start;
    if (len >= value_len) len = value_len - 1;
    
    strncpy(value, start, len);
    value[len] = '\0';
    return true;
}

// Called when POST request begins
err_t httpd_post_begin(void *connection, const char *uri, const char *http_request,
                       u16_t http_request_len, int content_len, char *response_uri,
                       u16_t response_uri_len, u8_t *post_auto_wnd) {
    
    // Only handle /relay_api
    if (strcmp(uri, "/relay_api") == 0) {
        printf("POST: relay_api, content_len=%d\n", content_len);
        post_buffer_len = 0;
        memset(post_buffer, 0, POST_BUFFER_SIZE);
        
        // Response page after POST
        snprintf(response_uri, response_uri_len, "/relay.shtml");
        return ERR_OK;
    }
    
    return ERR_VAL;  // Reject unknown POST URIs
}

// Called when POST data is received
err_t httpd_post_receive_data(void *connection, struct pbuf *p) {
    if (p != NULL) {
        // Copy data to buffer
        size_t copy_len = p->tot_len;
        if (post_buffer_len + copy_len > POST_BUFFER_SIZE - 1) {
            copy_len = POST_BUFFER_SIZE - 1 - post_buffer_len;
        }
        
        pbuf_copy_partial(p, post_buffer + post_buffer_len, copy_len, 0);
        post_buffer_len += copy_len;
        post_buffer[post_buffer_len] = '\0';
        
        pbuf_free(p);
    }
    return ERR_OK;
}

// Called when POST is finished
void httpd_post_finished(void *connection, char *response_uri, u16_t response_uri_len) {
    printf("POST finished: %s\n", post_buffer);
    
    char value[16];
    bool config_changed = false;
    
    // Check for toggle command (quick relay control)
    if (parse_param(post_buffer, "toggle", value, sizeof(value))) {
        if (strcmp(value, "on") == 0) {
            relay_set_mode(RELAY_MODE_MANUAL_ON);
            g_config.relay_mode = RELAY_MODE_MANUAL_ON;
            config_changed = true;
            printf("Toggle: Manual ON\n");
        } else if (strcmp(value, "off") == 0) {
            relay_set_mode(RELAY_MODE_MANUAL_OFF);
            g_config.relay_mode = RELAY_MODE_MANUAL_OFF;
            config_changed = true;
            printf("Toggle: Manual OFF\n");
        }
    }
    
    // Check for settings save
    if (parse_param(post_buffer, "save", value, sizeof(value))) {
        // Parse mode
        if (parse_param(post_buffer, "mode", value, sizeof(value))) {
            int mode = atoi(value);
            if (mode >= 0 && mode <= 2) {
                g_config.relay_mode = (uint8_t)mode;
                relay_set_mode((relay_mode_t)mode);
                printf("Mode set: %d\n", mode);
            }
        }
        
        // Parse SOC low threshold
        if (parse_param(post_buffer, "soc_low", value, sizeof(value))) {
            int soc = atoi(value);
            if (soc >= 10 && soc <= 90) {
                g_config.soc_low_threshold = (uint8_t)soc;
                printf("SOC low: %d%%\n", soc);
            }
        }
        
        // Parse SOC high threshold
        if (parse_param(post_buffer, "soc_high", value, sizeof(value))) {
            int soc = atoi(value);
            if (soc >= 50 && soc <= 100) {
                g_config.soc_high_threshold = (uint8_t)soc;
                printf("SOC high: %d%%\n", soc);
            }
        }
        
        config_changed = true;
    }
    
    // Save config if changed
    if (config_changed) {
        config_save();
    }
    
    // Set response URI
    snprintf(response_uri, response_uri_len, "/relay.shtml");
}

// =============================================================================
// Main Application
// =============================================================================

int main() {
    stdio_init_all();
    
    printf("\n==================================\n");
    printf("Pico W Battery Monitor + Relay\n");
    printf("==================================\n\n");

    // Initialize WiFi chip
    if (cyw43_arch_init()) {
        printf("ERROR: WiFi init failed\n");
        return 1;
    }
    
    // Enable station mode
    cyw43_arch_enable_sta_mode();
    
    // Initialize configuration (load from flash or defaults)
    printf("Loading configuration...\n");
    config_init();
    
    // Initialize relay control
    printf("Initializing relay...\n");
    relay_init();
    relay_set_mode((relay_mode_t)g_config.relay_mode);
    
    // Initialize BMS
    printf("Initializing BMS...\n");
    bms_ok = bms_init();
    if (bms_ok) {
        printf("BMS Init OK (I2C setup)\n");
    } else {
        printf("WARNING: BMS Init failed\n");
    }

    // Connect to WiFi
    printf("Connecting to WiFi: %s\n", WIFI_SSID);
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);  // LED on during connect
    
    if (cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASSWORD, CYW43_AUTH_WPA2_AES_PSK, 30000)) {
        printf("ERROR: WiFi connection failed!\n");
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
        return 1;
    }
    
    printf("WiFi connected!\n");
    printf("\n*** Web server running at: http://%s ***\n\n", 
           ip4addr_ntoa(netif_ip4_addr(netif_list)));
    
    // Start HTTP server
    httpd_init();
    http_set_ssi_handler(ssi_handler, ssi_tags, LWIP_ARRAYSIZE(ssi_tags));
    
    printf("HTTP server started\n");
    printf("Relay control page: http://%s/relay.shtml\n\n",
           ip4addr_ntoa(netif_ip4_addr(netif_list)));
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);  // LED off
    
// Initialize MQTT for Home Assistant
    printf("Initializing MQTT...\n");
    if (mqtt_ha_init()) {
        printf("MQTT init started (connecting to %s:%d)\n", MQTT_BROKER, MQTT_PORT);
    } else {
        printf("WARNING: MQTT init failed\n");
    }

    // Initialize SSD1306 OLED display
    printf("Initializing SSD1306 OLED...\n");
    ssd1306_init();
    ssd1306_test_pattern();
    printf("OLED test pattern displayed\n");

    // Initialize wake button on GP1 (active-low)
    gpio_init(BUTTON_GPIO);
    gpio_set_dir(BUTTON_GPIO, GPIO_IN);
    gpio_pull_up(BUTTON_GPIO);
    gpio_set_irq_enabled_with_callback(BUTTON_GPIO, GPIO_IRQ_EDGE_FALL, true, &button_irq_handler);

    // Main loop
    uint32_t last_read = 0;
    uint32_t last_mqtt_publish = 0;
    bool led_state = false;
    bool display_awake = true;
    uint32_t last_activity = to_ms_since_boot(get_absolute_time());
    
    while (true) {
        uint32_t now = to_ms_since_boot(get_absolute_time());

        if (button_wake_event) {
            button_wake_event = false;
            last_activity = now;
            if (!display_awake) {
                // Wake display and show BMS screen
                ssd1306_set_display(true);
                display_awake = true;
                current_screen = SCREEN_BMS;
                ssd1306_show_bms_data(bms_data.voltage_v, bms_data.current_a,
                                      bms_data.soc_percent, bms_data.temperature_c);
            } else {
                // Cycle to next screen
                current_screen = (current_screen + 1) % OLED_NUM_SCREENS;
                switch (current_screen) {
                    case SCREEN_BMS:
                        ssd1306_show_bms_data(bms_data.voltage_v, bms_data.current_a,
                                              bms_data.soc_percent, bms_data.temperature_c);
                        break;
                    case SCREEN_IP:
                        ssd1306_show_ip_data(ip4addr_ntoa(netif_ip4_addr(netif_list)));
                        break;
                }
            }
        }

        if (display_awake && (now - last_activity >= OLED_SLEEP_TIMEOUT_MS)) {
            ssd1306_set_display(false);
            display_awake = false;
        }
        
        // Read sensor every 2 seconds
        if (now - last_read >= 2000) {
            last_read = now;
            
            // Toggle LED to show activity
            led_state = !led_state;
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led_state);
            
            // Re-init attempt (lightweight)
            if (!bms_ok) {
                 bms_ok = bms_init();
            }
            
            // Read BMS data
            if (bms_read_data(&bms_data)) {
                bms_ok = true;
                
                // Track Min/Max
                if (first_read) {
                    min_voltage = bms_data.voltage_v;
                    max_voltage = bms_data.voltage_v;
                    min_current = bms_data.current_a;
                    max_current = bms_data.current_a;
                    first_read = false;
                } else {
                    if (bms_data.voltage_v < min_voltage) min_voltage = bms_data.voltage_v;
                    if (bms_data.voltage_v > max_voltage) max_voltage = bms_data.voltage_v;
                    if (bms_data.current_a < min_current) min_current = bms_data.current_a;
                    if (bms_data.current_a > max_current) max_current = bms_data.current_a;
                }
                
                // Update relay auto logic
                relay_update_auto(bms_data.soc_percent, bms_data.current_a,
                                  g_config.soc_low_threshold, g_config.soc_high_threshold);
                
                // Update OLED display with current data for active screen
                if (display_awake) {
                    switch (current_screen) {
                        case SCREEN_BMS:
                            ssd1306_show_bms_data(bms_data.voltage_v, bms_data.current_a,
                                                  bms_data.soc_percent, bms_data.temperature_c);
                            break;
                        case SCREEN_IP:
                            ssd1306_show_ip_data(ip4addr_ntoa(netif_ip4_addr(netif_list)));
                            break;
                    }
                }
                
                // printf("V: %.2fV  I: %.2fA  T: %.1fC  SOC: %d%%  Relay: %s  AC_GPIO14: %d\n",
                //        bms_data.voltage_v,
                //        bms_data.current_a,
                //        bms_data.temperature_c,
                //        bms_data.soc_percent,
                //        relay_state_str(relay_get_state()),
                //        relay_is_ac_power_present() ? 1 : 0);
            } else {
                bms_ok = false;
                printf("BMS Read Failed\n");
            }
        }
        
        // Publish to MQTT every 5 seconds OR if forced by command
        if (bms_ok && ((now - last_mqtt_publish >= MQTT_UPDATE_INTERVAL_MS) || g_mqtt_force_update)) {
            g_mqtt_force_update = false; // Consumed
            last_mqtt_publish = now;
            mqtt_ha_publish_state(&bms_data,
                                  relay_get_state(),
                                  relay_get_mode(),
                                  relay_is_ac_power_present(),
                                  g_config.soc_low_threshold,
                                  g_config.soc_high_threshold,
                                  min_voltage, max_voltage,
                                  min_current, max_current);
        }
        
        // Poll MQTT (handles reconnection, incoming commands)
        mqtt_ha_poll();
        
        // Process network events
        cyw43_arch_poll();
        sleep_ms(10);
    }
    
    cyw43_arch_deinit();
    return 0;
}
