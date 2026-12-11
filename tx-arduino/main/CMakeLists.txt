idf_component_register(SRCS "main.cpp" "rf_reference.c" INCLUDE_DIRS "."
    REQUIRES arduino-esp32 godox_tx
    PRIV_REQUIRES esp_wifi esp_phy esp_event freertos)
