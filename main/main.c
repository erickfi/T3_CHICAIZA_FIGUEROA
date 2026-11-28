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

static const char *TAG = "MAIN";


/*
 * Callback heredado del Taller 2.
 * Se ejecuta desde la tarea del pulsador,
 * nunca desde la ISR.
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
     * T3 - P1: el recurso compartido debe existir
     * antes de crear las tareas que lo utilizan.
     */
    ESP_ERROR_CHECK(
        registro_iniciar(BME280_PERIODO_MS)
    );


    /* LEDC heredado del Taller 2. */
    const led_config_t led_cfg = {
        .gpio = PIN_LED,
        .nivel_encendido = LED_NIVEL_ENCENDIDO
    };

    ESP_ERROR_CHECK(
        led_iniciar(&led_cfg)
    );


    /* Pulsador y callback. */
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


    /* Tareas de carga heredadas del Taller 2. */
    ESP_ERROR_CHECK(
        carga_iniciar()
    );


    /* Configuracion del sensor. */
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
         * Tarea escritora del registro.
         * Se conserva la tarea periodica del Taller 2.
         */
        ESP_ERROR_CHECK(
            periodica_iniciar(BME280_PERIODO_MS)
        );

        /*
         * T3 - P1: nueva tarea lectora.
         * Detecta cruces del umbral de temperatura.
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


    /* Temporizadores heredados del Taller 2. */
    ESP_ERROR_CHECK(
        temporizadores_iniciar(10U)
    );


    /*
     * Consola: segunda lectora del registro y
     * control de los ensayos de P1.
     */
    ESP_ERROR_CHECK(
        consola_iniciar()
    );

    ESP_LOGI(
        TAG,
        "Taller 3 - P1 inicializada"
    );
}
