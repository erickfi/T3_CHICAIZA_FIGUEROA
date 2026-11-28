#include "pulsador.h"
#include "guardiana.h"

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "esp_timer.h"
#include "esp_log.h"

#define PULSADOR_NUCLEO       0
#define PULSADOR_PRIORIDAD    10U
#define PULSADOR_PILA         3072U

static const char *TAG = "PULSADOR";


/* ---------------------------------------------------------
 * CONFIGURACION Y OBJETOS FREERTOS
 * --------------------------------------------------------- */

static SemaphoreHandle_t s_semaforo = NULL;
static TaskHandle_t s_tarea = NULL;

static gpio_num_t s_gpio;
static int s_nivel_activo;
static uint32_t s_antirrebote_ms;

static bool s_iniciado = false;


/* ---------------------------------------------------------
 * CONTADORES DE FLANCOS
 * --------------------------------------------------------- */

static portMUX_TYPE s_mux_flancos =
    portMUX_INITIALIZER_UNLOCKED;

/* Contador reiniciable desde la consola de P3. */
static uint32_t s_flancos = 0U;

static uint32_t s_flancos_perdidos = 0U;

/*
 * T3 - P4:
 * Numero de flanco desde el arranque.
 * Independiente del contador reiniciable de P3.
 * Solo lo modifica la ISR.
 */
static uint32_t s_numero_flanco = 0U;


/* ---------------------------------------------------------
 * AVISO PENDIENTE DE P3
 * --------------------------------------------------------- */

static portMUX_TYPE s_mux_aviso =
    portMUX_INITIALIZER_UNLOCKED;

static uint32_t s_instante_flanco_us = 0U;
static bool s_pendiente = false;


/* ---------------------------------------------------------
 * ESTADO Y ESTADISTICAS
 * --------------------------------------------------------- */

static portMUX_TYPE s_mux_estado =
    portMUX_INITIALIZER_UNLOCKED;

static uint32_t s_pulsaciones = 0U;

static pulsador_latencia_t s_latencia;

static pulsador_callback_t s_callback = NULL;
static void *s_contexto_callback = NULL;


/* ---------------------------------------------------------
 * RUTINA DE INTERRUPCION
 * --------------------------------------------------------- */

static void pulsador_isr(void *argumento)
{
    (void)argumento;

    /*
     * Capturar el instante UNA SOLA VEZ.
     *
     * P3 utiliza los 32 bits inferiores.
     * P4 conserva el instante completo de 64 bits.
     */
    const int64_t instante_us =
        esp_timer_get_time();

    /*
     * Variable comun para las dos operaciones FromISR.
     * Se inicializa una sola vez.
     */
    BaseType_t despertada = pdFALSE;

    bool publicar = false;


    /* -----------------------------------------------------
     * P3: AVISO MEDIANTE SEMAFORO BINARIO
     * ----------------------------------------------------- */

    if (uxSemaphoreGetCountFromISR(s_semaforo) == 0U) {

        portENTER_CRITICAL_ISR(&s_mux_aviso);

        if (!s_pendiente) {

            s_instante_flanco_us =
                (uint32_t)instante_us;

            s_pendiente = true;
            publicar = true;
        }

        portEXIT_CRITICAL_ISR(&s_mux_aviso);
    }

    bool enviado = false;

    if (publicar) {

        enviado = (
            xSemaphoreGiveFromISR(
                s_semaforo,
                &despertada
            ) == pdTRUE
        );
    }


    /* -----------------------------------------------------
     * CONTADORES P3
     * ----------------------------------------------------- */

    portENTER_CRITICAL_ISR(&s_mux_flancos);

    ++s_flancos;

    if (!enviado) {

        ++s_flancos_perdidos;
    }

    portEXIT_CRITICAL_ISR(&s_mux_flancos);


    /* -----------------------------------------------------
     * P4: ENVIO DE TODOS LOS FLANCOS A LA GUARDIANA
     * ----------------------------------------------------- */

    const uint32_t numero =
        ++s_numero_flanco;

    /*
     * Enviar incluso si el semaforo de P3 ya estaba
     * disponible y no se genero un nuevo aviso.
     *
     * No reiniciar despertada.
     * No escribir por UART desde la ISR.
     */
    (void)guardiana_enviar_flanco_isr(
        instante_us,
        numero,
        &despertada
    );


    /*
     * Solicitar el cambio UNA SOLA VEZ al final.
     *
     * Tanto P3 como P4 pueden haber despertado
     * una tarea de mayor prioridad.
     */
    if (despertada == pdTRUE) {

        portYIELD_FROM_ISR();
    }
}


/* ---------------------------------------------------------
 * ACTUALIZACION DE ESTADISTICAS P3
 * --------------------------------------------------------- */

static void registrar_latencia(
    uint32_t latencia_us
)
{
    portENTER_CRITICAL(&s_mux_estado);

    if (s_latencia.muestras == 0U ||
        latencia_us < s_latencia.minima_us) {

        s_latencia.minima_us = latencia_us;
    }

    if (s_latencia.muestras == 0U ||
        latencia_us > s_latencia.maxima_us) {

        s_latencia.maxima_us = latencia_us;
    }

    s_latencia.suma_us += latencia_us;

    ++s_latencia.muestras;

    portEXIT_CRITICAL(&s_mux_estado);
}


static void registrar_aviso_ocupada(void)
{
    portENTER_CRITICAL(&s_mux_estado);

    ++s_latencia.avisos_ocupada;

    portEXIT_CRITICAL(&s_mux_estado);
}


/* ---------------------------------------------------------
 * TAREA DEL PULSADOR
 * --------------------------------------------------------- */

static void tarea_pulsador(void *argumento)
{
    (void)argumento;

    int64_t ultimo_cambio_us = -1;

    bool estaba_pulsado =
        (gpio_get_level(s_gpio) == s_nivel_activo);

    const int64_t guarda_us =
        (int64_t)s_antirrebote_ms * 1000LL;

    for (;;) {

        /*
         * Un aviso ya pendiente no representa
         * latencia de despertar de la tarea.
         */
        const bool aviso_pendiente =
            uxSemaphoreGetCount(s_semaforo) != 0U;

        if (xSemaphoreTake(
                s_semaforo,
                portMAX_DELAY
            ) != pdTRUE) {

            continue;
        }

        /*
         * Copiar primero el instante del flanco.
         */
        uint32_t flanco_us;

        portENTER_CRITICAL(&s_mux_aviso);

        flanco_us = s_instante_flanco_us;
        s_pendiente = false;

        portEXIT_CRITICAL(&s_mux_aviso);

        /*
         * Leer despues el reloj.
         */
        const int64_t ahora_us =
            esp_timer_get_time();

        const uint32_t latencia_us =
            (uint32_t)ahora_us - flanco_us;

        const int64_t instante_us =
            ahora_us - (int64_t)latencia_us;

        if (aviso_pendiente) {

            registrar_aviso_ocupada();

        } else {

            registrar_latencia(latencia_us);
        }


        /* -------------------------------------------------
         * ANTIRREBOTE
         * ------------------------------------------------- */

        if (ultimo_cambio_us >= 0 &&
            (instante_us - ultimo_cambio_us) <
                guarda_us) {

            continue;
        }

        vTaskDelay(
            pdMS_TO_TICKS(s_antirrebote_ms)
        );

        const bool esta_pulsado =
            (gpio_get_level(s_gpio) == s_nivel_activo);

        if (esta_pulsado == estaba_pulsado) {

            continue;
        }

        estaba_pulsado = esta_pulsado;
        ultimo_cambio_us = instante_us;

        if (esta_pulsado) {

            portENTER_CRITICAL(&s_mux_estado);

            ++s_pulsaciones;

            portEXIT_CRITICAL(&s_mux_estado);

            /*
             * No imprimir aqui los flancos.
             * Su salida corresponde a la guardiana.
             *
             * Mantener el comportamiento del LED.
             */
            if (s_callback != NULL) {

                s_callback(s_contexto_callback);
            }
        }
    }
}


/* ---------------------------------------------------------
 * REGISTRO DEL CALLBACK
 * --------------------------------------------------------- */

esp_err_t pulsador_registrar_callback(
    pulsador_callback_t callback,
    void *contexto
)
{
    if (callback == NULL) {

        return ESP_ERR_INVALID_ARG;
    }

    if (s_iniciado || s_tarea != NULL) {

        return ESP_ERR_INVALID_STATE;
    }

    s_callback = callback;
    s_contexto_callback = contexto;

    return ESP_OK;
}


/* ---------------------------------------------------------
 * INICIALIZACION
 * --------------------------------------------------------- */

esp_err_t pulsador_iniciar(
    const pulsador_config_t *config
)
{
    if (config == NULL ||
        s_semaforo != NULL ||
        (int)config->gpio < 0 ||
        (int)config->gpio >= 64 ||
        (config->nivel_activo != 0 &&
         config->nivel_activo != 1) ||
        config->antirrebote_ms == 0U ||
        pdMS_TO_TICKS(config->antirrebote_ms) == 0) {

        return ESP_ERR_INVALID_ARG;
    }

    /*
     * La ISR y la tarea deben estar en CPU0.
     */
    if (xPortGetCoreID() != PULSADOR_NUCLEO) {

        ESP_LOGE(
            TAG,
            "Inicializacion del pulsador fuera de CPU0"
        );

        return ESP_ERR_INVALID_STATE;
    }

    s_gpio = config->gpio;
    s_nivel_activo = config->nivel_activo;
    s_antirrebote_ms = config->antirrebote_ms;

    s_flancos = 0U;
    s_flancos_perdidos = 0U;
    s_numero_flanco = 0U;
    s_pulsaciones = 0U;

    s_instante_flanco_us = 0U;
    s_pendiente = false;

    s_latencia = (pulsador_latencia_t){0};

    /*
     * El semaforo debe existir antes de la ISR.
     */
    s_semaforo = xSemaphoreCreateBinary();

    if (s_semaforo == NULL) {

        return ESP_ERR_NO_MEM;
    }

    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << s_gpio),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };

    esp_err_t error = gpio_config(&cfg);

    if (error != ESP_OK) {

        goto error_semaforo;
    }

    if (xTaskCreatePinnedToCore(
            tarea_pulsador,
            "tarea_pulsador",
            PULSADOR_PILA,
            NULL,
            PULSADOR_PRIORIDAD,
            &s_tarea,
            PULSADOR_NUCLEO
        ) != pdPASS) {

        error = ESP_ERR_NO_MEM;

        goto error_semaforo;
    }

    error = gpio_install_isr_service(0);

    if (error != ESP_OK) {

        goto error_tarea;
    }

    error = gpio_isr_handler_add(
        s_gpio,
        pulsador_isr,
        NULL
    );

    if (error != ESP_OK) {

        goto error_servicio;
    }

    error = gpio_set_intr_type(
        s_gpio,
        GPIO_INTR_ANYEDGE
    );

    if (error != ESP_OK) {

        goto error_handler;
    }

    /*
     * Habilitar la interrupcion cuando todos
     * los mecanismos ya estan disponibles.
     */
    error = gpio_intr_enable(s_gpio);

    if (error != ESP_OK) {

        goto error_handler;
    }

    s_iniciado = true;

    ESP_LOGI(
        TAG,
        "GPIO=%d; pulsado=%d; antirrebote=%lu ms",
        (int)s_gpio,
        s_nivel_activo,
        (unsigned long)s_antirrebote_ms
    );

    ESP_LOGI(
        TAG,
        "P3/P4: semaforo y cola; CPU%d; prioridad=%u",
        PULSADOR_NUCLEO,
        (unsigned)PULSADOR_PRIORIDAD
    );

    return ESP_OK;


error_handler:

    gpio_intr_disable(s_gpio);
    gpio_isr_handler_remove(s_gpio);


error_servicio:

    gpio_uninstall_isr_service();


error_tarea:

    vTaskDelete(s_tarea);
    s_tarea = NULL;


error_semaforo:

    vSemaphoreDelete(s_semaforo);
    s_semaforo = NULL;

    return error;
}


/* ---------------------------------------------------------
 * ESTADO GENERAL
 * --------------------------------------------------------- */

esp_err_t pulsador_obtener_estado(
    pulsador_estado_t *estado
)
{
    if (estado == NULL) {

        return ESP_ERR_INVALID_ARG;
    }

    if (!s_iniciado) {

        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&s_mux_estado);

    estado->pulsaciones = s_pulsaciones;

    portEXIT_CRITICAL(&s_mux_estado);

    portENTER_CRITICAL(&s_mux_flancos);

    estado->flancos_perdidos =
        s_flancos_perdidos;

    portEXIT_CRITICAL(&s_mux_flancos);

    return ESP_OK;
}


/* ---------------------------------------------------------
 * CONSULTA DE LATENCIA
 * --------------------------------------------------------- */

esp_err_t pulsador_obtener_latencia(
    pulsador_latencia_t *latencia
)
{
    if (latencia == NULL) {

        return ESP_ERR_INVALID_ARG;
    }

    if (!s_iniciado) {

        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&s_mux_estado);

    *latencia = s_latencia;

    portEXIT_CRITICAL(&s_mux_estado);

    return ESP_OK;
}


/* ---------------------------------------------------------
 * REINICIO DE LATENCIA
 * --------------------------------------------------------- */

esp_err_t pulsador_reiniciar_latencia(void)
{
    if (!s_iniciado) {

        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&s_mux_estado);

    s_latencia = (pulsador_latencia_t){0};

    portEXIT_CRITICAL(&s_mux_estado);

    return ESP_OK;
}


/* ---------------------------------------------------------
 * CONSULTA Y REINICIO DE FLANCOS P3
 * --------------------------------------------------------- */

esp_err_t pulsador_leer_flancos(
    uint32_t *flancos,
    bool reiniciar
)
{
    if (flancos == NULL) {

        return ESP_ERR_INVALID_ARG;
    }

    if (!s_iniciado) {

        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&s_mux_flancos);

    *flancos = s_flancos;

    if (reiniciar) {

        s_flancos = 0U;
    }

    portEXIT_CRITICAL(&s_mux_flancos);

    return ESP_OK;
}