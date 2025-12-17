/**
 * U1LiFe Battery BMS Driver (SMBus/I2C)
 * 
 * Communication with Inventus Power U1LiFe Battery via SMBus
 * Pins: GP20 = SDA, GP21 = SCL
 */

#ifndef BMS_H
#define BMS_H

#include <stdint.h>
#include <stdbool.h>

// I2C Configuration
#define BMS_I2C_PORT i2c0
#define BMS_SDA_PIN 20
#define BMS_SCL_PIN 21
#define BMS_I2C_FREQ 100000  // SMBus is typically 100kHz

// SMBus Address for Battery (Standard Smart Battery address)
#define BMS_ADDR 0x0B

// Smart Battery Data Specification (SBS) Commands
#define SBS_CMD_TEMPERATURE     0x08 // 0.1 deg K
#define SBS_CMD_VOLTAGE         0x09 // mV
#define SBS_CMD_CURRENT         0x0A // mA
#define SBS_CMD_REL_SOC         0x0D // %
#define SBS_CMD_REM_CAPACITY    0x0F // mAh
#define SBS_CMD_FULL_CAPACITY   0x10 // mAh
#define SBS_CMD_AT_RATE_TTE     0x06 // minutes
#define SBS_CMD_RUN_TTE         0x11 // minutes
#define SBS_CMD_CHARGING_CURRENT 0x14 // mA
#define SBS_CMD_CHARGING_VOLTAGE 0x15 // mV
#define SBS_CMD_CYCLE_COUNT     0x17
#define SBS_CMD_DESIGN_CAPACITY 0x18 // mAh
#define SBS_CMD_SERIAL_NUM      0x1C

// BMS Data Structure
typedef struct {
    float voltage_v;        // Voltage in Volts
    float current_a;        // Current in Amps
    float temperature_c;    // Temperature in Celsius
    uint8_t soc_percent;    // State of Charge in %
    uint16_t remaining_mah; // Remaining Capacity in mAh
    uint16_t full_mah;      // Full Charge Capacity in mAh
    uint16_t design_mah;    // Design Capacity in mAh
    uint16_t serial_number; // Serial Number
    
    // Advanced
    uint16_t run_time_empty;  // Minutes
    uint16_t at_rate_tte;     // Minutes
    uint16_t cycle_count;     // Cycles
    uint16_t charge_current_ma; // mA
    uint16_t charge_voltage_mv; // mV
    
    bool connected;         // Setup success / communication status
} bms_data_t;

/**
 * Initialize the BMS I2C interface
 * @return true if successful setup (does not verify device presence)
 */
bool bms_init(void);

/**
 * Read all key metrics from the BMS
 * @param data Pointer to structure to update
 * @return true if communication was successful
 */
bool bms_read_data(bms_data_t *data);

#endif // BMS_H
