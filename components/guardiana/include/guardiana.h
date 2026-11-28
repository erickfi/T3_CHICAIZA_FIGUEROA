#ifndef T3_GUARDIANA_H
#define T3_GUARDIANA_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#define GUARDIANA_LONGITUD_COLA 32U

/* Tipos de sucesos que recibe la guardiana. */
typedef enum {
    GUARDIANA_MEDIDA = 0,
    GUARDIANA_ERROR_LECTURA,
    GUARDIANA_ERROR_PUBLICACION,
    GUARDIANA_FLANCO
} guardiana_tipo_t;


/* Mensaje copiado por valor a la cola. */
typedef struct {
    int64_t instante_us;
    guardiana_tipo_t tipo;
    uint32_t numero;
    esp_err_t error;
} guardiana_mensaje_t;


/* Estadisticas acumuladas desde el arranque. */
typedef struct {
    uint32_t envios_sensor;
    uint32_t fallidos_sensor;

    uint32_t envios_isr;
    uint32_t fallidos_isr;

    uint32_t recibidos_sensor;
    uint32_t recibidos_isr;
    uint32_t recibidos;

    uint32_t longitud;
    uint32_t ocupacion_actual;
    uint32_t ocupacion_maxima;
} guardiana_estado_t;


/* Crear la cola y la tarea consumidora. */
esp_err_t guardiana_iniciar(void);


/* Envio desde la tarea propietaria del sensor. */
bool guardiana_enviar_sensor(
    guardiana_tipo_t tipo,
    int64_t instante_us,
    uint32_t numero,
    esp_err_t error
);


/* Envio exclusivamente desde la ISR del pulsador. */
bool guardiana_enviar_flanco_isr(
    int64_t instante_us,
    uint32_t numero,
    BaseType_t *despertada
);


/* Consulta de contadores y ocupacion. */
esp_err_t guardiana_obtener_estado(
    guardiana_estado_t *estado
);

#endif