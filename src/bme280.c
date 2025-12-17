/**
 * BME280 I2C Driver Implementation
 * 
 * Based on Bosch BME280 datasheet compensation formulas
 */

#include "bme280.h"
#include "hardware/i2c.h"
#include "pico/stdlib.h"
#include <stdio.h>

// Global calibration data
static bme280_calib_t calib;
static bool initialized = false;

// I2C helper functions
static bool bme280_write_reg(uint8_t reg, uint8_t data) {
    uint8_t buf[2] = {reg, data};
    int ret = i2c_write_blocking(BME280_I2C_PORT, BME280_ADDR, buf, 2, false);
    return ret == 2;
}

static bool bme280_read_regs(uint8_t reg, uint8_t *buf, size_t len) {
    int ret = i2c_write_blocking(BME280_I2C_PORT, BME280_ADDR, &reg, 1, true);
    if (ret != 1) return false;
    ret = i2c_read_blocking(BME280_I2C_PORT, BME280_ADDR, buf, len, false);
    return ret == (int)len;
}

// Read calibration parameters from sensor
static bool bme280_read_calibration(void) {
    uint8_t buf[26];
    
    // Read temperature and pressure calibration (0x88-0xA1)
    if (!bme280_read_regs(BME280_REG_CALIB_00, buf, 26)) {
        return false;
    }
    
    calib.dig_T1 = buf[0] | (buf[1] << 8);
    calib.dig_T2 = buf[2] | (buf[3] << 8);
    calib.dig_T3 = buf[4] | (buf[5] << 8);
    calib.dig_P1 = buf[6] | (buf[7] << 8);
    calib.dig_P2 = buf[8] | (buf[9] << 8);
    calib.dig_P3 = buf[10] | (buf[11] << 8);
    calib.dig_P4 = buf[12] | (buf[13] << 8);
    calib.dig_P5 = buf[14] | (buf[15] << 8);
    calib.dig_P6 = buf[16] | (buf[17] << 8);
    calib.dig_P7 = buf[18] | (buf[19] << 8);
    calib.dig_P8 = buf[20] | (buf[21] << 8);
    calib.dig_P9 = buf[22] | (buf[23] << 8);
    calib.dig_H1 = buf[25];
    
    // Read humidity calibration (0xE1-0xE7)
    if (!bme280_read_regs(BME280_REG_CALIB_26, buf, 7)) {
        return false;
    }
    
    calib.dig_H2 = buf[0] | (buf[1] << 8);
    calib.dig_H3 = buf[2];
    calib.dig_H4 = (buf[3] << 4) | (buf[4] & 0x0F);
    calib.dig_H5 = (buf[4] >> 4) | (buf[5] << 4);
    calib.dig_H6 = (int8_t)buf[6];
    
    return true;
}

// Compensation formulas from Bosch datasheet
static int32_t compensate_temp(int32_t adc_T) {
    int32_t var1, var2, T;
    var1 = ((((adc_T >> 3) - ((int32_t)calib.dig_T1 << 1))) * ((int32_t)calib.dig_T2)) >> 11;
    var2 = (((((adc_T >> 4) - ((int32_t)calib.dig_T1)) * 
              ((adc_T >> 4) - ((int32_t)calib.dig_T1))) >> 12) * 
            ((int32_t)calib.dig_T3)) >> 14;
    calib.t_fine = var1 + var2;
    T = (calib.t_fine * 5 + 128) >> 8;
    return T;
}

static uint32_t compensate_pressure(int32_t adc_P) {
    int32_t var1, var2;
    uint32_t p;
    var1 = (((int32_t)calib.t_fine) >> 1) - (int32_t)64000;
    var2 = (((var1 >> 2) * (var1 >> 2)) >> 11) * ((int32_t)calib.dig_P6);
    var2 = var2 + ((var1 * ((int32_t)calib.dig_P5)) << 1);
    var2 = (var2 >> 2) + (((int32_t)calib.dig_P4) << 16);
    var1 = (((calib.dig_P3 * (((var1 >> 2) * (var1 >> 2)) >> 13)) >> 3) + 
            ((((int32_t)calib.dig_P2) * var1) >> 1)) >> 18;
    var1 = ((((32768 + var1)) * ((int32_t)calib.dig_P1)) >> 15);
    if (var1 == 0) return 0;
    
    p = (((uint32_t)(((int32_t)1048576) - adc_P) - (var2 >> 12))) * 3125;
    if (p < 0x80000000) {
        p = (p << 1) / ((uint32_t)var1);
    } else {
        p = (p / (uint32_t)var1) * 2;
    }
    
    var1 = (((int32_t)calib.dig_P9) * ((int32_t)(((p >> 3) * (p >> 3)) >> 13))) >> 12;
    var2 = (((int32_t)(p >> 2)) * ((int32_t)calib.dig_P8)) >> 13;
    p = (uint32_t)((int32_t)p + ((var1 + var2 + calib.dig_P7) >> 4));
    
    return p;
}

static uint32_t compensate_humidity(int32_t adc_H) {
    int32_t v_x1_u32r;
    v_x1_u32r = (calib.t_fine - ((int32_t)76800));
    v_x1_u32r = (((((adc_H << 14) - (((int32_t)calib.dig_H4) << 20) - 
                   (((int32_t)calib.dig_H5) * v_x1_u32r)) + ((int32_t)16384)) >> 15) * 
                (((((((v_x1_u32r * ((int32_t)calib.dig_H6)) >> 10) * 
                    (((v_x1_u32r * ((int32_t)calib.dig_H3)) >> 11) + ((int32_t)32768))) >> 10) + 
                   ((int32_t)2097152)) * ((int32_t)calib.dig_H2) + 8192) >> 14));
    v_x1_u32r = (v_x1_u32r - (((((v_x1_u32r >> 15) * (v_x1_u32r >> 15)) >> 7) * 
                              ((int32_t)calib.dig_H1)) >> 4));
    v_x1_u32r = (v_x1_u32r < 0 ? 0 : v_x1_u32r);
    v_x1_u32r = (v_x1_u32r > 419430400 ? 419430400 : v_x1_u32r);
    return (uint32_t)(v_x1_u32r >> 12);
}

uint8_t bme280_get_chip_id(void) {
    uint8_t id = 0;
    bme280_read_regs(BME280_REG_CHIP_ID, &id, 1);
    return id;
}

bool bme280_init(void) {
    // Initialize I2C
    i2c_init(BME280_I2C_PORT, BME280_I2C_FREQ);
    gpio_set_function(BME280_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(BME280_SCL_PIN, GPIO_FUNC_I2C);
    gpio_pull_up(BME280_SDA_PIN);
    gpio_pull_up(BME280_SCL_PIN);
    
    sleep_ms(10);  // Wait for sensor to start
    
    // Check chip ID
    uint8_t chip_id = bme280_get_chip_id();
    printf("BME280 Chip ID: 0x%02X (expected 0x%02X)\n", chip_id, BME280_CHIP_ID);
    
    if (chip_id != BME280_CHIP_ID) {
        printf("BME280 not found!\n");
        return false;
    }
    
    // Read calibration data
    if (!bme280_read_calibration()) {
        printf("Failed to read calibration data\n");
        return false;
    }
    
    // Configure sensor:
    // - Humidity oversampling x1
    // - Temperature oversampling x1
    // - Pressure oversampling x1
    // - Normal mode
    bme280_write_reg(BME280_REG_CTRL_HUM, 0x01);   // Humidity oversampling x1
    bme280_write_reg(BME280_REG_CTRL_MEAS, 0x27);  // Temp/Press oversampling x1, Normal mode
    bme280_write_reg(BME280_REG_CONFIG, 0xA0);    // Standby 1000ms, filter off
    
    initialized = true;
    printf("BME280 initialized successfully\n");
    return true;
}

bool bme280_read(bme280_data_t *data) {
    if (!initialized || !data) return false;
    
    uint8_t buf[8];
    
    // Read all data registers (0xF7-0xFE)
    if (!bme280_read_regs(BME280_REG_DATA, buf, 8)) {
        return false;
    }
    
    // Parse raw ADC values
    int32_t adc_P = ((uint32_t)buf[0] << 12) | ((uint32_t)buf[1] << 4) | (buf[2] >> 4);
    int32_t adc_T = ((uint32_t)buf[3] << 12) | ((uint32_t)buf[4] << 4) | (buf[5] >> 4);
    int32_t adc_H = ((uint32_t)buf[6] << 8) | buf[7];
    
    // Compensate and convert to human-readable values
    int32_t temp = compensate_temp(adc_T);
    uint32_t press = compensate_pressure(adc_P);
    uint32_t hum = compensate_humidity(adc_H);
    
    data->temperature = temp / 100.0f;           // Celsius
    data->pressure = press / 100.0f;             // hPa
    data->humidity = hum / 1024.0f;              // %RH
    
    return true;
}
