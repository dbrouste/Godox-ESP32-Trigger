idf_component_register(
    SRCS "remote_cmd.c" "ble_nimble.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES stage_control rf_transmitter esp_app_format esp_driver_gpio esp_timer esp_system freertos bt
)
