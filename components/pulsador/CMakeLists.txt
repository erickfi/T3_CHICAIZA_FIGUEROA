idf_component_register(
    SRCS "pulsador.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio
    PRIV_REQUIRES freertos esp_timer log guardiana
)