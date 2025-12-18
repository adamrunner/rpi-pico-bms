/**
 * Pico W U1LiFe Battery Monitor
 * 
 * WiFi-enabled web server displaying real-time battery data
 * - BMS on I2C0 (GP20=SDA, GP21=SCL)
 * - HTTP server with live updating dashboard
 */

#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/apps/httpd.h"
#include "bms.h"

// WiFi credentials (passed via CMake)
#ifndef WIFI_SSID
#define WIFI_SSID "your_ssid"
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD "your_password"
#endif

// Global sensor data
static bms_data_t bms_data = {0};
static bool bms_ok = false;
static float min_voltage = 100.0f; // Start high
static float max_voltage = 0.0f;
static float min_current = 0.0f;
static float max_current = 0.0f;
static bool first_read = true;

// SSI tag handlers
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
    "dev_name"  // 27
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
        default:
            printed = snprintf(pcInsert, iInsertLen, "?");
            break;
    }
    
    return (u16_t)printed;
}

int main() {
    stdio_init_all();
    
    printf("\n==================================\n");
    printf("Pico W Battery Monitor\n");
    printf("==================================\n\n");

    // Initialize WiFi chip
    if (cyw43_arch_init()) {
        printf("ERROR: WiFi init failed\n");
        return 1;
    }
    
    // Enable station mode
    cyw43_arch_enable_sta_mode();
    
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
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);  // LED off
    
    // Main loop
    uint32_t last_read = 0;
    bool led_state = false;
    
    while (true) {
        uint32_t now = to_ms_since_boot(get_absolute_time());
        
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
                
                printf("V: %.2fV  I: %.2fA  T: %.1fC  SOC: %d%%\n",
                       bms_data.voltage_v,
                       bms_data.current_a,
                       bms_data.temperature_c,
                       bms_data.soc_percent);
            } else {
                bms_ok = false;
                printf("BMS Read Failed\n");
            }
        }
        
        // Process network events
        cyw43_arch_poll();
        sleep_ms(10);
    }
    
    cyw43_arch_deinit();
    return 0;
}
