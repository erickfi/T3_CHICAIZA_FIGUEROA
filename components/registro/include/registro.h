#ifndef T3_REGISTRO_H
#define T3_REGISTRO_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define REGISTRO_PLAZO_MS 10U

/* Copia publica de una medida completa. */
typedef struct {
    float temperatura_c;
    float presion_hpa;
    float humedad_pct;
    int64_t instante_us;

    /* Metadato para conservar compatibilidad con BMP280. */
    bool tiene_humedad;
} registro_medida_t;

/* Contadores de diagnostico de P1. */
typedef struct {
    uint32_t escrituras;
    uint32_t lecturas;
    uint32_t coherentes;
    uint32_t mezcladas;
    uint32_t vacias;
    uint32_t vencidas_lectura;
    uint32_t vencidas_escritura;
    uint64_t escritura_max_us;
} registro_cuentas_t;

/* Configuracion y estadisticas visibles desde la consola. */
typedef struct {
    bool usar_mutex;
    uint32_t espera_ms;
    uint32_t espera_max_ms;
    registro_cuentas_t cuentas;
} registro_info_t;

/* Inicializacion anterior a la creacion de las tareas. */
esp_err_t registro_iniciar(uint32_t periodo_sensor_ms);

/* Funciones de acceso al recurso compartido. */
esp_err_t registro_escribir(
    const registro_medida_t *medida
);

esp_err_t registro_leer(
    registro_medida_t *medida
);

/* Control del modo de prueba. */
esp_err_t registro_configurar(
    bool usar_mutex,
    uint32_t espera_ms
);

/* Consulta y reinicio de contadores. */
esp_err_t registro_obtener_info(
    registro_info_t *info
);

esp_err_t registro_reiniciar_cuentas(void);

#endif
