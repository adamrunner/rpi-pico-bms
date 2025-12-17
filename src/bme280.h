/**
 * BME280 I2C Driver for Raspberry Pi Pico W
 * 
 * Temperature, Humidity, and Pressure sensor driver using I2C0
 * Pins: GP20 = SDA, GP21 = SCL
 */

#ifndef BME280_H
#define BME280_H

#include <stdint.h>
#include <stdbool.h>

// I2C Configuration
#define BME280_I2C_PORT i2c0
#define BME280_SDA_PIN 20
#define BME280_SCL_PIN 21
#define BME280_I2C_FREQ 400000  // 400kHz

// BME280 I2C Address (SDO to GND = 0x76, SDO to VCC = 0x77)
#define BME280_ADDR 0x76

// BME280 Registers
#define BME280_REG_CHIP_ID      0xD0
#define BME280_REG_CTRL_HUM     0xF2
#define BME280_REG_STATUS       0xF3
#define BME280_REG_CTRL_MEAS    0xF4
#define BME280_REG_CONFIG       0xF5
#define BME280_REG_DATA         0xF7
#define BME280_REG_CALIB_00     0x88
#define BME280_REG_CALIB_26     0xE1

// Expected chip ID
#define BME280_CHIP_ID          0x60

// Sensor data structure
typedef struct {
    float temperature;  // Celsius
    float humidity;     // % RH
    float pressure;     // hPa (mbar)
} bme280_data_t;

// Calibration data structure
typedef struct {
    uint16_t dig_T1;
    int16_t  dig_T2;
    int16_t  dig_T3;
    uint16_t dig_P1;
    int16_t  dig_P2;
    int16_t  dig_P3;
    int16_t  dig_P4;
    int16_t  dig_P5;
    int16_t  dig_P6;
    int16_t  dig_P7;
    int16_t  dig_P8;
    int16_t  dig_P9;
    uint8_t  dig_H1;
    int16_t  dig_H2;
    uint8_t  dig_H3;
    int16_t  dig_H4;
    int16_t  dig_H5;
    int8_t   dig_H6;
    int32_t  t_fine;  // Used for pressure/humidity compensation
} bme280_calib_t;

/**
 * Initialize the BME280 sensor
 * @return true if successful, false otherwise
 */
bool bme280_init(void);

/**
 * Read sensor data
 * @param data Pointer to structure to store readings
 * @return true if successful, false otherwise
 */
bool bme280_read(bme280_data_t *data);

/**
 * Get the chip ID (should be 0x60 for BME280)
 * @return Chip ID or 0 on error
 */
uint8_t bme280_get_chip_id(void);

#endif // BME280_H
