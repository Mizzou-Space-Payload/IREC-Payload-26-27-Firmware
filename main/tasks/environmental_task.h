/*
 * environmental_task.h
 *
 * Environmental sensor acquisition task
 * Edited: Dec 2, 2026
 *
 * Handles:
 * BMP390
 * BME688
 * TMP117
 */

#pragma once

#ifndef MAIN_TASKS_ENVIRONMENTAL_TASK_H_
#define MAIN_TASKS_ENVIRONMENTAL_TASK_H_

#include "esp_err.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "common/payload_data.h"


/*
 * Initializes the environmental sensors and starts the acquisition task
 *
 * flight_state_queue: Reserved for future use (must be non-NULL)
 * logger_queue: Shared queue used to publish sensor events
 * logger_task_handle: Logger task handle used for notifications
 * system_status: Pointer to shared system status
 * task_handle_out: Receives the created task's handle
 * system_status_mutex: Mutex protecting system_status
 *
 * Returns ESP_OK on success, ESP_ERR_INVALID_ARG on a NULL argument,
 * ESP_ERR_INVALID_STATE if already started, ESP_FAIL if all sensors
 * fail init or the task cannot be created.
 */

esp_err_t environmental_task_start(
	QueueHandle_t flight_state_queue,
	QueueHandle_t logger_queue,
	TaskHandle_t logger_task_handle,
	system_status_t *system_status,
	TaskHandle_t *task_handle_out,
	SemaphoreHandle_t system_status_mutex
);

#endif /* MAIN_TASKS_ENVIRONMENTAL_TASK_H_ */
