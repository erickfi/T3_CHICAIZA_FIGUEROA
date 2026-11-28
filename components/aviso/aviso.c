#include "aviso.h"

#include <stdbool.h>
#include <stdint.h>

#include "registro.h"
#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define AVISO_PERIODO_MS     97U
#define AVISO_UMBRAL_C       25.0f
#define AVISO_PRIORIDAD      4U
#define AVISO_PILA           4096U
#define AVISO_NUCLEO         1

static const char *TAG = "AVISO";

static TaskHandle_t s_tarea = NULL;


static void tarea_aviso(void *argumento)
{
    (void)argumento;

    TickType_t referencia = xTaskGetTickCount();

    const TickType_t periodo =
        pdMS_TO_TICKS(AVISO_PERIODO_MS);

    bool primera = true;
    bool sobre_umbral = false;

    int64_t ultimo_instante = 0;

    for (;;) {

        /* Activacion periodica sin deriva acumulada. */
        xTaskDelayUntil(&referencia, periodo);

        registro_medida_t medida;

        esp_err_t err = registro_leer(&medida);

        /*
         * Si la lectura vence, esta vacia o mezcla
         * medidas, se reintenta en la siguiente vuelta.
         *
         * El componente registro ya contabiliza el error.
         */
        if (err != ESP_OK) {
            continue;
        }

        /*
         * El aviso lee mas deprisa que el sensor.
         * No se procesa dos veces la misma medida.
         */
        if (!primera &&
            medida.instante_us == ultimo_instante) {

            continue;
        }

        ultimo_instante = medida.instante_us;

        const bool actual =
            medida.temperatura_c >= AVISO_UMBRAL_C;

        /*
         * La primera medida establece la referencia.
         * No constituye por si sola un cruce.
         */
        if (primera) {

            sobre_umbral = actual;
            primera = false;

            continue;
        }

        if (actual && !sobre_umbral) {

            ESP_LOGI(
                TAG,
                "Cruce ascendente: T=%.2f C; umbral=%.2f C",
                (double)medida.temperatura_c,
                (double)AVISO_UMBRAL_C
            );

        } else if (!actual && sobre_umbral) {

            ESP_LOGI(
                TAG,
                "Cruce descendente: T=%.2f C; umbral=%.2f C",
                (double)medida.temperatura_c,
                (double)AVISO_UMBRAL_C
            );
        }

        sobre_umbral = actual;
    }
}


esp_err_t aviso_iniciar(void)
{
    if (s_tarea != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (pdMS_TO_TICKS(AVISO_PERIODO_MS) == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    if (xTaskCreatePinnedToCore(
            tarea_aviso,
            "aviso",
            AVISO_PILA,
            NULL,
            AVISO_PRIORIDAD,
            &s_tarea,
            AVISO_NUCLEO
        ) != pdPASS) {

        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(
        TAG,
        "Periodo=%u ms, umbral=%.2f C, CPU%d, prioridad=%u",
        (unsigned)AVISO_PERIODO_MS,
        (double)AVISO_UMBRAL_C,
        AVISO_NUCLEO,
        (unsigned)AVISO_PRIORIDAD
    );

    return ESP_OK;
}
