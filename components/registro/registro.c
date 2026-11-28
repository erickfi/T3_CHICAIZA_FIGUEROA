#include "registro.h"

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

/* Cada campo lleva el numero de la medida que lo escribio. */
typedef struct {
    float valor;
    uint32_t numero;
} campo_real_t;

typedef struct {
    float valor;
    bool disponible;
    uint32_t numero;
} campo_humedad_t;

typedef struct {
    int64_t valor;
    uint32_t numero;
} campo_instante_t;

/* Registro privado: no se expone a otros componentes. */
typedef struct {
    campo_real_t temperatura;
    campo_real_t presion;
    campo_humedad_t humedad;
    campo_instante_t instante;
} registro_interno_t;

/* Configuracion local de cada operacion. */
typedef struct {
    bool usar_mutex;
    uint32_t espera_ms;
} modo_t;

static registro_interno_t s_registro;

static SemaphoreHandle_t s_mutex = NULL;

/*
 * Protege las copias individuales, la configuracion
 * y los contadores entre los dos nucleos.
 *
 * Nunca se mantiene durante una espera.
 */
static portMUX_TYPE s_mux =
    portMUX_INITIALIZER_UNLOCKED;

static registro_info_t s_info;

/* Numero de medida: solo lo modifica la tarea del sensor. */
static uint32_t s_numero = 0U;

/* Operaciones de lectura/escritura en curso. */
static uint32_t s_activas = 0U;


/* ---------------------------------------------------------
 * INICIALIZACION
 * --------------------------------------------------------- */

esp_err_t registro_iniciar(uint32_t periodo_sensor_ms)
{
    if (s_mutex != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (periodo_sensor_ms < 100U ||
        pdMS_TO_TICKS(REGISTRO_PLAZO_MS) == 0) {

        return ESP_ERR_INVALID_ARG;
    }

    s_mutex = xSemaphoreCreateMutex();

    if (s_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }

    s_registro = (registro_interno_t){0};

    s_info = (registro_info_t){
        .usar_mutex = true,
        .espera_ms = 0U,
        .espera_max_ms = periodo_sensor_ms / 10U
    };

    s_numero = 0U;
    s_activas = 0U;

    return ESP_OK;
}


/* ---------------------------------------------------------
 * CONTROL INTERNO DE LAS OPERACIONES
 * --------------------------------------------------------- */

/*
 * Cada operacion conserva una copia del modo desde
 * su inicio hasta su finalizacion.
 */
static modo_t comenzar_operacion(void)
{
    modo_t modo;

    portENTER_CRITICAL(&s_mux);

    modo.usar_mutex = s_info.usar_mutex;
    modo.espera_ms = s_info.espera_ms;

    ++s_activas;

    portEXIT_CRITICAL(&s_mux);

    return modo;
}


/* Actualiza las cuentas sin perder incrementos. */
static void finalizar_operacion(
    bool escritura,
    esp_err_t resultado,
    uint64_t duracion_us
)
{
    portENTER_CRITICAL(&s_mux);

    if (escritura) {

        if (resultado == ESP_OK) {

            ++s_info.cuentas.escrituras;

            if (duracion_us >
                s_info.cuentas.escritura_max_us) {

                s_info.cuentas.escritura_max_us =
                    duracion_us;
            }

        } else if (resultado == ESP_ERR_TIMEOUT) {

            ++s_info.cuentas.vencidas_escritura;
        }

    } else {

        ++s_info.cuentas.lecturas;

        if (resultado == ESP_OK) {

            ++s_info.cuentas.coherentes;

        } else if (
            resultado == ESP_ERR_INVALID_RESPONSE
        ) {

            ++s_info.cuentas.mezcladas;

        } else if (resultado == ESP_ERR_TIMEOUT) {

            ++s_info.cuentas.vencidas_lectura;

        } else if (resultado == ESP_ERR_NOT_FOUND) {

            ++s_info.cuentas.vacias;
        }
    }

    --s_activas;

    portEXIT_CRITICAL(&s_mux);
}


/* Espera artificial utilizada exclusivamente en P1. */
static void esperar_campo(uint32_t espera_ms)
{
    if (espera_ms != 0U) {

        vTaskDelay(pdMS_TO_TICKS(espera_ms));
    }
}


/* ---------------------------------------------------------
 * ESCRITURA DEL REGISTRO
 * --------------------------------------------------------- */

esp_err_t registro_escribir(
    const registro_medida_t *medida
)
{
    if (medida == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const modo_t modo = comenzar_operacion();

    /*
     * El mutex solo se toma si el modo de esta
     * operacion lo requiere.
     */
    if (modo.usar_mutex) {

        if (xSemaphoreTake(
                s_mutex,
                pdMS_TO_TICKS(REGISTRO_PLAZO_MS)
            ) != pdTRUE) {

            finalizar_operacion(
                true, ESP_ERR_TIMEOUT, 0U
            );

            return ESP_ERR_TIMEOUT;
        }
    }

    const int64_t inicio_us = esp_timer_get_time();

    /*
     * Un unico numero identifica los cuatro campos
     * pertenecientes a una misma medida.
     *
     * El cero se reserva para el registro vacio.
     */
    ++s_numero;

    if (s_numero == 0U) {
        ++s_numero;
    }

    const uint32_t numero = s_numero;

    /* Campo 1: temperatura. */
    portENTER_CRITICAL(&s_mux);

    s_registro.temperatura = (campo_real_t){
        .valor = medida->temperatura_c,
        .numero = numero
    };

    portEXIT_CRITICAL(&s_mux);

    esperar_campo(modo.espera_ms);


    /* Campo 2: presion. */
    portENTER_CRITICAL(&s_mux);

    s_registro.presion = (campo_real_t){
        .valor = medida->presion_hpa,
        .numero = numero
    };

    portEXIT_CRITICAL(&s_mux);

    esperar_campo(modo.espera_ms);


    /* Campo 3: humedad. */
    portENTER_CRITICAL(&s_mux);

    s_registro.humedad = (campo_humedad_t){
        .valor = medida->humedad_pct,
        .disponible = medida->tiene_humedad,
        .numero = numero
    };

    portEXIT_CRITICAL(&s_mux);

    esperar_campo(modo.espera_ms);


    /* Campo 4: instante de la medida. */
    portENTER_CRITICAL(&s_mux);

    s_registro.instante = (campo_instante_t){
        .valor = medida->instante_us,
        .numero = numero
    };

    portEXIT_CRITICAL(&s_mux);

    const uint64_t duracion_us =
        (uint64_t)(esp_timer_get_time() - inicio_us);

    /*
     * Se devuelve exactamente el mutex que se tomo.
     * No se consulta de nuevo el modo global.
     */
    if (modo.usar_mutex) {

        BaseType_t devuelto =
            xSemaphoreGive(s_mutex);

        configASSERT(devuelto == pdTRUE);
        (void)devuelto;
    }

    finalizar_operacion(
        true, ESP_OK, duracion_us
    );

    return ESP_OK;
}


/* ---------------------------------------------------------
 * LECTURA DEL REGISTRO
 * --------------------------------------------------------- */

esp_err_t registro_leer(
    registro_medida_t *medida
)
{
    if (medida == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const modo_t modo = comenzar_operacion();

    if (modo.usar_mutex) {

        if (xSemaphoreTake(
                s_mutex,
                pdMS_TO_TICKS(REGISTRO_PLAZO_MS)
            ) != pdTRUE) {

            finalizar_operacion(
                false, ESP_ERR_TIMEOUT, 0U
            );

            return ESP_ERR_TIMEOUT;
        }
    }

    /*
     * Copia privada del lector.
     *
     * Sin mutex, el escritor puede avanzar entre
     * las copias de dos campos consecutivos.
     */
    registro_interno_t copia;

    portENTER_CRITICAL(&s_mux);
    copia.temperatura = s_registro.temperatura;
    portEXIT_CRITICAL(&s_mux);

    portENTER_CRITICAL(&s_mux);
    copia.presion = s_registro.presion;
    portEXIT_CRITICAL(&s_mux);

    portENTER_CRITICAL(&s_mux);
    copia.humedad = s_registro.humedad;
    portEXIT_CRITICAL(&s_mux);

    portENTER_CRITICAL(&s_mux);
    copia.instante = s_registro.instante;
    portEXIT_CRITICAL(&s_mux);

    if (modo.usar_mutex) {

        BaseType_t devuelto =
            xSemaphoreGive(s_mutex);

        configASSERT(devuelto == pdTRUE);
        (void)devuelto;
    }

    /*
     * La comprobacion se realiza sobre la copia local,
     * una vez devuelto el mutex.
     */
    const uint32_t numero = copia.temperatura.numero;

    esp_err_t resultado;

    if (numero != copia.presion.numero ||
        numero != copia.humedad.numero ||
        numero != copia.instante.numero) {

        /* Campos correspondientes a medidas diferentes. */
        resultado = ESP_ERR_INVALID_RESPONSE;

    } else if (numero == 0U) {

        /* Todavia no se ha publicado una medida. */
        resultado = ESP_ERR_NOT_FOUND;

    } else {

        *medida = (registro_medida_t){
            .temperatura_c = copia.temperatura.valor,
            .presion_hpa = copia.presion.valor,
            .humedad_pct = copia.humedad.valor,
            .instante_us = copia.instante.valor,
            .tiene_humedad = copia.humedad.disponible
        };

        resultado = ESP_OK;
    }

    finalizar_operacion(
        false, resultado, 0U
    );

    return resultado;
}


/* ---------------------------------------------------------
 * CONFIGURACION DEL MODO DE PRUEBA
 * --------------------------------------------------------- */

esp_err_t registro_configurar(
    bool usar_mutex,
    uint32_t espera_ms
)
{
    if (s_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (espera_ms != 0U &&
        pdMS_TO_TICKS(espera_ms) == 0) {

        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t resultado = ESP_OK;

    portENTER_CRITICAL(&s_mux);

    if (espera_ms > s_info.espera_max_ms) {

        resultado = ESP_ERR_INVALID_ARG;

    } else if (s_activas != 0U) {

        /*
         * No cambiar de modo con una operacion activa.
         * Evita mezclar los dos modos de funcionamiento.
         */
        resultado = ESP_ERR_INVALID_STATE;

    } else {

        s_info.usar_mutex = usar_mutex;
        s_info.espera_ms = espera_ms;
    }

    portEXIT_CRITICAL(&s_mux);

    return resultado;
}


/* ---------------------------------------------------------
 * CONTADORES
 * --------------------------------------------------------- */

esp_err_t registro_obtener_info(
    registro_info_t *info
)
{
    if (info == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    portENTER_CRITICAL(&s_mux);

    *info = s_info;

    portEXIT_CRITICAL(&s_mux);

    return ESP_OK;
}


esp_err_t registro_reiniciar_cuentas(void)
{
    if (s_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t resultado = ESP_OK;

    portENTER_CRITICAL(&s_mux);

    if (s_activas != 0U) {

        resultado = ESP_ERR_INVALID_STATE;

    } else {

        s_info.cuentas = (registro_cuentas_t){0};
    }

    portEXIT_CRITICAL(&s_mux);

    return resultado;
}
