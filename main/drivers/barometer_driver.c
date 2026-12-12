/*
 * barometer_driver.c
 *
 *  Created on: May 18, 2026
 *      Author: sir_l
 */

#include "barometer_driver.h"
#include "bmp390.h"
#include "i2c_bus.h"

#include <string.h>
#include <math.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "payload_data.h"

/*
#define BARO_I2C_PORT I2C_NUM_0
#define BARO_SDA_PIN GPIO_NUM_20
#define BARO_SCL_PIN GPIO_NUM_21
*/

static const char *TAG = "barometer";

static bmp390_handle_t bmp390_hdl = NULL;
static bool bmp390_initialized = false; //shows if BMP is ready to use

static float pressure_to_altitude_m(float pressure_pa){
	if (pressure_pa <= 0.0f) {
		return 0.0f;
	}
	const float sea_level_pressure_pa = 101325.0f;
	return 44330.0f * (1.0f - powf(pressure_pa / sea_level_pressure_pa, 0.1903f));
}

bool barometer_init(void){
	if(bmp390_initialized) {
		ESP_LOGW(TAG, "Driver warning: barometer_init already called, and bmp390 was initialized");
		return true;
	}
	i2c_master_bus_handle_t bus_handle = i2c_bus_get_handle();
	if (bus_handle == NULL) {
		ESP_LOGE(TAG, "Cannot initialize BMP390: I2C bus handle is NULL");
		return false;
	}

	// Configure BMP390 with default settings (uses default I2C address 0x77)
	bmp390_config_t dev_cfg = I2C_BMP390_CONFIG_DEFAULT;

	esp_err_t err = bmp390_init(bus_handle, &dev_cfg, &bmp390_hdl);
	if (err != ESP_OK || bmp390_hdl == NULL) {
		ESP_LOGE(TAG, "bmp390_init failed: %s", esp_err_to_name(err));
		bmp390_hdl = NULL;
		return false;
	}

	bmp390_initialized = true;
	ESP_LOGI(TAG, "BMP390 initialized successfully");
	return true;
}

bool barometer_read(barometer_data_t *out){
	if(out == NULL || !bmp390_initialized){
		return false;
	}
	
	//Variables to save read values in, then transfer these to our struct
	float temperature_c = 0.0f;
	float pressure_pa = 0.0f;
	
	
	esp_err_t err = bmp390_get_measurements(bmp390_hdl, &temperature_c, &pressure_pa);
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "bmp390_get_measurements failed: %s", esp_err_to_name(err));
		out->valid = false;
		return false;
	}
	
	out->timestamp_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
	out->temperature_c = temperature_c;
	out->pressure_pa = pressure_pa;
	out->altitude_m = pressure_to_altitude_m(pressure_pa);
	out->valid = true;
	
	return true;
}