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

// Helper to read a block (string) from SMBus
// SMBus Read Block: [Start] [Addr] [W] [Ack] [Cmd] [Ack] [Start] [Addr] [R] [Ack] [Len] [Ack] [Data0] [Ack] ... [DataN] [Nack] [Stop]
static bool smbus_read_block(uint8_t cmd, uint8_t *buffer, uint8_t max_len) {
    int ret;
    uint8_t len;
    
    // Write command
    ret = i2c_write_blocking(BMS_I2C_PORT, BMS_ADDR, &cmd, 1, true);
    if (ret != 1) return false;
    
    // Read length byte
    ret = i2c_read_blocking(BMS_I2C_PORT, BMS_ADDR, &len, 1, true);
    if (ret != 1) return false;
    
    if (len == 0) {
        buffer[0] = '\0';
        // Still need to read the stop bit/finish the transaction if needed, 
        // but i2c_read_blocking with false will do that.
        // Actually, if len is 0, we might still want to do a dummy read or just stop.
        // Most I2C controllers handle this.
        return true;
    }

    // Clip length to buffer size (minus null terminator)
    uint8_t read_len = (len > max_len - 1) ? (max_len - 1) : len;
    
    // Read data
    ret = i2c_read_blocking(BMS_I2C_PORT, BMS_ADDR, buffer, read_len, (len == read_len) ? false : true);
    if (ret != read_len) return false;
    
    // Null terminate
    buffer[read_len] = '\0';
    
    // If there's more data to read (that we didn't have room for), read it and discard
    if (len > read_len) {
        uint8_t dummy;
        for (uint8_t i = 0; i < (len - read_len); i++) {
            bool last = (i == (len - read_len - 1));
            i2c_read_blocking(BMS_I2C_PORT, BMS_ADDR, &dummy, 1, !last);
        }
    }
    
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
    
    // Read Device Chemistry
    if (!smbus_read_block(SBS_CMD_DEVICE_CHEMISTRY, (uint8_t*)data->device_chemistry, sizeof(data->device_chemistry))) {
        // Not a critical failure for some batteries, but we'll mark success=false if we want strictness.
        // For now, let's just null it if it fails.
        data->device_chemistry[0] = '\0';
    }

    // --- Advanced Fields ---
    
    // Average Current (mA -> A)
    if (smbus_read_word(SBS_CMD_AVG_CURRENT, &raw_val)) {
        int16_t signed_curr = (int16_t)raw_val;
        data->average_current_a = signed_curr / 1000.0f;
    }

    // Max Error (%)
    if (smbus_read_word(SBS_CMD_MAX_ERROR, &raw_val)) {
        data->max_error_percent = (uint8_t)raw_val;
    }

    // Average Time To Empty
    if (smbus_read_word(SBS_CMD_AVG_TTE, &raw_val)) {
        data->average_tte = raw_val;
    }

    // Average Time To Full
    if (smbus_read_word(SBS_CMD_AVG_TTF, &raw_val)) {
        data->average_ttf = raw_val;
    }

    // Battery Status
    if (smbus_read_word(SBS_CMD_BATT_STATUS, &raw_val)) {
        data->battery_status = raw_val;
    }

    // Design Voltage (mV)
    if (smbus_read_word(SBS_CMD_DESIGN_VOLTAGE, &raw_val)) {
        data->design_voltage_mv = raw_val;
    }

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

    // --- Identity Fields ---

    // Manufacture Date
    if (smbus_read_word(SBS_CMD_MFG_DATE, &raw_val)) {
        data->mfg_date_raw = raw_val;
        // Date is (Year-1980)*512 + Month*32 + Day
        data->mfg_year = (raw_val >> 9) + 1980;
        data->mfg_month = (raw_val >> 5) & 0x0F;
        data->mfg_day = raw_val & 0x1F;
    }

    // Manufacturer Name
    smbus_read_block(SBS_CMD_MFG_NAME, (uint8_t*)data->mfg_name, sizeof(data->mfg_name));

    // Device Name
    smbus_read_block(SBS_CMD_DEV_NAME, (uint8_t*)data->device_name, sizeof(data->device_name));
    
    data->connected = success;
    return success;
}
