#include <stddef.h>

#include "esp_err.h"
#include "esp_log.h"

#include "bme280.h"
#include "carga.h"
#include "consola.h"
#include "led.h"
#include "periodica.h"
#include "pines.h"
#include "pulsador.h"
#include "temporizadores.h"

#include "registro.h"
#include "aviso.h"
#include "inversion.h"
#include "guardiana.h"

static const char *TAG = "MAIN";


/*
 * Callback ejecutado desde la tarea del pulsador.
 * Nunca desde la ISR.
 */
static void pulsacion_validada(void *contexto)
{
    (void)contexto;

    esp_err_t err = led_siguiente_modo();

    if (err != ESP_OK) {

        ESP_LOGW(
            TAG,
            "Orden LED perdida: %s",
            esp_err_to_name(err)
        );
    }
}


void app_main(void)
{
    /*
     * Silenciar las trazas periodicas del Taller 2.
     * Mantener las advertencias y errores.
     */
    esp_log_level_set("P4_TIMERS", ESP_LOG_WARN);
    esp_log_level_set("CARGA", ESP_LOG_WARN);
    esp_log_level_set("PERIODICA", ESP_LOG_WARN);

    /*
     * Mantener activos los avisos y los sucesos
     * correspondientes al Taller 3.
     */
    esp_log_level_set("AVISO", ESP_LOG_INFO);
    esp_log_level_set("GUARDIANA", ESP_LOG_INFO);


    /* -----------------------------------------------------
     * P1: RECURSO COMPARTIDO
     * ----------------------------------------------------- */

    ESP_ERROR_CHECK(
        registro_iniciar(BME280_PERIODO_MS)
    );


    /* -----------------------------------------------------
     * P4: COLA Y GUARDIANA
     *
     * Crear antes de los dos productores:
     * ISR del pulsador y tarea del sensor.
     * ----------------------------------------------------- */

    ESP_ERROR_CHECK(
        guardiana_iniciar()
    );


    /* -----------------------------------------------------
     * LEDC HEREDADO DEL TALLER 2
     * ----------------------------------------------------- */

    const led_config_t led_cfg = {
        .gpio = PIN_LED,
        .nivel_encendido = LED_NIVEL_ENCENDIDO
    };

    ESP_ERROR_CHECK(
        led_iniciar(&led_cfg)
    );


    /* -----------------------------------------------------
     * P3 Y P4: PULSADOR
     * ----------------------------------------------------- */

    ESP_ERROR_CHECK(
        pulsador_registrar_callback(
            pulsacion_validada, NULL
        )
    );

    const pulsador_config_t pulsador_cfg = {
        .gpio = PIN_PULSADOR,
        .nivel_activo = PULSADOR_NIVEL_ACTIVO,
        .antirrebote_ms = PULSADOR_ANTIRREBOTE_MS
    };

    ESP_ERROR_CHECK(
        pulsador_iniciar(&pulsador_cfg)
    );


    /* -----------------------------------------------------
     * TAREAS DE CARGA DEL TALLER 2
     * ----------------------------------------------------- */

    ESP_ERROR_CHECK(
        carga_iniciar()
    );


    /* -----------------------------------------------------
     * SENSOR BME280
     * ----------------------------------------------------- */

    const bme280_config_t sensor_cfg = {
        .sda = PIN_BME280_SDA,
        .scl = PIN_BME280_SCL,
        .direccion = BME280_DIRECCION,
        .periodo_ms = BME280_PERIODO_MS
    };

    const esp_err_t err_sensor =
        bme280_iniciar(&sensor_cfg);

    if (err_sensor == ESP_OK) {

        /*
         * P1: escritora del registro.
         * P4: productora de mensajes del sensor.
         */
        ESP_ERROR_CHECK(
            periodica_iniciar(BME280_PERIODO_MS)
        );

        /*
         * P1: lectora del registro y aviso por umbral.
         */
        ESP_ERROR_CHECK(
            aviso_iniciar()
        );

    } else {

        ESP_LOGW(
            TAG,
            "BME280 no disponible: %s",
            esp_err_to_name(err_sensor)
        );
    }


    /* -----------------------------------------------------
     * TEMPORIZADORES HEREDADOS DEL TALLER 2
     * ----------------------------------------------------- */

    ESP_ERROR_CHECK(
        temporizadores_iniciar(10U)
    );


    /* -----------------------------------------------------
     * P2: INVERSION DE PRIORIDAD
     * ----------------------------------------------------- */

    ESP_ERROR_CHECK(
        inversion_iniciar()
    );


    /* -----------------------------------------------------
     * CONSOLA DE CONTROL
     *
     * Se inicia cuando todos los componentes
     * necesarios estan disponibles.
     * ----------------------------------------------------- */

    ESP_ERROR_CHECK(
        consola_iniciar()
    );

    ESP_LOGI(
        TAG,
        "Taller 3 - P1, P2, P3 y P4 inicializadas"
    );
}