#ifndef T3_INVERSION_H
#define T3_INVERSION_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define INVERSION_BAJA_MS       50U
#define INVERSION_MEDIA_MS      100U
#define INVERSION_MAX_MS        200U
#define INVERSION_MARGEN_MS     250U

typedef enum {
    INVERSION_SEMAFORO = 0,
    INVERSION_MUTEX
} inversion_cerrojo_t;

/* Parametros de una prueba. */
typedef struct {
    inversion_cerrojo_t cerrojo;
    uint32_t baja_ms;
    uint32_t media_ms;
} inversion_config_t;

/* Resultados de una prueba completa. */
typedef struct {
    inversion_config_t config;

    bool baja_tomo;
    bool alta_tomo;

    uint32_t prioridad_durante;
    uint32_t prioridad_despues;

    uint32_t plazo_ms;

    uint32_t vueltas_baja;
    uint32_t vueltas_media;
    uint32_t calibracion_us;

    int64_t espera_alta_us;
    int64_t retencion_baja_us;

    /* Relativos a la peticion del cerrojo por la alta. */
    int64_t media_inicio_us;
    int64_t media_fin_us;

    uint32_t recurso;
} inversion_resultado_t;

/* Crea los cerrojos y las tres tareas. */
esp_err_t inversion_iniciar(void);

/*
 * Ejecuta una prueba y espera a que terminen las tres tareas.
 * Funcion destinada exclusivamente a la tarea de consola.
 */
esp_err_t inversion_ejecutar(
    const inversion_config_t *config,
    inversion_resultado_t *resultado
);

#endif