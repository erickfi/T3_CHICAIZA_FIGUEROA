idf_component_register(
    SRCS "guardiana.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common freertos
    PRIV_REQUIRES log
)