/*
 * environmental_task.h
 *
 * Environmental sensor acquisition task.
 *
 * Handles:
 * BMP390 (also publishes to the flight-state queue)
 * BME688
 * TMP117
 */

#pragma once

#include "esp_err.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "common/payload_data.h"   /* must match the path used in the .c file */

/*
 * Creates and starts the environmental acquisition task.
 *
 * flight_state_queue: Queue of flight_state_input_t; the BMP390 publishes here.
 * logger_queue: Shared queue of sensor_event_t; all sensors publish here.
 * logger_task_handle: Logger task handle used for notifications.
 * system_status: Pointer to shared system status.
 * task_handle_out: Receives the created task handle.
 * system_status_mutex: Protects all access to system_status.
 */
esp_err_t environmental_task_start(
    QueueHandle_t flight_state_queue,
    QueueHandle_t logger_queue,
    TaskHandle_t logger_task_handle,
    system_status_t *system_status,
    TaskHandle_t *task_handle_out,
    SemaphoreHandle_t system_status_mutex
);
