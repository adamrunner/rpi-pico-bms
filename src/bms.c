/**
 * U1LiFe Battery BMS Driver Implementation
 */

#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "bms.h"

// Helper to read a 16-bit word from SMBus
// SMBus Read Word: [Start] [Addr] [W] [Ack] [Cmd] [Ack] [Start] [Addr] [R] [Ack] [LowByte] [Ack] [HighByte] [Nack] [Stop]
static bool smbus_read_word(uint8_t cmd, uint16_t *result) {
    int ret;
    uint8_t buf[2];
    
    // Write command
    ret = i2c_write_blocking(BMS_I2C_PORT, BMS_ADDR, &cmd, 1, true); // true = no stop (repeated start)
    if (ret != 1) return false;
    
    // Read 2 bytes
    ret = i2c_read_blocking(BMS_I2C_PORT, BMS_ADDR, buf, 2, false);
    if (ret != 2) return false;
    
    // Combine bytes (Little Endian)
    *result = (buf[1] << 8) | buf[0];
    return true;
}

bool bms_init(void) {
    // Initialize I2C0
    i2c_init(BMS_I2C_PORT, BMS_I2C_FREQ);
    
    // Set up pins
    gpio_set_function(BMS_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(BMS_SCL_PIN, GPIO_FUNC_I2C);
    
    // Enable pull-ups (SMBus needs them, mostly external but internal helps)
    gpio_pull_up(BMS_SDA_PIN);
    gpio_pull_up(BMS_SCL_PIN);
    
    return true;
}

bool bms_read_data(bms_data_t *data) {
    uint16_t raw_val;
    bool success = true;
    
    if (!data) return false;
    
    // Read Voltage (mV -> V)
    if (smbus_read_word(SBS_CMD_VOLTAGE, &raw_val)) {
        data->voltage_v = raw_val / 1000.0f;
    } else {
        success = false;
    }
    
    // Read Current (mA -> A)
    // Note: Current is signed 16-bit
    if (smbus_read_word(SBS_CMD_CURRENT, &raw_val)) {
        int16_t signed_curr = (int16_t)raw_val;
        data->current_a = signed_curr / 1000.0f;
    } else {
        success = false;
    }
    
    // Read Temperature (0.1K -> C)
    // T(C) = T(K) - 273.15
    if (smbus_read_word(SBS_CMD_TEMPERATURE, &raw_val)) {
        float temp_k = raw_val * 0.1f;
        data->temperature_c = temp_k - 273.15f;
    } else {
        success = false;
    }
    
    // Read State of Charge (%)
    if (smbus_read_word(SBS_CMD_REL_SOC, &raw_val)) {
        data->soc_percent = (uint8_t)raw_val;
        if (data->soc_percent > 100) data->soc_percent = 100;
    } else {
        success = false;
    }

    // Read Remaining Capacity (mAh)
    if (smbus_read_word(SBS_CMD_REM_CAPACITY, &raw_val)) {
        data->remaining_mah = raw_val;
    } else {
        success = false;
    }

    // Read Full Charge Capacity (mAh)
    if (smbus_read_word(SBS_CMD_FULL_CAPACITY, &raw_val)) {
        data->full_mah = raw_val;
    } else {
        success = false;
    }

    // Read Design Capacity (mAh)
    if (smbus_read_word(SBS_CMD_DESIGN_CAPACITY, &raw_val)) {
        data->design_mah = raw_val;
    } else {
        success = false;
    }
    
    // Read Serial Number
    if (smbus_read_word(SBS_CMD_SERIAL_NUM, &raw_val)) {
        data->serial_number = raw_val;
    } else {
        success = false;
    }

    // --- Advanced Fields ---

    // Cycle Count
    if (smbus_read_word(SBS_CMD_CYCLE_COUNT, &raw_val)) {
        data->cycle_count = raw_val;
    }
    
    // Run Time To Empty
    if (smbus_read_word(SBS_CMD_RUN_TTE, &raw_val)) {
        data->run_time_empty = raw_val;
    }
    
    // At Rate Time To Empty
    if (smbus_read_word(SBS_CMD_AT_RATE_TTE, &raw_val)) {
        data->at_rate_tte = raw_val;
    }
    
    // Charging Current
    if (smbus_read_word(SBS_CMD_CHARGING_CURRENT, &raw_val)) {
        data->charge_current_ma = raw_val;
    }

    // Charging Voltage
    if (smbus_read_word(SBS_CMD_CHARGING_VOLTAGE, &raw_val)) {
        data->charge_voltage_mv = raw_val;
    }
    
    data->connected = success;
    return success;
}
