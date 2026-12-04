#pragma once

#include "driver/gpio.h"

/* UNICO LUGAR DEL PROYECTO PARA ASIGNAR GPIO. */
#define PIN_LED                  GPIO_NUM_4
#define PIN_PULSADOR             GPIO_NUM_5

/*
 * LED activo a nivel alto.
 * Pulsador con resistencia pull-up externa:
 * liberado = 1, presionado = 0.
 */
#define LED_NIVEL_ENCENDIDO       1
#define PULSADOR_NIVEL_ACTIVO     0

/* Periodo del LED. */
#define LED_PERIODO_MS            1000U

/* Tiempo de antirrebote. */
#define PULSADOR_ANTIRREBOTE_MS   20U

/* Pines del sensor BME280. */
#define PIN_BME280_SDA           GPIO_NUM_8
#define PIN_BME280_SCL           GPIO_NUM_9

/* Direccion I2C de 7 bits. */
#define BME280_DIRECCION         0x77U

/* Periodo de lectura y publicacion. */
#define BME280_PERIODO_MS        1000U