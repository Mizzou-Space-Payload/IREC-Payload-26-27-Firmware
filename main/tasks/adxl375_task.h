
/*
 * adxl375_task.h
 *
 * ADXL375 high-G accelerometer acquisition task.
 */

#pragma once

#ifndef MAIN_TASKS_ADXL375_TASK_H_
#define MAIN_TASKS_ADXL375_TASK_H_

#include "esp_err.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "flight_state_task.h"

#include "common/payload_data.h"


/*
 * Creates and starts the ADXL375 acquisition task.
 *
 * sensor_queue: Shared queue used to publish sensor events.
 * logger_task_handle: Logger task handle used for notifications.
 * system_status: Pointer to shared system status.
 */
esp_err_t adxl375_task_start(
    QueueHandle_t logger_queue,
    QueueHandle_t flight_state_queue,
    TaskHandle_t logger_task_handle,
    system_status_t *system_status,
    TaskHandle_t *task_handle_out,
    SemaphoreHandle_t system_status_mutex
);

#endif /* MAIN_TASKS_ADXL375_TASK_H_ */
