/**
 * MQTT Home Assistant Integration Module
 * 
 * Provides MQTT connectivity with Home Assistant auto-discovery.
 * Publishes battery and relay state, subscribes to relay commands.
 */

#ifndef MQTT_HA_H
#define MQTT_HA_H

#include <stdbool.h>
#include <stdint.h>
#include "bms.h"

// MQTT Configuration (passed via CMake, with defaults)
#ifndef MQTT_BROKER
#define MQTT_BROKER "homeassistant.localdomain"
#endif
#ifndef MQTT_PORT
#define MQTT_PORT 1883
#endif
#ifndef MQTT_USER
#define MQTT_USER ""
#endif
#ifndef MQTT_PASSWORD
#define MQTT_PASSWORD ""
#endif

// Device configuration
#define MQTT_DEVICE_NAME "Pico BMS"
#define MQTT_DEVICE_MODEL "Pico W Smart Battery Monitor"
#define MQTT_DEVICE_MANUFACTURER "DIY"

// Update interval in milliseconds
#define MQTT_UPDATE_INTERVAL_MS 5000

// Topic prefixes
#define MQTT_HA_DISCOVERY_PREFIX "homeassistant"
#define MQTT_STATE_PREFIX "pico_bms"

// Connection states
typedef enum {
    MQTT_STATE_DISCONNECTED = 0,
    MQTT_STATE_CONNECTING,
    MQTT_STATE_CONNECTED,
    MQTT_STATE_ERROR
} mqtt_state_t;

/**
 * Initialize MQTT client
 * Call after WiFi is connected
 * @return true if initialization started successfully
 */
bool mqtt_ha_init(void);

/**
 * Get current MQTT connection state
 */
mqtt_state_t mqtt_ha_get_state(void);

/**
 * Check if MQTT is connected and ready
 */
bool mqtt_ha_is_connected(void);

/**
 * Publish Home Assistant discovery payloads for all entities
 * Call once after MQTT connects
 * @return true if discovery messages were queued
 */
bool mqtt_ha_publish_discovery(void);

/**
 * Publish current state to MQTT
 * Call periodically from main loop (every MQTT_UPDATE_INTERVAL_MS)
 * @param bms BMS data to publish
 * @param relay_state Current relay state (0=open, 1=closed)
 * @param relay_mode Current relay mode (0=auto, 1=manual_on, 2=manual_off)
 * @param ac_power AC power present flag
 * @param soc_low SOC low threshold
 * @param soc_high SOC high threshold
 * @return true if state was published
 */
bool mqtt_ha_publish_state(const bms_data_t *bms, 
                           int relay_state, int relay_mode,
                           bool ac_power, uint8_t soc_low, uint8_t soc_high,
                           float min_voltage, float max_voltage,
                           float min_current, float max_current);

/**
 * Process MQTT events - call from main loop
 * Handles reconnection, incoming commands, etc.
 */
void mqtt_ha_poll(void);

/**
 * Get device ID string (based on MAC address)
 * @return pointer to static string like "aabbccddeeff"
 */
const char* mqtt_ha_get_device_id(void);

extern bool g_mqtt_force_update;

#endif // MQTT_HA_H
