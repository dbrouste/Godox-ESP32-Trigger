idf_component_register(SRCS "main.c" "usb_console.c" INCLUDE_DIRS "."
    PRIV_REQUIRES console godox_trigger godox_protocol rf_transmitter stage_control stage_ui remote_ctrl
    esp_app_format esp_hw_support spi_flash esp_timer nvs_flash esp_event esp_driver_usb_serial_jtag)
# Force extraction from libmain before the SDK console introduces the wrapped call.
target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=linenoise" "-Wl,--undefined=__wrap_linenoise")
