#include "inversion.h"

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#define P2_NUCLEO         1
#define P2_PRIO_BAJA      1U
#define P2_PRIO_MEDIA     2U
#define P2_PRIO_ALTA      3U
#define P2_PILA           3072U

#define CAL_VUELTAS       100000U
#define CAL_REPETICIONES  3U

static TaskHandle_t s_baja = NULL;
static TaskHandle_t s_media = NULL;
static TaskHandle_t s_alta = NULL;

/* Cerrojos que se comparan. */
static SemaphoreHandle_t s_semaforo = NULL;
static SemaphoreHandle_t s_mutex = NULL;

/* Cuenta las tareas que han terminado la prueba. */
static SemaphoreHandle_t s_fin = NULL;

/* Cerrojo seleccionado para la prueba actual. */
static SemaphoreHandle_t s_cerrojo = NULL;

static bool s_iniciado = false;

static inversion_config_t s_config;
static inversion_resultado_t s_resultado;

static uint32_t s_calibracion_us = 0U;

/*
 * Recurso compartido exclusivamente por
 * la tarea baja y la tarea alta.
 */
static uint32_t s_recurso = 0U;

/* Instante de referencia de las medidas. */
static int64_t s_peticion_alta_us = 0;


/* ---------------------------------------------------------
 * TRABAJO DE PROCESADOR
 * --------------------------------------------------------- */

/*
 * Numero fijo de operaciones.
 *
 * volatile impide que el compilador elimine el calculo.
 * La variable es local y no se comparte entre tareas.
 *
 * No se consulta el reloj durante el trabajo:
 * si la tarea es expulsada, el calculo no avanza.
 */
static void calcular(uint32_t vueltas)
{
    volatile uint32_t valor = 1U;

    for (uint32_t i = 0U; i < vueltas; ++i) {

        valor = valor * 1664525U + 1013904223U;
    }

    (void)valor;
}


/*
 * Calibrar una cantidad fija de vueltas en CPU1.
 *
 * Se conserva el menor tiempo de tres ejecuciones
 * para reducir el efecto de otras tareas.
 *
 * La calibracion se realiza antes de tomar el cerrojo.
 */
static uint32_t calibrar(void)
{
    uint32_t minimo_us = UINT32_MAX;

    for (uint32_t i = 0U;
         i < CAL_REPETICIONES;
         ++i) {

        const int64_t inicio = esp_timer_get_time();

        calcular(CAL_VUELTAS);

        const int64_t duracion =
            esp_timer_get_time() - inicio;

        if (duracion > 0 &&
            duracion < (int64_t)minimo_us) {

            minimo_us = (uint32_t)duracion;
        }
    }

    return minimo_us == UINT32_MAX ?
        0U : minimo_us;
}


/* Convertir una duracion nominal en vueltas de calculo. */
static uint32_t calcular_vueltas(uint32_t ms)
{
    if (s_calibracion_us == 0U) {
        return 0U;
    }

    const uint64_t vueltas =
        (uint64_t)ms * 1000ULL * CAL_VUELTAS /
        s_calibracion_us;

    if (vueltas == 0ULL ||
        vueltas > UINT32_MAX) {

        return 0U;
    }

    return (uint32_t)vueltas;
}


/* Avisar a la consola de que una tarea ha terminado. */
static void avisar_fin(void)
{
    BaseType_t resultado = xSemaphoreGive(s_fin);

    configASSERT(resultado == pdTRUE);
    (void)resultado;
}


/* ---------------------------------------------------------
 * TAREA BAJA
 * --------------------------------------------------------- */

static void tarea_baja(void *argumento)
{
    (void)argumento;

    for (;;) {

        /* Esperar una nueva prueba desde la consola. */
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        /*
         * Calibrar solo en la primera prueba.
         * Las siguientes conservan la misma unidad de trabajo.
         */
        if (s_calibracion_us == 0U) {
            s_calibracion_us = calibrar();
        }

        s_resultado.calibracion_us =
            s_calibracion_us;

        s_resultado.vueltas_baja =
            calcular_vueltas(s_config.baja_ms);

        s_resultado.vueltas_media =
            calcular_vueltas(s_config.media_ms);

        /*
         * En caso de fallo, despertar tambien a las
         * otras dos tareas para completar el protocolo.
         */
        if (s_resultado.vueltas_baja == 0U ||
            s_resultado.vueltas_media == 0U) {

            xTaskNotifyGive(s_alta);
            xTaskNotifyGive(s_media);

            avisar_fin();
            continue;
        }

        const TickType_t plazo =
            pdMS_TO_TICKS(s_resultado.plazo_ms);

        /* La baja toma primero el recurso. */
        if (xSemaphoreTake(
                s_cerrojo,
                plazo
            ) != pdTRUE) {

            xTaskNotifyGive(s_alta);
            xTaskNotifyGive(s_media);

            avisar_fin();
            continue;
        }

        const int64_t tomado_us =
            esp_timer_get_time();

        s_resultado.baja_tomo = true;

        /*
         * La alta se despierta y expulsa a la baja.
         * Como el cerrojo esta tomado, la alta se bloquea.
         */
        xTaskNotifyGive(s_alta);

        /*
         * La alta ya esta esperando.
         *
         * Semaforo: prioridad baja = 1.
         * Mutex: prioridad baja heredada = 3.
         */
        s_resultado.prioridad_durante =
            (uint32_t)uxTaskPriorityGet(NULL);

        /*
         * Despertar a la media.
         *
         * Sin herencia, expulsara a la baja.
         * Con herencia, no podra expulsarla.
         */
        xTaskNotifyGive(s_media);

        /* Trabajo de CPU con el cerrojo tomado. */
        calcular(s_resultado.vueltas_baja);

        /* Uso del recurso compartido. */
        ++s_recurso;

        s_resultado.retencion_baja_us =
            esp_timer_get_time() - tomado_us;

        /* Devolver el cerrojo antes de continuar. */
        BaseType_t devuelto =
            xSemaphoreGive(s_cerrojo);

        configASSERT(devuelto == pdTRUE);
        (void)devuelto;

        /*
         * Con el mutex devuelto, la tarea recupera
         * su prioridad base.
         */
        s_resultado.prioridad_despues =
            (uint32_t)uxTaskPriorityGet(NULL);

        avisar_fin();
    }
}


/* ---------------------------------------------------------
 * TAREA ALTA
 * --------------------------------------------------------- */

static void tarea_alta(void *argumento)
{
    (void)argumento;

    for (;;) {

        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        if (!s_resultado.baja_tomo) {

            avisar_fin();
            continue;
        }

        const TickType_t plazo =
            pdMS_TO_TICKS(s_resultado.plazo_ms);

        /*
         * Medir desde el instante inmediatamente
         * anterior a pedir el cerrojo.
         */
        s_peticion_alta_us =
            esp_timer_get_time();

        BaseType_t tomado =
            xSemaphoreTake(s_cerrojo, plazo);

        s_resultado.espera_alta_us =
            esp_timer_get_time() -
            s_peticion_alta_us;

        s_resultado.alta_tomo =
            tomado == pdTRUE;

        if (tomado == pdTRUE) {

            /* Uso del recurso compartido. */
            ++s_recurso;

            BaseType_t devuelto =
                xSemaphoreGive(s_cerrojo);

            configASSERT(devuelto == pdTRUE);
            (void)devuelto;
        }

        avisar_fin();
    }
}


/* ---------------------------------------------------------
 * TAREA MEDIA
 * --------------------------------------------------------- */

static void tarea_media(void *argumento)
{
    (void)argumento;

    for (;;) {

        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        if (!s_resultado.baja_tomo) {

            avisar_fin();
            continue;
        }

        /*
         * La media no toma el cerrojo ni utiliza
         * el recurso compartido.
         */
        s_resultado.media_inicio_us =
            esp_timer_get_time();

        calcular(s_resultado.vueltas_media);

        s_resultado.media_fin_us =
            esp_timer_get_time();

        avisar_fin();
    }
}


/* ---------------------------------------------------------
 * INICIALIZACION
 * --------------------------------------------------------- */

esp_err_t inversion_iniciar(void)
{
    if (s_iniciado) {
        return ESP_ERR_INVALID_STATE;
    }

    /* Crear los objetos antes de arrancar las tareas. */
    s_semaforo = xSemaphoreCreateBinary();
    s_mutex = xSemaphoreCreateMutex();

    /*
     * Tres avisos posibles, inicialmente ninguno.
     */
    s_fin = xSemaphoreCreateCounting(3U, 0U);

    if (s_semaforo == NULL ||
        s_mutex == NULL ||
        s_fin == NULL) {

        goto fallo;
    }

    /*
     * El semaforo binario se crea vacio.
     * Darlo una vez para usarlo como cerrojo.
     */
    if (xSemaphoreGive(s_semaforo) != pdTRUE) {

        goto fallo;
    }

    if (xTaskCreatePinnedToCore(
            tarea_baja,
            "p2_baja",
            P2_PILA,
            NULL,
            P2_PRIO_BAJA,
            &s_baja,
            P2_NUCLEO
        ) != pdPASS) {

        goto fallo;
    }

    if (xTaskCreatePinnedToCore(
            tarea_media,
            "p2_media",
            P2_PILA,
            NULL,
            P2_PRIO_MEDIA,
            &s_media,
            P2_NUCLEO
        ) != pdPASS) {

        goto fallo;
    }

    if (xTaskCreatePinnedToCore(
            tarea_alta,
            "p2_alta",
            P2_PILA,
            NULL,
            P2_PRIO_ALTA,
            &s_alta,
            P2_NUCLEO
        ) != pdPASS) {

        goto fallo;
    }

    s_iniciado = true;

    return ESP_OK;


fallo:

    if (s_alta != NULL) {
        vTaskDelete(s_alta);
        s_alta = NULL;
    }

    if (s_media != NULL) {
        vTaskDelete(s_media);
        s_media = NULL;
    }

    if (s_baja != NULL) {
        vTaskDelete(s_baja);
        s_baja = NULL;
    }

    if (s_fin != NULL) {
        vSemaphoreDelete(s_fin);
        s_fin = NULL;
    }

    if (s_mutex != NULL) {
        vSemaphoreDelete(s_mutex);
        s_mutex = NULL;
    }

    if (s_semaforo != NULL) {
        vSemaphoreDelete(s_semaforo);
        s_semaforo = NULL;
    }

    return ESP_ERR_NO_MEM;
}


/* ---------------------------------------------------------
 * EJECUCION DE UNA PRUEBA
 * --------------------------------------------------------- */

esp_err_t inversion_ejecutar(
    const inversion_config_t *config,
    inversion_resultado_t *resultado
)
{
    if (config == NULL || resultado == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_iniciado) {
        return ESP_ERR_INVALID_STATE;
    }

    if ((config->cerrojo != INVERSION_SEMAFORO &&
         config->cerrojo != INVERSION_MUTEX) ||
        config->baja_ms == 0U ||
        config->baja_ms > INVERSION_MAX_MS ||
        config->media_ms == 0U ||
        config->media_ms > INVERSION_MAX_MS) {

        return ESP_ERR_INVALID_ARG;
    }

    /*
     * Solo la consola llama a esta funcion.
     * No se inicia otra prueba hasta terminar la anterior.
     */
    s_config = *config;

    s_resultado = (inversion_resultado_t){0};

    s_resultado.config = s_config;

    s_resultado.plazo_ms =
        s_config.baja_ms +
        s_config.media_ms +
        INVERSION_MARGEN_MS;

    s_recurso = 0U;
    s_peticion_alta_us = 0;

    s_cerrojo =
        s_config.cerrojo == INVERSION_MUTEX ?
        s_mutex : s_semaforo;

    /*
     * Iniciar la cadena:
     * consola -> baja -> alta -> media.
     */
    xTaskNotifyGive(s_baja);

    /*
     * Esperar los tres avisos de finalizacion.
     *
     * portMAX_DELAY es correcto aqui porque se espera
     * un suceso, no se esta tomando el cerrojo de prueba.
     */
    for (uint32_t i = 0U; i < 3U; ++i) {

        if (xSemaphoreTake(
                s_fin,
                portMAX_DELAY
            ) != pdTRUE) {

            return ESP_FAIL;
        }
    }

    /*
     * Las tres tareas han terminado.
     * Se pueden consultar sus resultados.
     */
    if (!s_resultado.baja_tomo) {

        return ESP_FAIL;
    }

    /* Convertir los instantes de la media en tiempos relativos. */
    s_resultado.media_inicio_us -=
        s_peticion_alta_us;

    s_resultado.media_fin_us -=
        s_peticion_alta_us;

    s_resultado.recurso = s_recurso;

    *resultado = s_resultado;

    return ESP_OK;
}