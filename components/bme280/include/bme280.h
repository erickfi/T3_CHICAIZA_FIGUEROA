#ifndef T3_BME280_H
#define T3_BME280_H

#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

/* Configuracion que recibe el componente. */
typedef struct {
    gpio_num_t sda;
    gpio_num_t scl;
    uint8_t direccion;
    uint32_t periodo_ms;
} bme280_config_t;

esp_err_t bme280_iniciar(
    const bme280_config_t *config
);

/* Adquiere una medida y la publica en el registro. */
esp_err_t bme280_leer(void);

#endif
