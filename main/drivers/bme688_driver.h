#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "i2c_bus.h"
#include "soldered_bme688.h"
#include "payload_data.h"

typedef struct {
    uint8_t temp_oversampling;
    uint8_t pressure_oversampling;
    uint8_t humidity_oversampling;
    uint8_t filter_coeff;
} BME688_Config_t;

/*
 Initialize the BME688 sensor on the shared I2C bus at 400 kHz.
 return ESP_OK on success, or an ESP-IDF error code on failure.
 */
esp_err_t BME688_Init(uint8_t dev_addr);

/*
  Store and apply custom oversampling and IIR filter configuration.
  config Pointer to BME688_Config_t with desired settings.
  return ESP_OK on success, or an ESP-IDF error code on failure.
 */
esp_err_t BME688_Configure(const BME688_Config_t *config);

/*
 Read sensor data using the persistent handle and populate BME688_Data_t.
 data Pointer to BME688_Data_t output structure.
 return ESP_OK on success, or an ESP-IDF error code on failure.
 */
esp_err_t BME688_ReadData(BME688_Data_t *data);