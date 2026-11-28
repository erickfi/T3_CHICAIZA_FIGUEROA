idf_component_register(
    SRCS "inversion.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES freertos esp_timer
)