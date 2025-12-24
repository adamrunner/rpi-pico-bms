/**
 * Configuration Persistence Module
 * 
 * Stores relay settings in Pico W flash memory.
 * Uses the last 4KB sector of flash for configuration data.
 */

#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>
#include <stdbool.h>
#include "relay.h"

// Configuration magic number for validation
#define CONFIG_MAGIC 0xBEEF1234

// Default values
#define CONFIG_DEFAULT_SOC_LOW   30   // Start charging at 30%
#define CONFIG_DEFAULT_SOC_HIGH  95   // Stop charging at 95%
#define CONFIG_DEFAULT_MODE      RELAY_MODE_AUTO

// Configuration structure (must be <= 256 bytes to fit in one flash page)
typedef struct __attribute__((packed)) {
    uint32_t magic;              // Validation marker
    uint8_t soc_low_threshold;   // Start charge below this %
    uint8_t soc_high_threshold;  // Stop charge above this %
    uint8_t relay_mode;          // RELAY_MODE_*
    uint8_t reserved[21];        // Future expansion (pad to 32 bytes before CRC)
    uint32_t crc;                // CRC32 for integrity
} config_t;

// Global configuration instance
extern config_t g_config;

/**
 * Initialize configuration - load from flash or use defaults
 * @return true if config was loaded from flash, false if using defaults
 */
bool config_init(void);

/**
 * Save current configuration to flash
 * @return true if save successful
 */
bool config_save(void);

/**
 * Reset configuration to defaults (does not save to flash)
 */
void config_reset_defaults(void);

/**
 * Calculate CRC32 of configuration data
 */
uint32_t config_calculate_crc(const config_t *cfg);

#endif // CONFIG_H
