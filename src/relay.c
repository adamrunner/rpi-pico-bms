/**
 * Charger Relay Control Implementation
 */

#include "relay.h"
#include "pico/stdlib.h"
#include <stdio.h>

// Internal state
static relay_state_t current_state = RELAY_OPEN;
static relay_mode_t current_mode = RELAY_MODE_AUTO;
static bool ac_power_present = false;

// Hysteresis tracking - prevents rapid relay cycling
static bool charging_active = false;

void relay_init(void) {
    // Initialize relay output
    gpio_init(RELAY_GPIO_PIN);
    gpio_set_dir(RELAY_GPIO_PIN, GPIO_OUT);
    
    // Initialize AC power detection input
    gpio_init(AC_POWER_GPIO_PIN);
    gpio_set_dir(AC_POWER_GPIO_PIN, GPIO_IN);
    
    // Start with relay open (charger disconnected)
    relay_set(RELAY_OPEN);
    
    printf("Relay initialized on GP%d (active-%s)\n", 
           RELAY_GPIO_PIN, RELAY_ACTIVE_HIGH ? "high" : "low");
    printf("AC power detection on GP%d\n", AC_POWER_GPIO_PIN);
}

void relay_set(relay_state_t state) {
    current_state = state;
    
    // Apply GPIO based on active-high/low configuration
    bool gpio_level;
    if (RELAY_ACTIVE_HIGH) {
        gpio_level = (state == RELAY_CLOSED);
    } else {
        gpio_level = (state == RELAY_OPEN);
    }
    
    gpio_put(RELAY_GPIO_PIN, gpio_level);
    printf("Relay: %s\n", relay_state_str(state));
}

relay_state_t relay_get_state(void) {
    return current_state;
}

void relay_set_mode(relay_mode_t mode) {
    if (mode != current_mode) {
        current_mode = mode;
        printf("Relay mode: %s\n", relay_mode_str(mode));
        
        // Apply manual modes immediately
        if (mode == RELAY_MODE_MANUAL_ON) {
            relay_set(RELAY_CLOSED);
            charging_active = true;
        } else if (mode == RELAY_MODE_MANUAL_OFF) {
            relay_set(RELAY_OPEN);
            charging_active = false;
        }
    }
}

relay_mode_t relay_get_mode(void) {
    return current_mode;
}

void relay_update_auto(uint8_t soc_percent, float current_a,
                       uint8_t soc_low_threshold, uint8_t soc_high_threshold) {
    
    // Read AC power state from GPIO (12V supply detected via resistor divider)
    ac_power_present = gpio_get(AC_POWER_GPIO_PIN);
    
    // Handle manual modes
    if (current_mode == RELAY_MODE_MANUAL_ON) {
        if (current_state != RELAY_CLOSED) {
            relay_set(RELAY_CLOSED);
        }
        return;
    }
    
    if (current_mode == RELAY_MODE_MANUAL_OFF) {
        if (current_state != RELAY_OPEN) {
            relay_set(RELAY_OPEN);
        }
        return;
    }
    
    // AUTO mode logic with hysteresis
    if (!charging_active) {
        // Not currently charging - check if we should start
        // Start charging when:
        //   1. SOC is at or below low threshold
        //   2. AC power is present
        if (soc_percent <= soc_low_threshold && ac_power_present) {
            printf("AUTO: SOC %d%% <= %d%% and AC present, starting charge\n", 
                   soc_percent, soc_low_threshold);
            relay_set(RELAY_CLOSED);
            charging_active = true;
        }
    } else {
        // Currently charging - check if we should stop
        // Stop charging when:
        //   1. SOC reaches high threshold (fully charged)
        //   2. OR AC power is lost
        if (soc_percent >= soc_high_threshold) {
            printf("AUTO: SOC %d%% >= %d%%, charge complete\n", 
                   soc_percent, soc_high_threshold);
            relay_set(RELAY_OPEN);
            charging_active = false;
        } else if (!ac_power_present) {
            printf("AUTO: AC power lost, stopping charge\n");
            relay_set(RELAY_OPEN);
            charging_active = false;
        }
    }
}

bool relay_is_ac_power_present(void) {
    return ac_power_present;
}

const char* relay_state_str(relay_state_t state) {
    switch (state) {
        case RELAY_OPEN:   return "OPEN";
        case RELAY_CLOSED: return "CLOSED";
        default:           return "UNKNOWN";
    }
}

const char* relay_mode_str(relay_mode_t mode) {
    switch (mode) {
        case RELAY_MODE_AUTO:       return "AUTO";
        case RELAY_MODE_MANUAL_ON:  return "MANUAL_ON";
        case RELAY_MODE_MANUAL_OFF: return "MANUAL_OFF";
        default:                    return "UNKNOWN";
    }
}
