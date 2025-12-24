/**
 * Charger Relay Control Module
 * 
 * Controls relay to connect/disconnect LiFePO4 battery charger.
 * Supports automatic mode (based on SOC thresholds) and manual override.
 * 
 * GPIO: GP16 (active-low: HIGH=relay open/charger disconnected, LOW=relay closed/charger connected)
 * AC Power Detection: GP14 (input, HIGH when 12V supply present via resistor divider)
 */

#ifndef RELAY_H
#define RELAY_H

#include <stdbool.h>
#include <stdint.h>

// GPIO Configuration
#define RELAY_GPIO_PIN 16
#define RELAY_ACTIVE_HIGH 0  // 1=active-high, 0=active-low

// AC Power Detection GPIO (connected to 12V supply via resistor divider)
#define AC_POWER_GPIO_PIN 14

// Relay physical state
typedef enum {
    RELAY_OPEN = 0,    // Charger disconnected
    RELAY_CLOSED = 1   // Charger connected
} relay_state_t;

// Relay control mode
typedef enum {
    RELAY_MODE_AUTO = 0,       // Automatic based on SOC thresholds
    RELAY_MODE_MANUAL_ON = 1,  // Force relay closed (charger on)
    RELAY_MODE_MANUAL_OFF = 2  // Force relay open (charger off)
} relay_mode_t;

/**
 * Initialize relay GPIO
 */
void relay_init(void);

/**
 * Set relay physical state
 * @param state RELAY_OPEN or RELAY_CLOSED
 */
void relay_set(relay_state_t state);

/**
 * Get current relay physical state
 * @return RELAY_OPEN or RELAY_CLOSED
 */
relay_state_t relay_get_state(void);

/**
 * Set relay control mode
 * @param mode AUTO, MANUAL_ON, or MANUAL_OFF
 */
void relay_set_mode(relay_mode_t mode);

/**
 * Get current relay mode
 * @return current mode
 */
relay_mode_t relay_get_mode(void);

/**
 * Update relay state based on automatic charging logic.
 * Call this periodically from main loop.
 * 
 * Logic:
 *   - If mode is MANUAL_ON/MANUAL_OFF, set relay accordingly
 *   - If mode is AUTO:
 *     - Close relay (start charging) when: SOC <= low_threshold AND ac_power_present
 *     - Open relay (stop charging) when: SOC >= high_threshold OR !ac_power_present
 *     - Hysteresis prevents rapid cycling
 * 
 * @param soc_percent Current state of charge (0-100)
 * @param current_a Current from BMS (positive = charging)
 * @param soc_low_threshold Start charging below this SOC %
 * @param soc_high_threshold Stop charging above this SOC %
 */
void relay_update_auto(uint8_t soc_percent, float current_a,
                       uint8_t soc_low_threshold, uint8_t soc_high_threshold);

/**
 * Check if AC power is detected (reads GPIO input from resistor divider)
 * @return true if AC power is present (12V supply detected)
 */
bool relay_is_ac_power_present(void);

/**
 * Get string representation of relay state
 */
const char* relay_state_str(relay_state_t state);

/**
 * Get string representation of relay mode
 */
const char* relay_mode_str(relay_mode_t mode);

#endif // RELAY_H
