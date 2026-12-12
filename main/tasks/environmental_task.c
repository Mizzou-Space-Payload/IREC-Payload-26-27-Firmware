/*
 * environmental_task.c
 *
 *  Created on: Nov 5, 2026
 *      Author: sir_l
 *  Edited on: Dec 2, 2026
 *//*
 * Desc:
 * 	Environmental acquisition task. One FreeRTOS task manages three sensors
 * 	that share the existing I2C bus:
 * 		BMP390	pressure / temperature		25-50 Hz
 * 		BME688	temp / hum / press / gas	1-5 Hz
 * 		TMP117	temperature					1 Hz
 *
 * 	Each sensor has its own schedule (next_due tick). The slowest sensor never
 * 	limits the others: the task sleeps only until the EARLIEST due time, then
 * 	services whichever sensors are due.
 *
 * 	For each successful measurement the task will:
 * 		I	populate the sensor's data structure via its driver
 * 		II	package it into its own sensor_event_t
 * 		III	send the event to the shared logger queue
 * 		IV	notify the logger task only if the queue send succeeded
 * 		V	track success/failure per sensor in system_status
 *      VI  BMP390 also sends a flight_state_input_t to the flight-state queue;
 *          drops from either queue increment dropped_packet_count
 *
 * 	No I2C controller initialized
 *  Drivers use the already initialized shared bus
 *
 * Functions modeled after adxl375_task.c file
 */


#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>


#include "esp_err.h"
#include "esp_log.h"


#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"


#include "environmental_task.h"
#include "payload_data.h"


#include "drivers/bmp390_driver.h"
#include "drivers/bme688_driver.h"
#include "drivers/tmp117_driver.h"


static const char *TAG = "ENV_TASK";


/* Sampling configuration (initial targets)------------------------------*/


#define ENV_BMP390_PERIOD_MS	20U		/* 50 Hz (use 40 for 25 Hz) */
#define ENV_BME688_PERIOD_MS	500U	/* 2 Hz  (1-5 Hz => 1000..200) */
#define ENV_TMP117_PERIOD_MS	1000U	/* 1 Hz */


#define ENV_TASK_STACK_BYTES	6144U
#define ENV_TASK_PRIORITY		4U


/* Types------------------------------------------------------------------*/


typedef struct {
	QueueHandle_t logger_queue;
	QueueHandle_t flight_state_queue;	/* BMP390 publishes flight_state_input_t here */
	TaskHandle_t logger_task_handle;
	system_status_t *system_status;
	SemaphoreHandle_t system_status_mutex;
} env_task_config_t;


/* Independent schedule for one sensor */
typedef struct {
	TickType_t period;		/* ticks between samples */
	TickType_t next_due;	/* absolute tick of next sample */
	bool enabled;			/* false if driver init failed */
} sensor_timer_t;


/* Static storage: no malloc (R3) */
static env_task_config_t env_config;
static bool env_bmp390_enabled = false;
static bool env_bme688_enabled = false;
static bool env_tmp117_enabled = false;
static bool env_task_started = false;


static void environmental_task(void *pvParameters);




/* Timing helpers----------------------------------------------------------*/


/* Wrap-safe "now >= due" for a 32-bit tick counter */
static bool timer_is_due(const sensor_timer_t *t, TickType_t now)
{
	if (t == NULL || !t->enabled) {
		return false;
	}
	return (TickType_t)(now - t->next_due) <= (TickType_t)0x7FFFFFFFU;
}


/* Advance the schedule by one period; resync if we fell behind (no burst) */
static void timer_advance(sensor_timer_t *t, TickType_t now)
{
	if (t == NULL) {
		return;
	}
	t->next_due += t->period;
	if (timer_is_due(t, now)) {
		t->next_due = now + t->period;
	}
}


static void timer_init(sensor_timer_t *t, uint32_t period_ms, bool enabled, TickType_t now)
{
	if (t == NULL) {
		return;
	}
	t->period = pdMS_TO_TICKS(period_ms);
	if (t->period == 0U) {
		t->period = 1U;
	}
	t->next_due = now;
	t->enabled = enabled;
}


/* Ticks from now until this timer is due (0 if already due) */
static TickType_t timer_ticks_left(const sensor_timer_t *t, TickType_t now)
{
	if (t == NULL || !t->enabled) {
		return portMAX_DELAY;
	}
	if (timer_is_due(t, now)) {
		return 0U;
	}
	return (TickType_t)(t->next_due - now);
}


/* Queue + status helpers-------------------------------------------------*/

/* Increment shared dropped-packet counter under the status mutex */
static void record_drop(const env_task_config_t *cfg)
{
	if (xSemaphoreTake(cfg->system_status_mutex, portMAX_DELAY) == pdTRUE) {
		cfg->system_status->dropped_packet_count++;
		xSemaphoreGive(cfg->system_status_mutex);
	}
}


static bool publish_event(const env_task_config_t *cfg, const sensor_event_t *event)
{
	if (cfg == NULL || event == NULL) {
		return false;
	}

	if (xQueueSend(cfg->logger_queue, event, 0) != pdPASS) {
		record_drop(cfg);
		return false;
	}

	if (cfg->logger_task_handle != NULL) {
		(void)xTaskNotifyGive(cfg->logger_task_handle);
	}
	return true;
}

/* BMP390 only: send a flight_state_input_t to the flight-state queue */
static bool publish_flight_state(const env_task_config_t *cfg, const barometer_data_t *sample)
{
	if (cfg == NULL || sample == NULL) {
		return false;
	}

	flight_state_input_t input = {0};
	input.type = FLIGHT_INPUT_BMP390;
	input.data.baro_data = *sample;

	if (xQueueSend(cfg->flight_state_queue, &input, 0) != pdPASS) {
		record_drop(cfg);
		return false;
	}
	return true;
}


/* Per-sensor status. Field names must match system_status_t. */
static void report_bmp390(const env_task_config_t *cfg, bool ok)
{
	if (cfg == NULL) {
		return;
	}
	if (xSemaphoreTake(cfg->system_status_mutex, portMAX_DELAY) == pdTRUE) {
		cfg->system_status->barometer_ok = ok;
        if (!ok) {
	        cfg->system_status->barometer_read_fail_count++;
        }
		xSemaphoreGive(cfg->system_status_mutex);
	}
}


static void report_bme688(const env_task_config_t *cfg, bool ok)
{
	if (cfg == NULL) {
		return;
	}
	if (xSemaphoreTake(cfg->system_status_mutex, portMAX_DELAY) == pdTRUE) {
		cfg->system_status->bme688_ok = ok;
		if (!ok) {
			cfg->system_status->bme688_read_fail_count++;
		}
		xSemaphoreGive(cfg->system_status_mutex);
	}
}


static void report_tmp117(const env_task_config_t *cfg, bool ok)
{
	if (cfg == NULL) {
		return;
	}
	if (xSemaphoreTake(cfg->system_status_mutex, portMAX_DELAY) == pdTRUE) {
		cfg->system_status->tmp117_ok = ok;
		if (!ok) {
			cfg->system_status->tmp117_read_fail_count++;
		}
		xSemaphoreGive(cfg->system_status_mutex);
	}
}


/* One sample per sensor-------------------------------------------------*/


static void sample_bmp390(const env_task_config_t *cfg) // updated to publish both queues
{
	barometer_data_t sample = {0};

	if (cfg == NULL) {
		return;
	}

	if (!bmp390_read(&sample) || !sample.valid) {
		report_bmp390(cfg, false);
		return;
	}

	report_bmp390(cfg, true);

	/* Logger gets every sample */
	sensor_event_t event = {0};
	event.sensor_id = SENSOR_ID_BMP390;
	event.data.baro_data = sample;
	(void)publish_event(cfg, &event);

	/* Flight-state task gets a copy; a failure here must not affect logging */
	(void)publish_flight_state(cfg, &sample);
}


static void sample_bme688(const env_task_config_t *cfg)
{
	bme688_data_t sample = {0};


	if (cfg == NULL) {
		return;
	}


	if (!bme688_read(&sample) || !sample.valid) {
		report_bme688(cfg, false);
		return;
	}


	report_bme688(cfg, true);


	sensor_event_t event = {0};
	event.sensor_id = SENSOR_ID_BME688;
	event.data.bme688_data = sample;
	(void)publish_event(cfg, &event);
}


static void sample_tmp117(const env_task_config_t *cfg)
{
	tmp117_data_t sample = {0};


	if (cfg == NULL) {
		return;
	}


	if (!tmp117_read(&sample) || !sample.valid) {
		report_tmp117(cfg, false);
		return;
	}


	report_tmp117(cfg, true);


	sensor_event_t event = {0};
	event.sensor_id = SENSOR_ID_TMP117;
	event.data.tmp117_data = sample;
	(void)publish_event(cfg, &event);
}


/* Start------------------------------------------------------------------*/


esp_err_t environmental_task_start(
	QueueHandle_t flight_state_queue,
	QueueHandle_t logger_queue,
	TaskHandle_t logger_task_handle,
	system_status_t *system_status,
	TaskHandle_t *task_handle_out,
	SemaphoreHandle_t system_status_mutex
) {
	if (logger_queue == NULL || flight_state_queue == NULL ||
		system_status == NULL || task_handle_out == NULL ||
		system_status_mutex == NULL) {
		return ESP_ERR_INVALID_ARG;
	}


	if (env_task_started) {
		return ESP_ERR_INVALID_STATE;
	}


	*task_handle_out = NULL;


	/* Init each sensor independently; one failure must not stop the others.
	 * Drivers use the existing shared I2C bus (no bus init here). */
	env_bmp390_enabled = bmp390_init();
	env_bme688_enabled = bme688_init();
	env_tmp117_enabled = tmp117_init();


	if (!env_bmp390_enabled) { ESP_LOGE(TAG, "BMP390 init failed"); }
	if (!env_bme688_enabled) { ESP_LOGE(TAG, "BME688 init failed"); }
	if (!env_tmp117_enabled) { ESP_LOGE(TAG, "TMP117 init failed"); }


	if (xSemaphoreTake(system_status_mutex, portMAX_DELAY) == pdTRUE) {
		system_status->barometer_ok = env_bmp390_enabled;
		system_status->bme688_ok = env_bme688_enabled;
		system_status->tmp117_ok = env_tmp117_enabled;
		xSemaphoreGive(system_status_mutex);
	}


	/* Only fail outright if there is nothing to acquire */
	if (!env_bmp390_enabled && !env_bme688_enabled && !env_tmp117_enabled) {
		return ESP_FAIL;
	}


	env_config.logger_queue = logger_queue;
	env_config.flight_state_queue = flight_state_queue;
	env_config.logger_task_handle = logger_task_handle;
	env_config.system_status = system_status;
	env_config.system_status_mutex = system_status_mutex;


	BaseType_t result = xTaskCreate(
		environmental_task,
		"ENV TASK",
		ENV_TASK_STACK_BYTES,
		&env_config,
		ENV_TASK_PRIORITY,
		task_handle_out
	);


	if (result != pdPASS) {
		ESP_LOGE(TAG, "Failed to create environmental task");
		return ESP_FAIL;
	}


	env_task_started = true;
	ESP_LOGI(TAG, "Environmental task created (BMP390=%d BME688=%d TMP117=%d)",
			 (int)env_bmp390_enabled, (int)env_bme688_enabled, (int)env_tmp117_enabled);
	return ESP_OK;
}


/* Task-------------------------------------------------------------------*/


static void environmental_task(void *pvParameters)
{
	const env_task_config_t cfg = *(const env_task_config_t *)pvParameters;


	sensor_timer_t bmp_timer;
	sensor_timer_t bme_timer;
	sensor_timer_t tmp_timer;


	const TickType_t start = xTaskGetTickCount();
	timer_init(&bmp_timer, ENV_BMP390_PERIOD_MS, env_bmp390_enabled, start);
	timer_init(&bme_timer, ENV_BME688_PERIOD_MS, env_bme688_enabled, start);
	timer_init(&tmp_timer, ENV_TMP117_PERIOD_MS, env_tmp117_enabled, start);


	ESP_LOGI(TAG, "Environmental task started");


	while (1) {
		TickType_t now = xTaskGetTickCount();


		/* Service each sensor ONLY when its own schedule says so */
		if (timer_is_due(&bmp_timer, now)) {
			sample_bmp390(&cfg);
			timer_advance(&bmp_timer, xTaskGetTickCount());
		}
		if (timer_is_due(&bme_timer, now)) {
			sample_bme688(&cfg);
			timer_advance(&bme_timer, xTaskGetTickCount());
		}
		if (timer_is_due(&tmp_timer, now)) {
			sample_tmp117(&cfg);
			timer_advance(&tmp_timer, xTaskGetTickCount());
		}


		/* Sleep until the earliest next due time (at least 1 tick) */
		now = xTaskGetTickCount();
		TickType_t wait = timer_ticks_left(&bmp_timer, now);
		TickType_t w2 = timer_ticks_left(&bme_timer, now);
		TickType_t w3 = timer_ticks_left(&tmp_timer, now);
		if (w2 < wait) { wait = w2; }
		if (w3 < wait) { wait = w3; }
		if (wait == 0U) { wait = 1U; }
		if (wait == portMAX_DELAY) { wait = pdMS_TO_TICKS(1000U); }


		vTaskDelay(wait);
	}
}
