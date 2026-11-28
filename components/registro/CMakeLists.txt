idf_component_register(
    SRCS "registro.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES freertos esp_timer
)
