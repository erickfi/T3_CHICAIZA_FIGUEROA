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
     * Silenciar los informes periodicos del Taller 2.
     * Se conservan las advertencias y errores.
     */
    esp_log_level_set("P4_TIMERS", ESP_LOG_WARN);
    esp_log_level_set("CARGA", ESP_LOG_WARN);
    esp_log_level_set("PERIODICA", ESP_LOG_WARN);

    /* Mantener activos los avisos de temperatura. */
    esp_log_level_set("AVISO", ESP_LOG_INFO);


    /* T3 - P1: inicializar el recurso compartido. */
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


    /*
     * Tareas de carga heredadas del Taller 2.
     * La tarea informe utiliza ahora prioridad 4.
     */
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

        /* Tarea escritora del registro. */
        ESP_ERROR_CHECK(
            periodica_iniciar(BME280_PERIODO_MS)
        );

        /* T3 - P1: tarea lectora de aviso. */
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
     * T3 - P2: crear los cerrojos y las tres tareas.
     * Permanecen bloqueadas hasta recibir un aviso.
     */
    ESP_ERROR_CHECK(
        inversion_iniciar()
    );


    /*
     * La consola se inicia despues de los componentes
     * que necesita utilizar.
     */
    ESP_ERROR_CHECK(
        consola_iniciar()
    );

    ESP_LOGI(
        TAG,
        "Taller 3 - P1 y P2 inicializadas"
    );
}