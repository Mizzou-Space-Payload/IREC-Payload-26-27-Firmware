/*
 * spi_bus.h
 *
 *  Created on: Dec 2, 2026
 *      Author: sir_l
 */

#ifndef MAIN_COMMON_SPI_BUS_H_
#define MAIN_COMMON_SPI_BUS_H_

#include "driver/spi_master.h"
#include "esp_err.h"
#include "esp_log.h"
#include "payload_data.h"


/*Initializes the shared SPI bus.*/
esp_err_t spi_bus_init(system_status_t * health);


/*Returns the SPI host used by the shared bus.
Device drivers use this host when registering their devices*/
esp_err_t spi_bus_get_host(system_status_t * health, spi_host_device_t * spi_handle);

#endif /* MAIN_COMMON_SPI_BUS_H_ */
