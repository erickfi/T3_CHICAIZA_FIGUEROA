#include "consola.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "sdkconfig.h"
#include "esp_err.h"
#include "esp_log.h"

#include "led.h"
#include "pulsador.h"
#include "registro.h"
#include "carga.h"
#include "periodica.h"
#include "temporizadores.h"
#include "inversion.h"
#include "guardiana.h"

#define CONSOLA_UART       UART_NUM_0
#define CONSOLA_RX_BUFFER  2048
#define CONSOLA_TX_BUFFER  2048
#define CONSOLA_LINEA_MAX  96
#define CONSOLA_ARG_MAX    4

static const char *TAG = "CONSOLA";
static bool s_iniciada = false;


/* ---------------------------------------------------------
 * FUNCIONES AUXILIARES
 * --------------------------------------------------------- */

static void enviar(const char *texto)
{
    uart_write_bytes(
        CONSOLA_UART, texto, strlen(texto)
    );
}

static void enviar_formato(const char *formato, ...)
{
    char mensaje[256];

    va_list ap;

    va_start(ap, formato);
    vsnprintf(mensaje, sizeof(mensaje), formato, ap);
    va_end(ap);

    enviar(mensaje);
}

static bool leer_entero_u32(
    const char *texto,
    uint32_t *valor
)
{
    if (texto == NULL ||
        texto[0] == '\0' ||
        valor == NULL) {

        return false;
    }

    uint32_t n = 0U;

    for (; *texto != '\0'; ++texto) {

        if (*texto < '0' || *texto > '9') {
            return false;
        }

        uint32_t digito =
            (uint32_t)(*texto - '0');

        if (n > (UINT32_MAX - digito) / 10U) {
            return false;
        }

        n = n * 10U + digito;
    }

    *valor = n;

    return true;
}


typedef void (*manejador_t)(int argc, char *argv[]);

typedef struct {
    const char *nombre;
    const char *ayuda;
    manejador_t ejecutar;
} comando_t;


static void comando_ayuda(int, char *[]);
static void comando_estado(int, char *[]);
static void comando_led(int, char *[]);
static void comando_carga(int, char *[]);
static void comando_periodica(int, char *[]);
static void comando_timers(int, char *[]);
static void comando_tareas(int, char *[]);

static void comando_p1(int, char *[]);
static void comando_p2(int, char *[]);
static void comando_p3(int, char *[]);
static void comando_p4(int, char *[]);


/* ---------------------------------------------------------
 * TABLA DE COMANDOS
 * --------------------------------------------------------- */

static const comando_t comandos[] = {
    {
        "ayuda",
        "ayuda - Lista los comandos",
        comando_ayuda
    },
    {
        "estado",
        "estado - LED, pulsador y BME280",
        comando_estado
    },
    {
        "led",
        "led off|medio|on|fade|next|duty N",
        comando_led
    },
    {
        "carga",
        "carga stop|turnos|inanicion|corregida",
        comando_carga
    },
    {
        "periodica",
        "periodica - Resumen del sensor",
        comando_periodica
    },
    {
        "timers",
        "timers resumen|periodo N",
        comando_timers
    },
    {
        "tareas",
        "tareas - Lista y uso de CPU",
        comando_tareas
    },
    {
        "p1",
        "p1 mutex on|off | espera N | cuentas | cero",
        comando_p1
    },
    {
        "p2",
        "p2 semaforo|mutex [baja_ms media_ms]",
        comando_p2
    },
    {
        "p3",
        "p3 latencia [cero] | flancos [cero]",
        comando_p3
    },
    {
        "p4",
        "p4 cuentas - Estadisticas de la cola",
        comando_p4
    },
};


/* ---------------------------------------------------------
 * NOMBRES DE LOS MODOS
 * --------------------------------------------------------- */

static const char *nombre_led(led_modo_t modo)
{
    switch (modo) {

        case LED_MODO_APAGADO:
            return "apagado";

        case LED_MODO_INTERMEDIO:
            return "intermedio";

        case LED_MODO_ENCENDIDO:
            return "encendido";

        case LED_MODO_TRANSICION:
            return "transicion";

        case LED_MODO_MANUAL:
            return "manual";

        default:
            return "desconocido";
    }
}

static const char *nombre_carga(carga_modo_t modo)
{
    switch (modo) {

        case CARGA_PARADA:
            return "parada";

        case CARGA_TURNOS:
            return "turnos";

        case CARGA_INANICION:
            return "inanicion";

        case CARGA_CORREGIDA:
            return "corregida";

        default:
            return "desconocido";
    }
}


/* ---------------------------------------------------------
 * AYUDA
 * --------------------------------------------------------- */

static void comando_ayuda(int argc, char *argv[])
{
    (void)argv;

    if (argc != 1) {
        enviar("Uso: ayuda\r\n");
        return;
    }

    for (size_t i = 0;
         i < sizeof(comandos) / sizeof(comandos[0]);
         ++i) {

        enviar(comandos[i].ayuda);
        enviar("\r\n");
    }
}


/* ---------------------------------------------------------
 * ESTADO GENERAL
 * --------------------------------------------------------- */

static void comando_estado(int argc, char *argv[])
{
    (void)argv;

    if (argc != 1) {
        enviar("Uso: estado\r\n");
        return;
    }

    led_estado_t led;
    pulsador_estado_t pulsador;

    if (led_obtener_estado(&led) != ESP_OK ||
        pulsador_obtener_estado(&pulsador) != ESP_OK) {

        enviar(
            "Error: estado de LED o pulsador no disponible\r\n"
        );

        return;
    }

    enviar_formato(
        "LEDC: modo=%s objetivo=%" PRIu32
        " pasos PWM=%" PRIu32 " Hz, %u bits\r\n",
        nombre_led(led.modo),
        led.duty_objetivo,
        led.frecuencia_hz,
        (unsigned)led.resolucion_bits
    );

    enviar_formato(
        "Pulsaciones=%" PRIu32
        "; flancos sin aviso adicional=%" PRIu32 "\r\n",
        pulsador.pulsaciones,
        pulsador.flancos_perdidos
    );

    registro_medida_t sensor;

    esp_err_t err = registro_leer(&sensor);

    if (err == ESP_ERR_TIMEOUT) {

        enviar("Sensor: plazo del mutex vencido\r\n");

    } else if (err == ESP_ERR_INVALID_RESPONSE) {

        enviar("Sensor: lectura mezclada descartada\r\n");

    } else if (err == ESP_ERR_NOT_FOUND) {

        enviar("Sensor: sin muestra valida\r\n");

    } else if (err != ESP_OK) {

        enviar_formato(
            "Sensor: error %s\r\n",
            esp_err_to_name(err)
        );

    } else {

        enviar_formato(
            "Temperatura=%.2f C, presion=%.2f hPa\r\n",
            (double)sensor.temperatura_c,
            (double)sensor.presion_hpa
        );

        if (sensor.tiene_humedad) {

            enviar_formato(
                "Humedad=%.2f %%HR\r\n",
                (double)sensor.humedad_pct
            );

        } else {

            enviar(
                "Humedad: no disponible (BMP280)\r\n"
            );
        }

        enviar_formato(
            "Instante=%" PRId64 " us\r\n",
            sensor.instante_us
        );
    }

    uint32_t periodo;

    if (temporizadores_obtener_periodo(&periodo)
        == ESP_OK) {

        enviar_formato(
            "P4 T2: temporizadores=%" PRIu32 " ms\r\n",
            periodo
        );
    }
}


/* ---------------------------------------------------------
 * LEDC - TALLER 2
 * --------------------------------------------------------- */

static void comando_led(int argc, char *argv[])
{
    const char *uso =
        "Uso: led off|medio|on|fade|next|duty N "
        "(N=0..100)\r\n";

    esp_err_t err;

    if (argc == 3 &&
        strcmp(argv[1], "duty") == 0) {

        uint32_t porcentaje;

        if (!leer_entero_u32(argv[2], &porcentaje) ||
            porcentaje > 100U) {

            enviar(uso);
            return;
        }

        err = led_fijar_duty_porcentaje(porcentaje);

    } else if (argc == 2) {

        if (strcmp(argv[1], "next") == 0) {

            err = led_siguiente_modo();

        } else if (strcmp(argv[1], "off") == 0) {

            err = led_fijar_modo(LED_MODO_APAGADO);

        } else if (strcmp(argv[1], "medio") == 0) {

            err = led_fijar_modo(LED_MODO_INTERMEDIO);

        } else if (strcmp(argv[1], "on") == 0) {

            err = led_fijar_modo(LED_MODO_ENCENDIDO);

        } else if (strcmp(argv[1], "fade") == 0) {

            err = led_fijar_modo(LED_MODO_TRANSICION);

        } else {

            enviar(uso);
            return;
        }

    } else {

        enviar(uso);
        return;
    }

    if (err == ESP_OK) {

        enviar("LEDC: orden encolada\r\n");

    } else {

        enviar_formato(
            "LEDC: error %s\r\n",
            esp_err_to_name(err)
        );
    }
}


/* ---------------------------------------------------------
 * CARGA - TALLER 2
 * --------------------------------------------------------- */

static void comando_carga(int argc, char *argv[])
{
    if (argc != 2) {

        enviar(
            "Uso: carga stop|turnos|inanicion|corregida\r\n"
        );

        return;
    }

    carga_modo_t modo;

    if (strcmp(argv[1], "stop") == 0) {

        modo = CARGA_PARADA;

    } else if (strcmp(argv[1], "turnos") == 0) {

        modo = CARGA_TURNOS;

    } else if (strcmp(argv[1], "inanicion") == 0) {

        modo = CARGA_INANICION;

    } else if (strcmp(argv[1], "corregida") == 0) {

        modo = CARGA_CORREGIDA;

    } else {

        enviar("Modo de carga desconocido\r\n");
        return;
    }

    esp_err_t err = carga_fijar_modo(modo);

    if (err == ESP_OK) {

        enviar_formato(
            "Carga: modo %s solicitado\r\n",
            nombre_carga(modo)
        );

    } else {

        enviar_formato(
            "Carga: error %s\r\n",
            esp_err_to_name(err)
        );
    }
}


/* ---------------------------------------------------------
 * PERIODICA - TALLER 2
 * --------------------------------------------------------- */

static void comando_periodica(int argc, char *argv[])
{
    (void)argv;

    if (argc != 1) {
        enviar("Uso: periodica\r\n");
        return;
    }

    for (int m = CARGA_PARADA;
         m <= CARGA_CORREGIDA;
         ++m) {

        periodica_resumen_t r = {0};

        esp_err_t err = periodica_ultimo_resumen(
            (carga_modo_t)m, &r
        );

        if (err == ESP_ERR_NOT_FOUND) {

            enviar_formato(
                "%s: sin resumen completo\r\n",
                nombre_carga((carga_modo_t)m)
            );

            continue;
        }

        if (err != ESP_OK) {

            enviar_formato(
                "%s: error %s\r\n",
                nombre_carga((carga_modo_t)m),
                esp_err_to_name(err)
            );

            continue;
        }

        enviar_formato(
            "%s: n=%" PRIu32
            " intervalos=%" PRIu32
            " rebases=%" PRIu32
            " errores_sensor=%" PRIu32 "\r\n",
            nombre_carga((carga_modo_t)m),
            r.activaciones,
            r.intervalos,
            r.rebases,
            r.errores_sensor
        );

        enviar_formato(
            "  medio=%.3f min=%.3f max=%.3f"
            " jitter=%.3f ms\r\n",
            r.medio_ms,
            r.minimo_ms,
            r.maximo_ms,
            r.jitter_ms
        );
    }
}


/* ---------------------------------------------------------
 * TEMPORIZADORES - TALLER 2
 * --------------------------------------------------------- */

static void comando_timers(int argc, char *argv[])
{
    if (argc == 3 &&
        strcmp(argv[1], "periodo") == 0) {

        uint32_t nuevo;

        if (!leer_entero_u32(argv[2], &nuevo) ||
            nuevo < 5U || nuevo > 1000U) {

            enviar(
                "Uso: timers periodo N (5..1000 ms)\r\n"
            );

            return;
        }

        esp_err_t err =
            temporizadores_fijar_periodo(nuevo);

        if (err == ESP_OK) {

            enviar_formato(
                "P4 T2: periodo solicitado=%"
                PRIu32 " ms para ambos\r\n",
                nuevo
            );

        } else {

            enviar_formato(
                "Error al cambiar periodo: %s\r\n",
                esp_err_to_name(err)
            );
        }

        return;
    }

    if (argc != 2 ||
        strcmp(argv[1], "resumen") != 0) {

        enviar(
            "Uso: timers resumen | timers periodo N\r\n"
        );

        return;
    }

    uint32_t periodo;

    if (temporizadores_obtener_periodo(&periodo)
        != ESP_OK) {

        enviar("Temporizadores no iniciados\r\n");
        return;
    }

    enviar_formato(
        "P4 T2: periodo actual=%" PRIu32
        " ms, 50 activaciones por ventana\r\n",
        periodo
    );

    for (int fuente = TEMPORIZADOR_ESP;
         fuente <= TEMPORIZADOR_FREERTOS;
         ++fuente) {

        const char *origen =
            fuente == TEMPORIZADOR_ESP ?
            "esp_timer" : "FreeRTOS";

        uint32_t perdidos = 0U;

        (void)temporizadores_perdidos(
            (temporizador_origen_t)fuente,
            &perdidos
        );

        enviar_formato(
            "%s: envios perdidos acumulados=%"
            PRIu32 "\r\n",
            origen,
            perdidos
        );

        for (int m = CARGA_PARADA;
             m <= CARGA_CORREGIDA;
             ++m) {

            temporizadores_resumen_t r = {0};

            esp_err_t err =
                temporizadores_ultimo_resumen(
                    (temporizador_origen_t)fuente,
                    (carga_modo_t)m,
                    &r
                );

            if (err == ESP_ERR_NOT_FOUND) {

                enviar_formato(
                    "  %s: sin resumen vigente\r\n",
                    nombre_carga((carga_modo_t)m)
                );

                continue;
            }

            if (err != ESP_OK) {

                enviar_formato(
                    "  %s: error %s\r\n",
                    nombre_carga((carga_modo_t)m),
                    esp_err_to_name(err)
                );

                continue;
            }

            enviar_formato(
                "  %s: n=%" PRIu32
                " medio=%.3f min=%.3f max=%.3f"
                " jitter=%.3f ms rebases=%"
                PRIu32 "\r\n",
                nombre_carga((carga_modo_t)m),
                r.activaciones,
                r.medio_ms,
                r.minimo_ms,
                r.maximo_ms,
                r.jitter_ms,
                r.rebases
            );
        }
    }
}


/* ---------------------------------------------------------
 * T3 - P1: RECURSO COMPARTIDO
 * --------------------------------------------------------- */

static void comando_p1(int argc, char *argv[])
{
    const char *uso =
        "Uso:\r\n"
        "  p1 mutex on|off\r\n"
        "  p1 espera N\r\n"
        "  p1 cuentas\r\n"
        "  p1 cero\r\n";

    registro_info_t info;

    esp_err_t err = registro_obtener_info(&info);

    if (err != ESP_OK) {

        enviar_formato(
            "P1: registro no disponible: %s\r\n",
            esp_err_to_name(err)
        );

        return;
    }

    if (argc == 2 &&
        strcmp(argv[1], "cuentas") == 0) {

        enviar_formato(
            "P1: mutex=%s, espera=%" PRIu32
            " ms, plazo=%u ms\r\n",
            info.usar_mutex ? "ON" : "OFF",
            info.espera_ms,
            (unsigned)REGISTRO_PLAZO_MS
        );

        enviar_formato(
            "Espera maxima configurable=%"
            PRIu32 " ms\r\n",
            info.espera_max_ms
        );

        enviar_formato(
            "Escrituras completas=%" PRIu32 "\r\n",
            info.cuentas.escrituras
        );

        enviar_formato(
            "Lecturas totales=%" PRIu32 "\r\n",
            info.cuentas.lecturas
        );

        enviar_formato(
            "Lecturas coherentes=%" PRIu32 "\r\n",
            info.cuentas.coherentes
        );

        enviar_formato(
            "Lecturas mezcladas=%" PRIu32 "\r\n",
            info.cuentas.mezcladas
        );

        enviar_formato(
            "Lecturas vacias=%" PRIu32 "\r\n",
            info.cuentas.vacias
        );

        enviar_formato(
            "Plazos vencidos lectura=%" PRIu32 "\r\n",
            info.cuentas.vencidas_lectura
        );

        enviar_formato(
            "Plazos vencidos escritura=%" PRIu32 "\r\n",
            info.cuentas.vencidas_escritura
        );

        enviar_formato(
            "Duracion maxima escritura=%" PRIu64 " us\r\n",
            info.cuentas.escritura_max_us
        );

        return;
    }

    if (argc == 2 &&
        strcmp(argv[1], "cero") == 0) {

        err = registro_reiniciar_cuentas();

        if (err == ESP_OK) {

            enviar("P1: contadores a cero\r\n");

        } else {

            enviar(
                "P1: operacion activa; repetir p1 cero\r\n"
            );
        }

        return;
    }

    if (argc == 3 &&
        strcmp(argv[1], "mutex") == 0) {

        bool usar_mutex;

        if (strcmp(argv[2], "on") == 0) {

            usar_mutex = true;

        } else if (strcmp(argv[2], "off") == 0) {

            usar_mutex = false;

        } else {

            enviar(uso);
            return;
        }

        err = registro_configurar(
            usar_mutex, info.espera_ms
        );

        if (err == ESP_OK) {

            enviar_formato(
                "P1: mutex=%s\r\n",
                usar_mutex ? "ON" : "OFF"
            );

        } else if (err == ESP_ERR_INVALID_STATE) {

            enviar(
                "P1: operacion activa; repetir comando\r\n"
            );

        } else {

            enviar_formato(
                "P1: error %s\r\n",
                esp_err_to_name(err)
            );
        }

        return;
    }

    if (argc == 3 &&
        strcmp(argv[1], "espera") == 0) {

        uint32_t espera;

        if (!leer_entero_u32(argv[2], &espera) ||
            espera > info.espera_max_ms) {

            enviar_formato(
                "P1: espera permitida 0..%"
                PRIu32 " ms\r\n",
                info.espera_max_ms
            );

            return;
        }

        err = registro_configurar(
            info.usar_mutex, espera
        );

        if (err == ESP_OK) {

            enviar_formato(
                "P1: espera entre campos=%"
                PRIu32 " ms\r\n",
                espera
            );

        } else if (err == ESP_ERR_INVALID_STATE) {

            enviar(
                "P1: operacion activa; repetir comando\r\n"
            );

        } else {

            enviar_formato(
                "P1: error %s\r\n",
                esp_err_to_name(err)
            );
        }

        return;
    }

    enviar(uso);
}


/* ---------------------------------------------------------
 * T3 - P2: INVERSION DE PRIORIDAD
 * --------------------------------------------------------- */

static void comando_p2(int argc, char *argv[])
{
    const char *uso =
        "Uso:\r\n"
        "  p2 semaforo\r\n"
        "  p2 mutex\r\n"
        "  p2 semaforo baja_ms media_ms\r\n"
        "  p2 mutex baja_ms media_ms\r\n"
        "Duraciones permitidas: 1..200 ms\r\n";

    if (argc != 2 && argc != 4) {

        enviar(uso);
        return;
    }

    inversion_config_t config = {
        .baja_ms = INVERSION_BAJA_MS,
        .media_ms = INVERSION_MEDIA_MS
    };

    if (strcmp(argv[1], "semaforo") == 0) {

        config.cerrojo = INVERSION_SEMAFORO;

    } else if (strcmp(argv[1], "mutex") == 0) {

        config.cerrojo = INVERSION_MUTEX;

    } else {

        enviar(uso);
        return;
    }

    if (argc == 4) {

        if (!leer_entero_u32(
                argv[2], &config.baja_ms
            ) ||
            !leer_entero_u32(
                argv[3], &config.media_ms
            ) ||
            config.baja_ms == 0U ||
            config.baja_ms > INVERSION_MAX_MS ||
            config.media_ms == 0U ||
            config.media_ms > INVERSION_MAX_MS) {

            enviar(uso);
            return;
        }
    }

    inversion_resultado_t r = {0};

    esp_err_t err =
        inversion_ejecutar(&config, &r);

    if (err != ESP_OK) {

        enviar_formato(
            "P2: error en la prueba: %s\r\n",
            esp_err_to_name(err)
        );

        return;
    }

    enviar(
        "\r\n--- P2: INVERSION DE PRIORIDAD ---\r\n"
    );

    enviar_formato(
        "Cerrojo: %s\r\n",
        r.config.cerrojo == INVERSION_MUTEX ?
        "MUTEX" : "SEMAFORO BINARIO"
    );

    enviar("Nucleo: CPU1\r\n");

    enviar_formato(
        "Trabajo baja=%" PRIu32
        " ms, calculo media=%" PRIu32 " ms\r\n",
        r.config.baja_ms,
        r.config.media_ms
    );

    enviar_formato(
        "Plazo del cerrojo=%" PRIu32 " ms\r\n",
        r.plazo_ms
    );

    enviar_formato(
        "Calibracion (100000 vueltas)=%"
        PRIu32 " us\r\n",
        r.calibracion_us
    );

    enviar_formato(
        "Vueltas baja=%" PRIu32
        ", vueltas media=%" PRIu32 "\r\n",
        r.vueltas_baja,
        r.vueltas_media
    );

    enviar_formato(
        "Prioridad baja durante espera alta=%"
        PRIu32 "\r\n",
        r.prioridad_durante
    );

    enviar_formato(
        "Prioridad baja despues de devolver=%"
        PRIu32 "\r\n",
        r.prioridad_despues
    );

    enviar_formato(
        "Espera alta=%.3f ms\r\n",
        (double)r.espera_alta_us / 1000.0
    );

    enviar_formato(
        "Retencion baja=%.3f ms\r\n",
        (double)r.retencion_baja_us / 1000.0
    );

    enviar_formato(
        "Media inicio=%.3f ms\r\n",
        (double)r.media_inicio_us / 1000.0
    );

    enviar_formato(
        "Media fin=%.3f ms\r\n",
        (double)r.media_fin_us / 1000.0
    );

    enviar_formato(
        "Duracion media=%.3f ms\r\n",
        (double)(
            r.media_fin_us - r.media_inicio_us
        ) / 1000.0
    );

    enviar_formato(
        "Plazo vencido alta: %s\r\n",
        r.alta_tomo ? "NO" : "SI"
    );

    enviar_formato(
        "Valor final recurso=%" PRIu32 "\r\n",
        r.recurso
    );

    enviar("---------------------------------\r\n");
}


/* ---------------------------------------------------------
 * T3 - P3: LATENCIA DE INTERRUPCION
 * --------------------------------------------------------- */

static void comando_p3(int argc, char *argv[])
{
    const char *uso =
        "Uso:\r\n"
        "  p3 latencia\r\n"
        "  p3 latencia cero\r\n"
        "  p3 flancos\r\n"
        "  p3 flancos cero\r\n";

    if (argc != 2 && argc != 3) {

        enviar(uso);
        return;
    }

    const bool reiniciar = (argc == 3);

    if (reiniciar &&
        strcmp(argv[2], "cero") != 0) {

        enviar(uso);
        return;
    }

    if (strcmp(argv[1], "latencia") == 0) {

        if (reiniciar) {

            esp_err_t err =
                pulsador_reiniciar_latencia();

            if (err == ESP_OK) {

                enviar(
                    "P3: estadisticas de latencia a cero\r\n"
                );

            } else {

                enviar_formato(
                    "P3: error %s\r\n",
                    esp_err_to_name(err)
                );
            }

            return;
        }

        pulsador_latencia_t l = {0};

        esp_err_t err =
            pulsador_obtener_latencia(&l);

        if (err != ESP_OK) {

            enviar_formato(
                "P3: error %s\r\n",
                esp_err_to_name(err)
            );

            return;
        }

        enviar(
            "\r\n--- P3: LATENCIA ISR -> TAREA ---\r\n"
        );

        const uint32_t tick_us =
            1000000U / (uint32_t)configTICK_RATE_HZ;

        enviar_formato(
            "Periodo tick=%" PRIu32 " us\r\n",
            tick_us
        );

        enviar_formato(
            "Muestras validas=%" PRIu32 "\r\n",
            l.muestras
        );

        enviar_formato(
            "Avisos pendientes descartados de latencia=%"
            PRIu32 "\r\n",
            l.avisos_ocupada
        );

        if (l.muestras == 0U) {

            enviar("Sin muestras de latencia\r\n");

        } else {

            const double media_us =
                (double)l.suma_us /
                (double)l.muestras;

            enviar_formato(
                "Latencia minima=%" PRIu32 " us\r\n",
                l.minima_us
            );

            enviar_formato(
                "Latencia media=%.3f us\r\n",
                media_us
            );

            enviar_formato(
                "Latencia maxima=%" PRIu32 " us\r\n",
                l.maxima_us
            );

            enviar_formato(
                "Maxima respecto al tick=%.3f %%\r\n",
                100.0 * (double)l.maxima_us /
                (double)tick_us
            );
        }

        enviar("--------------------------------\r\n");

        return;
    }

    if (strcmp(argv[1], "flancos") == 0) {

        uint32_t flancos = 0U;

        esp_err_t err =
            pulsador_leer_flancos(
                &flancos, reiniciar
            );

        if (err != ESP_OK) {

            enviar_formato(
                "P3: error %s\r\n",
                esp_err_to_name(err)
            );

            return;
        }

        if (reiniciar) {

            enviar_formato(
                "P3: flancos antes del reinicio=%"
                PRIu32 "\r\n",
                flancos
            );

            enviar(
                "P3: contador de flancos puesto a cero\r\n"
            );

        } else {

            enviar_formato(
                "P3: flancos detectados=%" PRIu32 "\r\n",
                flancos
            );
        }

        return;
    }

    enviar(uso);
}


/* ---------------------------------------------------------
 * T3 - P4: COLA Y TAREA GUARDIANA
 * --------------------------------------------------------- */

static void comando_p4(int argc, char *argv[])
{
    if (argc != 2 ||
        strcmp(argv[1], "cuentas") != 0) {

        enviar("Uso: p4 cuentas\r\n");
        return;
    }

    guardiana_estado_t e = {0};

    esp_err_t err =
        guardiana_obtener_estado(&e);

    if (err != ESP_OK) {

        enviar_formato(
            "P4: error %s\r\n",
            esp_err_to_name(err)
        );

        return;
    }

    const uint64_t correctos_sensor =
        (uint64_t)e.envios_sensor -
        e.fallidos_sensor;

    const uint64_t correctos_isr =
        (uint64_t)e.envios_isr -
        e.fallidos_isr;

    const uint64_t envios_totales =
        (uint64_t)e.envios_sensor +
        e.envios_isr;

    const uint64_t fallidos_totales =
        (uint64_t)e.fallidos_sensor +
        e.fallidos_isr;

    const uint64_t correctos_totales =
        correctos_sensor + correctos_isr;

    const int64_t pendientes_contables =
        (int64_t)correctos_totales -
        (int64_t)e.recibidos;

    enviar(
        "\r\n--- P4: COLA Y GUARDIANA ---\r\n"
    );

    enviar("Origen SENSOR:\r\n");

    enviar_formato(
        "  Envios intentados=%" PRIu32 "\r\n",
        e.envios_sensor
    );

    enviar_formato(
        "  Envios fallidos=%" PRIu32 "\r\n",
        e.fallidos_sensor
    );

    enviar_formato(
        "  Envios correctos=%" PRIu64 "\r\n",
        correctos_sensor
    );

    enviar_formato(
        "  Recibidos=%" PRIu32 "\r\n",
        e.recibidos_sensor
    );

    enviar("Origen ISR PULSADOR:\r\n");

    enviar_formato(
        "  Envios intentados=%" PRIu32 "\r\n",
        e.envios_isr
    );

    enviar_formato(
        "  Envios fallidos=%" PRIu32 "\r\n",
        e.fallidos_isr
    );

    enviar_formato(
        "  Envios correctos=%" PRIu64 "\r\n",
        correctos_isr
    );

    enviar_formato(
        "  Recibidos=%" PRIu32 "\r\n",
        e.recibidos_isr
    );

    enviar("Totales:\r\n");

    enviar_formato(
        "  Envios intentados=%" PRIu64 "\r\n",
        envios_totales
    );

    enviar_formato(
        "  Envios fallidos=%" PRIu64 "\r\n",
        fallidos_totales
    );

    enviar_formato(
        "  Envios correctos=%" PRIu64 "\r\n",
        correctos_totales
    );

    enviar_formato(
        "  Mensajes recibidos=%" PRIu32 "\r\n",
        e.recibidos
    );

    enviar_formato(
        "  Pendientes contables=%" PRId64 "\r\n",
        pendientes_contables
    );

    enviar("Estado de la cola:\r\n");

    enviar_formato(
        "  Longitud=%" PRIu32 "\r\n",
        e.longitud
    );

    enviar_formato(
        "  Ocupacion actual=%" PRIu32 "\r\n",
        e.ocupacion_actual
    );

    enviar_formato(
        "  Ocupacion maxima=%" PRIu32 "\r\n",
        e.ocupacion_maxima
    );

    if (e.longitud != 0U) {

        enviar_formato(
            "  Utilizacion maxima=%.2f %%\r\n",
            100.0 * (double)e.ocupacion_maxima /
            (double)e.longitud
        );
    }

    enviar(
        "Politica sensor: descartar sin espera\r\n"
        "Politica ISR: descartar sin espera\r\n"
    );

    enviar("--------------------------------\r\n");
}


/* ---------------------------------------------------------
 * DIAGNOSTICO DE TAREAS
 * --------------------------------------------------------- */

static void comando_tareas(int argc, char *argv[])
{
    (void)argv;

    if (argc != 1) {

        enviar("Uso: tareas\r\n");
        return;
    }

#if CONFIG_FREERTOS_USE_TRACE_FACILITY && \
    CONFIG_FREERTOS_USE_STATS_FORMATTING_FUNCTIONS && \
    CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS

    const size_t bytes =
        ((size_t)uxTaskGetNumberOfTasks() + 16U) * 96U;

    char *buffer = malloc(bytes);

    if (buffer == NULL) {

        enviar("Tareas: memoria insuficiente\r\n");
        return;
    }

    enviar(
        "Nombre          Estado Prio Pila Num Core\r\n"
    );

    vTaskList(buffer);
    enviar(buffer);

    enviar(
        "\r\nUso de CPU acumulado desde arranque:\r\n"
    );

    vTaskGetRunTimeStats(buffer);
    enviar(buffer);

    free(buffer);

#else

    enviar(
        "Tareas: activar trace, stats y run time "
        "stats en sdkconfig\r\n"
    );

#endif
}


/* ---------------------------------------------------------
 * ANALIZADOR DE LINEAS
 * --------------------------------------------------------- */

static void ejecutar_linea(char *linea)
{
    char *argv[CONSOLA_ARG_MAX];
    int argc = 0;

    char *contexto = NULL;

    char *token = strtok_r(
        linea, " \t", &contexto
    );

    while (token != NULL) {

        if (argc >= CONSOLA_ARG_MAX) {

            enviar(
                "Error: demasiados argumentos\r\n"
            );

            return;
        }

        argv[argc++] = token;

        token = strtok_r(
            NULL, " \t", &contexto
        );
    }

    if (argc == 0) {
        return;
    }

    for (size_t i = 0;
         i < sizeof(comandos) / sizeof(comandos[0]);
         ++i) {

        if (strcmp(
                argv[0],
                comandos[i].nombre
            ) == 0) {

            comandos[i].ejecutar(argc, argv);

            return;
        }
    }

    enviar_formato(
        "Comando desconocido: %s (escribe ayuda)\r\n",
        argv[0]
    );
}


/* ---------------------------------------------------------
 * TAREA DE CONSOLA UART0
 *
 * MODIFICACION:
 * Mostrar el comando completo antes de ejecutarlo.
 * --------------------------------------------------------- */

static void tarea_consola(void *argumento)
{
    (void)argumento;

    char linea[CONSOLA_LINEA_MAX + 1U];
    size_t longitud = 0;

    bool desbordada = false;
    bool anterior_cr = false;

    uint8_t caracter;

    enviar(
        "\r\nConsola del Taller 3. "
        "Escribe 'ayuda'.\r\n"
    );

    for (;;) {

        if (uart_read_bytes(
                CONSOLA_UART,
                &caracter,
                1,
                portMAX_DELAY
            ) != 1) {

            continue;
        }

        /* Detectar el final de una linea. */
        if (caracter == '\r' || caracter == '\n') {

            /*
             * Evitar ejecutar dos veces un comando
             * cuando el monitor envia CR + LF.
             */
            if (caracter == '\n' && anterior_cr) {

                anterior_cr = false;
                continue;
            }

            anterior_cr = (caracter == '\r');

            if (desbordada) {

                enviar(
                    "\r\nError: linea demasiado larga; "
                    "descartada completa\r\n"
                );

            } else if (longitud > 0U) {

                linea[longitud] = '\0';

                /*
                 * NUEVO:
                 * Mostrar el comando completo,
                 * incluidos todos sus argumentos.
                 *
                 * Debe hacerse antes de ejecutar_linea(),
                 * porque strtok_r() modifica el contenido.
                 */
                enviar_formato(
                    "\r\nT3> %s\r\n",
                    linea
                );

                ejecutar_linea(linea);

                /* Separar visualmente los resultados. */
                enviar("\r\n");
            }

            longitud = 0;
            desbordada = false;

            continue;
        }

        anterior_cr = false;

        if (desbordada) {

            continue;
        }

        if (longitud >= CONSOLA_LINEA_MAX) {

            desbordada = true;

        } else {

            linea[longitud++] = (char)caracter;
        }
    }
}


/* ---------------------------------------------------------
 * INICIALIZACION UART0
 * --------------------------------------------------------- */

esp_err_t consola_iniciar(void)
{
    if (s_iniciada) {

        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = uart_driver_install(
        CONSOLA_UART,
        CONSOLA_RX_BUFFER,
        CONSOLA_TX_BUFFER,
        0,
        NULL,
        0
    );

    if (err != ESP_OK) {

        return err;
    }

    const uart_config_t cfg = {
        .baud_rate = CONFIG_ESP_CONSOLE_UART_BAUDRATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT
    };

    err = uart_param_config(
        CONSOLA_UART, &cfg
    );

    if (err != ESP_OK) {

        goto error_driver;
    }

    err = uart_set_pin(
        CONSOLA_UART,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE
    );

    if (err != ESP_OK) {

        goto error_driver;
    }

    uart_vfs_dev_use_driver(CONSOLA_UART);

    if (xTaskCreate(
            tarea_consola,
            "tarea_consola",
            4096,
            NULL,
            4,
            NULL
        ) != pdPASS) {

        err = ESP_ERR_NO_MEM;

        goto error_driver;
    }

    s_iniciada = true;

    ESP_LOGI(
        TAG,
        "UART0: %d baudios; 8N1; linea maxima %d",
        CONFIG_ESP_CONSOLE_UART_BAUDRATE,
        CONSOLA_LINEA_MAX
    );

    return ESP_OK;


error_driver:

    uart_driver_delete(CONSOLA_UART);

    return err;
}