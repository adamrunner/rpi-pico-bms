/**
 * MQTT Home Assistant Integration Module
 * 
 * Implements MQTT connectivity with Home Assistant auto-discovery.
 * Uses lwIP MQTT client for Pico W WiFi.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/apps/mqtt.h"
#include "lwip/dns.h"
#include "mqtt_ha.h"
#include "relay.h"
#include "config.h"

// =============================================================================
// Private State
// =============================================================================

static mqtt_client_t *mqtt_client = NULL;
static mqtt_state_t mqtt_state = MQTT_STATE_DISCONNECTED;
static char device_id[16] = {0};  // MAC-based ID
static ip_addr_t broker_ip;
static bool broker_ip_resolved = false;
static bool connecting_in_progress = false;  // Prevent duplicate connect calls
static uint32_t last_reconnect_attempt = 0;
static uint32_t reconnect_interval_ms = 5000;
static bool discovery_published = false;
bool g_mqtt_force_update = false;

// Discovery State Machine
typedef enum {
    DISCO_STATE_IDLE = 0,
    DISCO_STATE_VOLTAGE,
    DISCO_STATE_CURRENT,
    DISCO_STATE_POWER,
    DISCO_STATE_SOC,
    DISCO_STATE_TEMP,
    DISCO_STATE_REM_CAP,
    DISCO_STATE_FULL_CAP,
    DISCO_STATE_SOH,
    DISCO_STATE_CYCLE,
    DISCO_STATE_TTE,
    DISCO_STATE_TTF,
    DISCO_STATE_AC_PWR,
    DISCO_STATE_DES_CAP,
    DISCO_STATE_DES_VOLT,
    DISCO_STATE_CHEM,
    DISCO_STATE_CHG_VOLT,
    DISCO_STATE_CHG_CURR,
    DISCO_STATE_STATUS,
    DISCO_STATE_MAX_ERR,
    DISCO_STATE_SERIAL,
    DISCO_STATE_MFG,
    DISCO_STATE_DEV_NAME,
    DISCO_STATE_MFG_DATE,
    DISCO_STATE_AVG_CURR,
    DISCO_STATE_MIN_VOLT,
    DISCO_STATE_MAX_VOLT,
    DISCO_STATE_MIN_CURR,
    DISCO_STATE_MAX_CURR,
    DISCO_STATE_RELAY,
    DISCO_STATE_CHG_SW,
    DISCO_STATE_MODE,
    DISCO_STATE_SOC_LO,
    DISCO_STATE_SOC_HI,
    DISCO_STATE_SUB_RELAY,
    DISCO_STATE_SUB_MODE,
    DISCO_STATE_SUB_SOC_LO,
    DISCO_STATE_SUB_SOC_HI,
    DISCO_STATE_DONE
} disco_state_t;

static disco_state_t disco_state = DISCO_STATE_IDLE;
static uint32_t last_disco_step = 0;
#define DISCO_INTERVAL_MS 200 // 200ms between messages

// Buffer for building JSON payloads
#define JSON_BUFFER_SIZE 2048
static char json_buffer[JSON_BUFFER_SIZE];

// Topic buffer
#define TOPIC_BUFFER_SIZE 128
static char topic_buffer[TOPIC_BUFFER_SIZE];

// =============================================================================
// Forward Declarations
// =============================================================================

static void mqtt_connection_cb(mqtt_client_t *client, void *arg, mqtt_connection_status_t status);
static void mqtt_incoming_publish_cb(void *arg, const char *topic, u32_t tot_len);
static void mqtt_incoming_data_cb(void *arg, const u8_t *data, u16_t len, u8_t flags);
static void mqtt_pub_request_cb(void *arg, err_t result);
static void mqtt_sub_request_cb(void *arg, err_t result);
static void dns_found_cb(const char *name, const ip_addr_t *ipaddr, void *arg);
static bool mqtt_connect(void);
static bool publish_discovery_sensor(const char *name, const char *id, const char *unit,
                                     const char *device_class, const char *value_template,
                                     int precision, bool diagnostic);
static bool publish_discovery_binary_sensor(const char *name, const char *id,
                                            const char *device_class, const char *value_template,
                                            bool diagnostic);
static bool publish_discovery_switch(const char *name, const char *id, 
                                     const char *command_topic, const char *value_template);
static bool publish_discovery_select(const char *name, const char *id,
                                     const char *command_topic, const char *value_template,
                                     const char *options);
static bool publish_discovery_number(const char *name, const char *id,
                                     const char *command_topic, const char *value_template,
                                     int min_val, int max_val, const char *unit);

// =============================================================================
// Command handling buffer
// =============================================================================

static char incoming_topic[TOPIC_BUFFER_SIZE];
static char incoming_data[64];
static uint16_t incoming_data_len = 0;

// =============================================================================
// Public API
// =============================================================================

const char* mqtt_ha_get_device_id(void) {
    return device_id;
}

bool mqtt_ha_init(void) {
    printf("MQTT: Initializing...\n");
    
    // Generate device ID from MAC address
    uint8_t mac[6];
    cyw43_wifi_get_mac(&cyw43_state, CYW43_ITF_STA, mac);
    snprintf(device_id, sizeof(device_id), "%02x%02x%02x%02x%02x%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    printf("MQTT: Device ID: %s\n", device_id);
    
    // Create MQTT client
    mqtt_client = mqtt_client_new();
    if (!mqtt_client) {
        printf("MQTT: Failed to create client\n");
        mqtt_state = MQTT_STATE_ERROR;
        return false;
    }
    
    // Start DNS resolution for broker
    printf("MQTT: Resolving broker: %s\n", MQTT_BROKER);
    err_t err = dns_gethostbyname(MQTT_BROKER, &broker_ip, dns_found_cb, NULL);
    
    if (err == ERR_OK) {
        // Already cached/resolved
        broker_ip_resolved = true;
        printf("MQTT: Broker IP (cached): %s\n", ipaddr_ntoa(&broker_ip));
        return mqtt_connect();
    } else if (err == ERR_INPROGRESS) {
        printf("MQTT: DNS lookup in progress...\n");
        mqtt_state = MQTT_STATE_CONNECTING;
        return true;
    } else {
        printf("MQTT: DNS lookup failed: %d\n", err);
        mqtt_state = MQTT_STATE_ERROR;
        return false;
    }
}

mqtt_state_t mqtt_ha_get_state(void) {
    return mqtt_state;
}

bool mqtt_ha_is_connected(void) {
    return mqtt_state == MQTT_STATE_CONNECTED && 
           mqtt_client && 
           mqtt_client_is_connected(mqtt_client);
}

// Helper to process one discovery step
static void process_discovery_step(void) {
    if (!mqtt_ha_is_connected()) return;
    
    char cmd_topic[128]; // Local buffer for command topics to avoid overwrite by helpers
    
    printf("MQTT: Processing discovery step %d\n", disco_state);
    
    // Macro to check result and return (retry) if failed
    #define PUB_CHECK(x) if (!(x)) return

    switch (disco_state) {
        case DISCO_STATE_VOLTAGE:
            PUB_CHECK(publish_discovery_sensor("Voltage", "voltage", "V", "voltage", "{{ value_json.voltage }}", 2, false));
            break;
        case DISCO_STATE_CURRENT:
            PUB_CHECK(publish_discovery_sensor("Current", "current", "A", "current", "{{ value_json.current }}", 2, false));
            break;
        case DISCO_STATE_POWER:
            PUB_CHECK(publish_discovery_sensor("Power", "power", "W", "power", "{{ value_json.power }}", 2, false));
            break;
        case DISCO_STATE_SOC:
            PUB_CHECK(publish_discovery_sensor("State of Charge", "soc", "%", "battery", "{{ value_json.soc }}", 0, false));
            break;
        case DISCO_STATE_TEMP:
            PUB_CHECK(publish_discovery_sensor("Temperature", "temperature", "°C", "temperature", "{{ value_json.temperature }}", 1, false));
            break;
        case DISCO_STATE_REM_CAP:
            PUB_CHECK(publish_discovery_sensor("Remaining Capacity", "remaining_capacity", "mAh", NULL, "{{ value_json.remaining_mah }}", 0, false));
            break;
        case DISCO_STATE_FULL_CAP:
            PUB_CHECK(publish_discovery_sensor("Full Capacity", "full_capacity", "mAh", NULL, "{{ value_json.full_mah }}", 0, false));
            break;
        case DISCO_STATE_SOH:
            PUB_CHECK(publish_discovery_sensor("State of Health", "soh", "%", NULL, "{{ value_json.soh }}", 0, false));
            break;
        case DISCO_STATE_CYCLE:
            PUB_CHECK(publish_discovery_sensor("Cycle Count", "cycle_count", "cycles", NULL, "{{ value_json.cycle_count }}", 0, false));
            break;
        case DISCO_STATE_TTE:
            PUB_CHECK(publish_discovery_sensor("Time to Empty", "time_to_empty", "min", "duration", "{{ value_json.tte }}", 0, false));
            break;
        case DISCO_STATE_TTF:
            PUB_CHECK(publish_discovery_sensor("Time to Full", "time_to_full", "min", "duration", "{{ value_json.ttf }}", 0, false));
            break;
        case DISCO_STATE_AC_PWR:
            PUB_CHECK(publish_discovery_binary_sensor("AC Power", "ac_power", "plug", "{{ 'ON' if value_json.ac_power else 'OFF' }}", false));
            break;
        case DISCO_STATE_DES_CAP:
            PUB_CHECK(publish_discovery_sensor("Design Capacity", "design_capacity", "mAh", NULL, "{{ value_json.design_mah }}", 0, true));
            break;
        case DISCO_STATE_DES_VOLT:
            PUB_CHECK(publish_discovery_sensor("Design Voltage", "design_voltage", "mV", NULL, "{{ value_json.design_voltage_mv }}", 0, true));
            break;
        case DISCO_STATE_CHEM:
            PUB_CHECK(publish_discovery_sensor("Chemistry", "chemistry", NULL, NULL, "{{ value_json.chemistry }}", -1, true));
            break;
        case DISCO_STATE_CHG_VOLT:
            PUB_CHECK(publish_discovery_sensor("Charge Voltage", "charge_voltage", "mV", NULL, "{{ value_json.charge_voltage_mv }}", 0, true));
            break;
        case DISCO_STATE_CHG_CURR:
            PUB_CHECK(publish_discovery_sensor("Charge Current", "charge_current", "mA", NULL, "{{ value_json.charge_current_ma }}", 0, true));
            break;
        case DISCO_STATE_STATUS:
            PUB_CHECK(publish_discovery_sensor("Battery Status", "battery_status", NULL, NULL, "{{ value_json.battery_status }}", -1, true));
            break;
        case DISCO_STATE_MAX_ERR:
            PUB_CHECK(publish_discovery_sensor("Max Error", "max_error", "%", NULL, "{{ value_json.max_error }}", 0, true));
            break;
        case DISCO_STATE_SERIAL:
            PUB_CHECK(publish_discovery_sensor("Serial Number", "serial_number", NULL, NULL, "{{ value_json.serial_number }}", -1, true));
            break;
        case DISCO_STATE_MFG:
            PUB_CHECK(publish_discovery_sensor("Manufacturer", "manufacturer", NULL, NULL, "{{ value_json.manufacturer }}", -1, true));
            break;
        case DISCO_STATE_DEV_NAME:
            PUB_CHECK(publish_discovery_sensor("Device Name", "device_name", NULL, NULL, "{{ value_json.device_name }}", -1, true));
            break;
        case DISCO_STATE_MFG_DATE:
            PUB_CHECK(publish_discovery_sensor("Manufacture Date", "manufacture_date", NULL, NULL, "{{ value_json.manufacture_date }}", -1, true));
            break;
        case DISCO_STATE_AVG_CURR:
            PUB_CHECK(publish_discovery_sensor("Average Current", "average_current", "A", "current", "{{ value_json.average_current }}", 2, true));
            break;
        case DISCO_STATE_MIN_VOLT:
            PUB_CHECK(publish_discovery_sensor("Min Voltage", "min_voltage", "V", "voltage", "{{ value_json.min_voltage }}", 2, true));
            break;
        case DISCO_STATE_MAX_VOLT:
            PUB_CHECK(publish_discovery_sensor("Max Voltage", "max_voltage", "V", "voltage", "{{ value_json.max_voltage }}", 2, true));
            break;
        case DISCO_STATE_MIN_CURR:
            PUB_CHECK(publish_discovery_sensor("Min Current", "min_current", "A", "current", "{{ value_json.min_current }}", 2, true));
            break;
        case DISCO_STATE_MAX_CURR:
            PUB_CHECK(publish_discovery_sensor("Max Current", "max_current", "A", "current", "{{ value_json.max_current }}", 2, true));
            break;
        case DISCO_STATE_RELAY:
            PUB_CHECK(publish_discovery_binary_sensor("Relay State", "relay_state", "power", "{{ 'ON' if value_json.relay_state else 'OFF' }}", false));
            break;
        case DISCO_STATE_CHG_SW:
            snprintf(cmd_topic, sizeof(cmd_topic), "%s/%s/relay/set", MQTT_STATE_PREFIX, device_id);
            PUB_CHECK(publish_discovery_switch("Charger", "charger_switch", cmd_topic, "{{ 'ON' if value_json.relay_state else 'OFF' }}"));
            break;
        case DISCO_STATE_MODE:
            snprintf(cmd_topic, sizeof(cmd_topic), "%s/%s/relay_mode/set", MQTT_STATE_PREFIX, device_id);
            PUB_CHECK(publish_discovery_select("Relay Mode", "relay_mode", cmd_topic, "{{ value_json.relay_mode }}", "[\"auto\", \"manual_on\", \"manual_off\"]"));
            break;
        case DISCO_STATE_SOC_LO:
            snprintf(cmd_topic, sizeof(cmd_topic), "%s/%s/soc_low/set", MQTT_STATE_PREFIX, device_id);
            PUB_CHECK(publish_discovery_number("SOC Low Threshold", "soc_low", cmd_topic, "{{ value_json.soc_low }}", 10, 90, "%"));
            break;
        case DISCO_STATE_SOC_HI:
            snprintf(cmd_topic, sizeof(cmd_topic), "%s/%s/soc_high/set", MQTT_STATE_PREFIX, device_id);
            PUB_CHECK(publish_discovery_number("SOC High Threshold", "soc_high", cmd_topic, "{{ value_json.soc_high }}", 50, 100, "%"));
            break;
        case DISCO_STATE_SUB_RELAY:
            snprintf(topic_buffer, sizeof(topic_buffer), "%s/%s/relay/set", MQTT_STATE_PREFIX, device_id);
            // printf("MQTT: Subscribing to %s\n", topic_buffer);
            if (mqtt_subscribe(mqtt_client, topic_buffer, 1, mqtt_sub_request_cb, NULL) != ERR_OK) return;
            break;
        case DISCO_STATE_SUB_MODE:
            snprintf(topic_buffer, sizeof(topic_buffer), "%s/%s/relay_mode/set", MQTT_STATE_PREFIX, device_id);
            // printf("MQTT: Subscribing to %s\n", topic_buffer);
            if (mqtt_subscribe(mqtt_client, topic_buffer, 1, mqtt_sub_request_cb, NULL) != ERR_OK) return;
            break;
        case DISCO_STATE_SUB_SOC_LO:
            snprintf(topic_buffer, sizeof(topic_buffer), "%s/%s/soc_low/set", MQTT_STATE_PREFIX, device_id);
            // printf("MQTT: Subscribing to %s\n", topic_buffer);
            if (mqtt_subscribe(mqtt_client, topic_buffer, 1, mqtt_sub_request_cb, NULL) != ERR_OK) return;
            break;
        case DISCO_STATE_SUB_SOC_HI:
            snprintf(topic_buffer, sizeof(topic_buffer), "%s/%s/soc_high/set", MQTT_STATE_PREFIX, device_id);
            // printf("MQTT: Subscribing to %s\n", topic_buffer);
            if (mqtt_subscribe(mqtt_client, topic_buffer, 1, mqtt_sub_request_cb, NULL) != ERR_OK) return;
            break;
        default:
            break;
    }
    
    // Advance state
    disco_state++;
    if (disco_state >= DISCO_STATE_DONE) {
        printf("MQTT: Discovery complete\n");
    }
}

void mqtt_ha_poll(void) {
    uint32_t now = to_ms_since_boot(get_absolute_time());
    
    // Handle DNS resolution completing - only connect if not already connecting
    if (broker_ip_resolved && mqtt_state == MQTT_STATE_CONNECTING && 
        !connecting_in_progress && !mqtt_client_is_connected(mqtt_client)) {
        mqtt_connect();
    }
    
    // Handle reconnection
    if (mqtt_state == MQTT_STATE_DISCONNECTED || mqtt_state == MQTT_STATE_ERROR) {
        if (now - last_reconnect_attempt >= reconnect_interval_ms) {
            last_reconnect_attempt = now;
            printf("MQTT: Attempting reconnection...\n");
            if (broker_ip_resolved) {
                mqtt_connect();
            } else {
                // Re-attempt DNS
                err_t err = dns_gethostbyname(MQTT_BROKER, &broker_ip, dns_found_cb, NULL);
                if (err == ERR_OK) {
                    broker_ip_resolved = true;
                    mqtt_connect();
                }
            }
        }
    }
    
    // Process discovery state machine
    if (mqtt_ha_is_connected() && disco_state != DISCO_STATE_IDLE && disco_state != DISCO_STATE_DONE) {
        if (now - last_disco_step >= DISCO_INTERVAL_MS) {
            last_disco_step = now;
            process_discovery_step();
        }
    }
    
    // Start discovery if needed
    if (mqtt_ha_is_connected() && !discovery_published && disco_state == DISCO_STATE_IDLE) {
        mqtt_ha_publish_discovery();
        discovery_published = true;
    }
}

bool mqtt_ha_publish_discovery(void) {
    if (!mqtt_ha_is_connected()) {
        return false;
    }
    
    // Only start if idle
    if (disco_state == DISCO_STATE_IDLE) {
        printf("MQTT: Starting Home Assistant discovery...\n");
        disco_state = DISCO_STATE_VOLTAGE;  // Start with first state
        last_disco_step = 0; // Trigger immediately
        return true;
    }
    
    return false;
}

// Helper to sanitize strings for JSON
static void sanitize_json_string(char *dst, const char *src, size_t n) {
    size_t j = 0;
    for (size_t i = 0; src[i] && j < n - 1; i++) {
        // Allow printable ASCII, skip quotes and backslashes to avoid breaking JSON
        if (src[i] >= 32 && src[i] <= 126 && src[i] != '"' && src[i] != '\\') {
            dst[j++] = src[i];
        }
    }
    dst[j] = 0;
}

bool mqtt_ha_publish_state(const bms_data_t *bms, 
                           int relay_state, int relay_mode,
                           bool ac_power, uint8_t soc_low, uint8_t soc_high,
                           float min_voltage, float max_voltage,
                           float min_current, float max_current) {
    if (!mqtt_ha_is_connected()) {
        return false;
    }
    
    // Calculate derived values
    float power = bms->voltage_v * bms->current_a;
    int soh = (bms->design_mah > 0) ? (bms->full_mah * 100) / bms->design_mah : 0;
    
    // Convert relay mode to string
    const char *mode_str = "auto";
    if (relay_mode == 1) mode_str = "manual_on";
    else if (relay_mode == 2) mode_str = "manual_off";
    
    // Sanitize strings to ensure valid JSON (remove control chars, quotes, etc.)
    char chem_clean[32];
    char mfg_clean[32];
    char dev_clean[32];
    char mode_clean[16];
    
    sanitize_json_string(chem_clean, bms->device_chemistry, sizeof(chem_clean));
    sanitize_json_string(mfg_clean, bms->mfg_name, sizeof(mfg_clean));
    sanitize_json_string(dev_clean, bms->device_name, sizeof(dev_clean));
    sanitize_json_string(mode_clean, mode_str, sizeof(mode_clean));
    
    // Build JSON payload
    int len = snprintf(json_buffer, sizeof(json_buffer),
        "{"
        "\"voltage\":%.2f,"
        "\"current\":%.2f,"
        "\"power\":%.2f,"
        "\"soc\":%d,"
        "\"temperature\":%.1f,"
        "\"remaining_mah\":%u,"
        "\"full_mah\":%u,"
        "\"soh\":%d,"
        "\"cycle_count\":%u,"
        "\"tte\":%u,"
        "\"ttf\":%u,"
        "\"ac_power\":%s,"
        "\"design_mah\":%u,"
        "\"design_voltage_mv\":%u,"
        "\"chemistry\":\"%s\","
        "\"charge_voltage_mv\":%u,"
        "\"charge_current_ma\":%u,"
        "\"battery_status\":\"0x%04X\","
        "\"max_error\":%u,"
        "\"serial_number\":%u,"
        "\"manufacturer\":\"%s\","
        "\"device_name\":\"%s\","
        "\"manufacture_date\":\"%04d-%02d-%02d\","
        "\"average_current\":%.2f,"
        "\"relay_state\":%d,"
        "\"relay_mode\":\"%s\","
        "\"soc_low\":%u,"
        "\"soc_high\":%u,"
        "\"min_voltage\":%.2f,"
        "\"max_voltage\":%.2f,"
        "\"min_current\":%.2f,"
        "\"max_current\":%.2f"
        "}",
        bms->voltage_v,
        bms->current_a,
        power,
        bms->soc_percent,
        bms->temperature_c,
        bms->remaining_mah,
        bms->full_mah,
        soh,
        bms->cycle_count,
        (bms->average_tte == 65535) ? 0 : bms->average_tte,
        (bms->average_ttf == 65535) ? 0 : bms->average_ttf,
        ac_power ? "true" : "false",
        bms->design_mah,
        bms->design_voltage_mv,
        chem_clean[0] ? chem_clean : "Unknown",
        bms->charge_voltage_mv,
        bms->charge_current_ma,
        bms->battery_status,
        bms->max_error_percent,
        bms->serial_number,
        mfg_clean[0] ? mfg_clean : "Unknown",
        dev_clean[0] ? dev_clean : "Unknown",
        bms->mfg_year, bms->mfg_month, bms->mfg_day,
        bms->average_current_a,
        relay_state,
        mode_clean,
        soc_low,
        soc_high,
        min_voltage, max_voltage,
        min_current, max_current
    );
    
    // Publish state
    snprintf(topic_buffer, sizeof(topic_buffer), "%s/%s/state",
             MQTT_STATE_PREFIX, device_id);
    
    // printf("MQTT PUB: Topic: %s\nPayload: %s\n", topic_buffer, json_buffer);
    err_t err = mqtt_publish(mqtt_client, topic_buffer, json_buffer, len,
                             1, 1, mqtt_pub_request_cb, NULL);  // QoS 1, retain
    
    return err == ERR_OK;
}

// =============================================================================
// Private Functions - MQTT Callbacks
// =============================================================================

static void dns_found_cb(const char *name, const ip_addr_t *ipaddr, void *arg) {
    if (ipaddr) {
        broker_ip = *ipaddr;
        broker_ip_resolved = true;
        printf("MQTT: DNS resolved: %s -> %s\n", name, ipaddr_ntoa(ipaddr));
    } else {
        printf("MQTT: DNS resolution failed for %s\n", name);
        mqtt_state = MQTT_STATE_ERROR;
    }
}

static bool mqtt_connect(void) {
    if (!broker_ip_resolved) {
        return false;
    }
    
    // Prevent duplicate connection attempts
    if (connecting_in_progress) {
        return true;  // Already connecting
    }
    connecting_in_progress = true;
    
    struct mqtt_connect_client_info_t ci;
    memset(&ci, 0, sizeof(ci));
    
    // Client ID
    static char client_id[32];
    snprintf(client_id, sizeof(client_id), "pico_bms_%s", device_id);
    ci.client_id = client_id;
    
    // Authentication
    if (strlen(MQTT_USER) > 0) {
        ci.client_user = MQTT_USER;
        ci.client_pass = MQTT_PASSWORD;
    }
    
    // Last Will and Testament (LWT) for availability
    static char lwt_topic[64];
    snprintf(lwt_topic, sizeof(lwt_topic), "%s/%s/status", MQTT_STATE_PREFIX, device_id);
    ci.will_topic = lwt_topic;
    ci.will_msg = "offline";
    ci.will_qos = 1;
    ci.will_retain = 1;
    
    ci.keep_alive = 60;
    
    printf("MQTT: Connecting to %s:%d as %s...\n", 
           ipaddr_ntoa(&broker_ip), MQTT_PORT, client_id);
    
    mqtt_state = MQTT_STATE_CONNECTING;
    
    // Set callbacks
    mqtt_set_inpub_callback(mqtt_client, mqtt_incoming_publish_cb, 
                            mqtt_incoming_data_cb, NULL);
    
    err_t err = mqtt_client_connect(mqtt_client, &broker_ip, MQTT_PORT,
                                    mqtt_connection_cb, NULL, &ci);
    
    if (err != ERR_OK) {
        printf("MQTT: Connection failed: %d\n", err);
        mqtt_state = MQTT_STATE_ERROR;
        connecting_in_progress = false;
        return false;
    }
    
    return true;
}

static void mqtt_connection_cb(mqtt_client_t *client, void *arg, 
                               mqtt_connection_status_t status) {
    connecting_in_progress = false;  // Connection attempt complete
    
    if (status == MQTT_CONNECT_ACCEPTED) {
        printf("MQTT: Connected!\n");
        mqtt_state = MQTT_STATE_CONNECTED;
        discovery_published = false;  // Will trigger re-publish
        
        // Publish online status
        snprintf(topic_buffer, sizeof(topic_buffer), "%s/%s/status",
                 MQTT_STATE_PREFIX, device_id);
        printf("MQTT PUB: Topic: %s Payload: online\n", topic_buffer);
        err_t err = mqtt_publish(client, topic_buffer, "online", 6, 1, 1, NULL, NULL);
        if (err != ERR_OK) {
            printf("MQTT PUB FAILED (Status): %d\n", err);
        }
        
    } else {
        printf("MQTT: Connection failed with status: %d\n", status);
        mqtt_state = MQTT_STATE_DISCONNECTED;
    }
}

static void mqtt_incoming_publish_cb(void *arg, const char *topic, u32_t tot_len) {
    strncpy(incoming_topic, topic, sizeof(incoming_topic) - 1);
    incoming_topic[sizeof(incoming_topic) - 1] = '\0';
    printf("MQTT CMD: Topic %s\n", incoming_topic);
    incoming_data_len = 0;
}

static void mqtt_incoming_data_cb(void *arg, const u8_t *data, u16_t len, u8_t flags) {
    // Accumulate data
    if (incoming_data_len + len < sizeof(incoming_data)) {
        memcpy(incoming_data + incoming_data_len, data, len);
        incoming_data_len += len;
    }
    
    // Last fragment
    if (flags & MQTT_DATA_FLAG_LAST) {
        incoming_data[incoming_data_len] = '\0';
        printf("MQTT: Received [%s]: %s\n", incoming_topic, incoming_data);
        
        // Parse topic to find command
        // Expected: pico_bms/<device_id>/<entity>/set
        char *entity = strrchr(incoming_topic, '/');
        if (entity && strcmp(entity, "/set") == 0) {
            // Find entity name before /set
            *entity = '\0';  // Terminate at /set
            entity = strrchr(incoming_topic, '/');
            if (entity) {
                entity++;  // Skip '/'
                
                if (strcmp(entity, "relay") == 0) {
                    // ON/OFF command
                    if (strcasecmp(incoming_data, "ON") == 0) {
                        relay_set_mode(RELAY_MODE_MANUAL_ON);
                        g_config.relay_mode = RELAY_MODE_MANUAL_ON;
                        g_config.relay_mode = RELAY_MODE_MANUAL_ON;
                        config_save();
                        g_mqtt_force_update = true;
                        printf("MQTT: Relay -> MANUAL_ON\n");
                    } else if (strcasecmp(incoming_data, "OFF") == 0) {
                        relay_set_mode(RELAY_MODE_MANUAL_OFF);
                        g_config.relay_mode = RELAY_MODE_MANUAL_OFF;
                        g_config.relay_mode = RELAY_MODE_MANUAL_OFF;
                        config_save();
                        g_mqtt_force_update = true;
                        printf("MQTT: Relay -> MANUAL_OFF\n");
                    }
                } else if (strcmp(entity, "relay_mode") == 0) {
                    // Mode selection
                    if (strcmp(incoming_data, "auto") == 0) {
                        relay_set_mode(RELAY_MODE_AUTO);
                        g_config.relay_mode = RELAY_MODE_AUTO;
                    } else if (strcmp(incoming_data, "manual_on") == 0) {
                        relay_set_mode(RELAY_MODE_MANUAL_ON);
                        g_config.relay_mode = RELAY_MODE_MANUAL_ON;
                    } else if (strcmp(incoming_data, "manual_off") == 0) {
                        relay_set_mode(RELAY_MODE_MANUAL_OFF);
                        g_config.relay_mode = RELAY_MODE_MANUAL_OFF;
                    }
                    config_save();
                    g_mqtt_force_update = true;
                    printf("MQTT: Relay mode -> %s\n", incoming_data);
                } else if (strcmp(entity, "soc_low") == 0) {
                    int val = atoi(incoming_data);
                    if (val >= 10 && val <= 90) {
                        g_config.soc_low_threshold = val;
                        g_config.soc_low_threshold = val;
                        config_save();
                        g_mqtt_force_update = true;
                        printf("MQTT: SOC low -> %d\n", val);
                    }
                } else if (strcmp(entity, "soc_high") == 0) {
                    int val = atoi(incoming_data);
                    if (val >= 50 && val <= 100) {
                        g_config.soc_high_threshold = val;
                        g_config.soc_high_threshold = val;
                        config_save();
                        g_mqtt_force_update = true;
                        printf("MQTT: SOC high -> %d\n", val);
                    }
                }
            }
        }
    }
}

static void mqtt_pub_request_cb(void *arg, err_t result) {
    if (result != ERR_OK) {
        printf("MQTT: Publish failed: %d\n", result);
    }
}

static void mqtt_sub_request_cb(void *arg, err_t result) {
    if (result == ERR_OK) {
        printf("MQTT: Subscribed to command topics\n");
    } else {
        printf("MQTT: Subscribe failed: %d\n", result);
    }
}

// =============================================================================
// Discovery Payload Helpers
// =============================================================================

static void build_device_block(char *buf, size_t len) {
    snprintf(buf, len,
        "\"dev\":{"
        "\"ids\":[\"%s\"],"
        "\"name\":\"%s\","
        "\"mdl\":\"%s\","
        "\"mf\":\"%s\""
        "}",
        device_id,
        MQTT_DEVICE_NAME,
        MQTT_DEVICE_MODEL,
        MQTT_DEVICE_MANUFACTURER
    );
}

static bool publish_discovery_sensor(const char *name, const char *id, const char *unit,
                                     const char *device_class, const char *value_template,
                                     int precision, bool diagnostic) {
    if (!mqtt_ha_is_connected()) return false;
    
    // Build topic
    snprintf(topic_buffer, sizeof(topic_buffer), 
             "%s/sensor/%s/%s/config",
             MQTT_HA_DISCOVERY_PREFIX, device_id, id);
    
    // Build device block
    char device_block[256];
    build_device_block(device_block, sizeof(device_block));
    
    char precision_block[32] = "";
    if (precision >= 0) {
        snprintf(precision_block, sizeof(precision_block), "\"sug_dsp_prc\":%d,", precision);
    }
    
    // Build payload
    int len = snprintf(json_buffer, sizeof(json_buffer),
        "{"
        "\"name\":\"%s\","
        "\"uniq_id\":\"%s_%s\","
        "\"stat_t\":\"%s/%s/state\","
        "\"val_tpl\":\"%s\","
        "\"avty_t\":\"%s/%s/status\","
        "%s%s%s"  // unit
        "%s%s%s"  // device_class
        "%s"      // entity_category
        "%s"      // precision
        "%s"      // device block
        "}",
        name,
        device_id, id,
        MQTT_STATE_PREFIX, device_id,
        value_template,
        MQTT_STATE_PREFIX, device_id,
        unit ? "\"unit_of_meas\":\"" : "", unit ? unit : "", unit ? "\"," : "",
        device_class ? "\"dev_cla\":\"" : "", device_class ? device_class : "", device_class ? "\"," : "",
        diagnostic ? "\"ent_cat\":\"diagnostic\"," : "",
        precision_block,
        device_block
    );
    
    // printf("MQTT PUB: Topic: %s\nPayload: %s\n", topic_buffer, json_buffer);
    err_t err = mqtt_publish(mqtt_client, topic_buffer, json_buffer, len, 1, 1, NULL, NULL);
    if (err != ERR_OK) {
        printf("MQTT PUB FAILED: %d\n", err);
        return false;
    }
    return true;
}

static bool publish_discovery_binary_sensor(const char *name, const char *id,
                                            const char *device_class, const char *value_template,
                                            bool diagnostic) {
    if (!mqtt_ha_is_connected()) return false;
    
    snprintf(topic_buffer, sizeof(topic_buffer),
             "%s/binary_sensor/%s/%s/config",
             MQTT_HA_DISCOVERY_PREFIX, device_id, id);
    
    char device_block[256];
    build_device_block(device_block, sizeof(device_block));
    
    int len = snprintf(json_buffer, sizeof(json_buffer),
        "{"
        "\"name\":\"%s\","
        "\"uniq_id\":\"%s_%s\","
        "\"stat_t\":\"%s/%s/state\","
        "\"val_tpl\":\"%s\","
        "\"avty_t\":\"%s/%s/status\","
        "%s%s%s"
        "%s"
        "%s"
        "}",
        name,
        device_id, id,
        MQTT_STATE_PREFIX, device_id,
        value_template,
        MQTT_STATE_PREFIX, device_id,
        device_class ? "\"dev_cla\":\"" : "", device_class ? device_class : "", device_class ? "\"," : "",
        diagnostic ? "\"ent_cat\":\"diagnostic\"," : "",
        device_block
    );
    
    printf("MQTT PUB: Topic: %s\nPayload: %s\n", topic_buffer, json_buffer);
    err_t err = mqtt_publish(mqtt_client, topic_buffer, json_buffer, len, 1, 1, NULL, NULL);
    if (err != ERR_OK) {
        printf("MQTT PUB FAILED: %d\n", err);
        return false;
    }
    return true;
}

static bool publish_discovery_switch(const char *name, const char *id,
                                     const char *command_topic, const char *value_template) {
    if (!mqtt_ha_is_connected()) return false;
    
    snprintf(topic_buffer, sizeof(topic_buffer),
             "%s/switch/%s/%s/config",
             MQTT_HA_DISCOVERY_PREFIX, device_id, id);
    
    char device_block[256];
    build_device_block(device_block, sizeof(device_block));
    
    int len = snprintf(json_buffer, sizeof(json_buffer),
        "{"
        "\"name\":\"%s\","
        "\"uniq_id\":\"%s_%s\","
        "\"stat_t\":\"%s/%s/state\","
        "\"cmd_t\":\"%s\","
        "\"val_tpl\":\"%s\","
        "\"avty_t\":\"%s/%s/status\","
        "%s"
        "}",
        name,
        device_id, id,
        MQTT_STATE_PREFIX, device_id,
        command_topic,
        value_template,
        MQTT_STATE_PREFIX, device_id,
        device_block
    );
    
    printf("MQTT PUB: Topic: %s\nPayload: %s\n", topic_buffer, json_buffer);
    err_t err = mqtt_publish(mqtt_client, topic_buffer, json_buffer, len, 1, 1, NULL, NULL);
    if (err != ERR_OK) {
        printf("MQTT PUB FAILED: %d\n", err);
        return false;
    }
    return true;
}

static bool publish_discovery_select(const char *name, const char *id,
                                     const char *command_topic, const char *value_template,
                                     const char *options) {
    if (!mqtt_ha_is_connected()) return false;
    
    snprintf(topic_buffer, sizeof(topic_buffer),
             "%s/select/%s/%s/config",
             MQTT_HA_DISCOVERY_PREFIX, device_id, id);
    
    char device_block[256];
    build_device_block(device_block, sizeof(device_block));
    
    int len = snprintf(json_buffer, sizeof(json_buffer),
        "{"
        "\"name\":\"%s\","
        "\"uniq_id\":\"%s_%s\","
        "\"stat_t\":\"%s/%s/state\","
        "\"cmd_t\":\"%s\","
        "\"val_tpl\":\"%s\","
        "\"avty_t\":\"%s/%s/status\","
        "\"ops\":%s,"
        "%s"
        "}",
        name,
        device_id, id,
        MQTT_STATE_PREFIX, device_id,
        command_topic,
        value_template,
        MQTT_STATE_PREFIX, device_id,
        options,
        device_block
    );
    
    printf("MQTT PUB: Topic: %s\nPayload: %s\n", topic_buffer, json_buffer);
    err_t err = mqtt_publish(mqtt_client, topic_buffer, json_buffer, len, 1, 1, NULL, NULL);
    if (err != ERR_OK) {
        printf("MQTT PUB FAILED: %d\n", err);
        return false;
    }
    return true;
}

static bool publish_discovery_number(const char *name, const char *id,
                                     const char *command_topic, const char *value_template,
                                     int min_val, int max_val, const char *unit) {
    if (!mqtt_ha_is_connected()) return false;
    
    snprintf(topic_buffer, sizeof(topic_buffer),
             "%s/number/%s/%s/config",
             MQTT_HA_DISCOVERY_PREFIX, device_id, id);
    
    char device_block[256];
    build_device_block(device_block, sizeof(device_block));
    
    int len = snprintf(json_buffer, sizeof(json_buffer),
        "{"
        "\"name\":\"%s\","
        "\"uniq_id\":\"%s_%s\","
        "\"stat_t\":\"%s/%s/state\","
        "\"cmd_t\":\"%s\","
        "\"val_tpl\":\"%s\","
        "\"avty_t\":\"%s/%s/status\","
        "\"min\":%d,"
        "\"max\":%d,"
        "\"unit_of_meas\":\"%s\","
        "%s"
        "}",
        name,
        device_id, id,
        MQTT_STATE_PREFIX, device_id,
        command_topic,
        value_template,
        MQTT_STATE_PREFIX, device_id,
        min_val,
        max_val,
        unit,
        device_block
    );
    
    printf("MQTT PUB: Topic: %s\nPayload: %s\n", topic_buffer, json_buffer);
    err_t err = mqtt_publish(mqtt_client, topic_buffer, json_buffer, len, 1, 1, NULL, NULL);
    if (err != ERR_OK) {
        printf("MQTT PUB FAILED: %d\n", err);
        return false;
    }
    return true;
}
