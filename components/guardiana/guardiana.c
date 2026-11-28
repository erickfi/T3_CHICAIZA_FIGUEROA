#include "guardiana.h"

#include <stddef.h>
#include <inttypes.h>

#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#define GUARDIANA_NUCLEO      1
#define GUARDIANA_PRIORIDAD   4U
#define GUARDIANA_PILA        4096U

static const char *TAG = "GUARDIANA";

static QueueHandle_t s_cola = NULL;
static TaskHandle_t s_tarea = NULL;


/*
 * Protege exclusivamente las estadisticas.
 * No protege los mensajes: FreeRTOS los copia.
 */
static portMUX_TYPE s_mux =
    portMUX_INITIALIZER_UNLOCKED;

static guardiana_estado_t s_estado;


/* ---------------------------------------------------------
 * ENVIO DESDE LA TAREA DEL SENSOR
 * --------------------------------------------------------- */

bool guardiana_enviar_sensor(
    guardiana_tipo_t tipo,
    int64_t instante_us,
    uint32_t numero,
    esp_err_t error
)
{
    if (s_cola == NULL) {
        return false;
    }

    const guardiana_mensaje_t mensaje = {
        .instante_us = instante_us,
        .tipo = tipo,
        .numero = numero,
        .error = error
    };

    /*
     * Politica de cola llena:
     * no bloquear la tarea periodica.
     */
    const BaseType_t enviado = xQueueSend(
        s_cola,
        &mensaje,
        0
    );

    portENTER_CRITICAL(&s_mux);

    ++s_estado.envios_sensor;

    if (enviado != pdTRUE) {
        ++s_estado.fallidos_sensor;
    }

    portEXIT_CRITICAL(&s_mux);

    return enviado == pdTRUE;
}


/* ---------------------------------------------------------
 * ENVIO DESDE LA ISR
 * --------------------------------------------------------- */

bool guardiana_enviar_flanco_isr(
    int64_t instante_us,
    uint32_t numero,
    BaseType_t *despertada
)
{
    if (s_cola == NULL) {
        return false;
    }

    const guardiana_mensaje_t mensaje = {
        .instante_us = instante_us,
        .tipo = GUARDIANA_FLANCO,
        .numero = numero,
        .error = ESP_OK
    };

    /*
     * Utilizar la misma variable despertada que
     * utiliza xSemaphoreGiveFromISR() en P3.
     *
     * No reiniciarla ni solicitar aqui el cambio
     * de tarea.
     */
    const BaseType_t enviado = xQueueSendFromISR(
        s_cola,
        &mensaje,
        despertada
    );

    portENTER_CRITICAL_ISR(&s_mux);

    ++s_estado.envios_isr;

    if (enviado != pdTRUE) {
        ++s_estado.fallidos_isr;
    }

    portEXIT_CRITICAL_ISR(&s_mux);

    return enviado == pdTRUE;
}


/* ---------------------------------------------------------
 * IMPRESION DE SUCESOS
 * --------------------------------------------------------- */

/*
 * Esta funcion solo la llama la tarea guardiana.
 * No se ejecuta con el spinlock tomado.
 */
static void escribir_suceso(
    const guardiana_mensaje_t *mensaje
)
{
    switch (mensaje->tipo) {

        case GUARDIANA_MEDIDA:

            ESP_LOGI(
                TAG,
                "MEDIDA n=%" PRIu32
                " t=%" PRId64 " us",
                mensaje->numero,
                mensaje->instante_us
            );

            break;


        case GUARDIANA_ERROR_LECTURA:

            ESP_LOGI(
                TAG,
                "ERROR_LECTURA n=%" PRIu32
                " t=%" PRId64 " us error=%s",
                mensaje->numero,
                mensaje->instante_us,
                esp_err_to_name(mensaje->error)
            );

            break;


        case GUARDIANA_ERROR_PUBLICACION:

            ESP_LOGI(
                TAG,
                "ERROR_PUBLICACION n=%" PRIu32
                " t=%" PRId64 " us error=%s",
                mensaje->numero,
                mensaje->instante_us,
                esp_err_to_name(mensaje->error)
            );

            break;


        case GUARDIANA_FLANCO:

            ESP_LOGI(
                TAG,
                "FLANCO n=%" PRIu32
                " t=%" PRId64 " us",
                mensaje->numero,
                mensaje->instante_us
            );

            break;


        default:

            ESP_LOGW(TAG, "Tipo de suceso desconocido");

            break;
    }
}


/* ---------------------------------------------------------
 * TAREA GUARDIANA
 * --------------------------------------------------------- */

static void tarea_guardiana(void *argumento)
{
    (void)argumento;

    guardiana_mensaje_t mensaje;

    for (;;) {

        /*
         * La tarea permanece bloqueada hasta
         * que existe un mensaje disponible.
         */
        if (xQueueReceive(
                s_cola,
                &mensaje,
                portMAX_DELAY
            ) != pdTRUE) {

            continue;
        }

        /*
         * Medir justo despues de recibir.
         * Se suma el mensaje que acaba de extraerse.
         */
        uint32_t ocupacion =
            (uint32_t)uxQueueMessagesWaiting(s_cola)
            + 1U;

        if (ocupacion > GUARDIANA_LONGITUD_COLA) {

            ocupacion = GUARDIANA_LONGITUD_COLA;
        }

        portENTER_CRITICAL(&s_mux);

        ++s_estado.recibidos;

        if (mensaje.tipo == GUARDIANA_FLANCO) {

            ++s_estado.recibidos_isr;

        } else {

            ++s_estado.recibidos_sensor;
        }

        if (ocupacion > s_estado.ocupacion_maxima) {

            s_estado.ocupacion_maxima = ocupacion;
        }

        portEXIT_CRITICAL(&s_mux);

        /*
         * Escribir fuera de la seccion critica.
         * Ningun productor tiene que esperar a UART.
         */
        escribir_suceso(&mensaje);
    }
}


/* ---------------------------------------------------------
 * INICIALIZACION
 * --------------------------------------------------------- */

esp_err_t guardiana_iniciar(void)
{
    if (s_cola != NULL || s_tarea != NULL) {

        return ESP_ERR_INVALID_STATE;
    }

    s_estado = (guardiana_estado_t){
        .longitud = GUARDIANA_LONGITUD_COLA
    };

    /*
     * Crear y guardar primero el manejador de la cola.
     */
    s_cola = xQueueCreate(
        GUARDIANA_LONGITUD_COLA,
        sizeof(guardiana_mensaje_t)
    );

    if (s_cola == NULL) {

        return ESP_ERR_NO_MEM;
    }

    /*
     * La cola ya existe cuando comienza la tarea.
     */
    if (xTaskCreatePinnedToCore(
            tarea_guardiana,
            "guardiana",
            GUARDIANA_PILA,
            NULL,
            GUARDIANA_PRIORIDAD,
            &s_tarea,
            GUARDIANA_NUCLEO
        ) != pdPASS) {

        vQueueDelete(s_cola);
        s_cola = NULL;

        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(
        TAG,
        "Cola=%u mensajes; mensaje=%u bytes; CPU%d; prioridad=%u",
        (unsigned)GUARDIANA_LONGITUD_COLA,
        (unsigned)sizeof(guardiana_mensaje_t),
        GUARDIANA_NUCLEO,
        (unsigned)GUARDIANA_PRIORIDAD
    );

    return ESP_OK;
}


/* ---------------------------------------------------------
 * CONSULTA DE ESTADISTICAS
 * --------------------------------------------------------- */

esp_err_t guardiana_obtener_estado(
    guardiana_estado_t *estado
)
{
    if (estado == NULL) {

        return ESP_ERR_INVALID_ARG;
    }

    if (s_cola == NULL) {

        return ESP_ERR_INVALID_STATE;
    }

    /*
     * Obtener una copia coherente de los contadores.
     */
    portENTER_CRITICAL(&s_mux);

    *estado = s_estado;

    portEXIT_CRITICAL(&s_mux);

    /*
     * Consultar FreeRTOS fuera del spinlock propio.
     * La ocupacion puede variar durante la consulta.
     */
    estado->ocupacion_actual =
        (uint32_t)uxQueueMessagesWaiting(s_cola);

    return ESP_OK;
}