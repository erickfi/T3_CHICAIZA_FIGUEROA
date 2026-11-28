#ifndef T3_PULSADOR_H
#define T3_PULSADOR_H

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

/* Configuracion del pulsador. */
typedef struct {
    gpio_num_t gpio;
    int nivel_activo;
    uint32_t antirrebote_ms;
} pulsador_config_t;


/* Estado general, compatible con el Taller 2. */
typedef struct {
    uint32_t pulsaciones;
    uint32_t flancos_perdidos;
} pulsador_estado_t;


/* T3 - P3: estadisticas de latencia. */
typedef struct {
    uint32_t muestras;
    uint32_t minima_us;
    uint32_t maxima_us;
    uint64_t suma_us;

    /* Avisos encontrados pendientes al volver a esperar. */
    uint32_t avisos_ocupada;
} pulsador_latencia_t;


/*
 * Callback ejecutado desde la tarea del pulsador.
 * Nunca desde la rutina de interrupcion.
 */
typedef void (*pulsador_callback_t)(void *contexto);


esp_err_t pulsador_registrar_callback(
    pulsador_callback_t callback,
    void *contexto
);

esp_err_t pulsador_iniciar(
    const pulsador_config_t *config
);

esp_err_t pulsador_obtener_estado(
    pulsador_estado_t *estado
);


/* T3 - P3: consultar las estadisticas de latencia. */
esp_err_t pulsador_obtener_latencia(
    pulsador_latencia_t *latencia
);


/* T3 - P3: poner a cero las estadisticas. */
esp_err_t pulsador_reiniciar_latencia(void);


/*
 * T3 - P3: consultar el contador de flancos.
 *
 * Si reiniciar=true, devuelve el valor anterior
 * y lo pone a cero en la misma seccion critica.
 */
esp_err_t pulsador_leer_flancos(
    uint32_t *flancos,
    bool reiniciar
);

#endif