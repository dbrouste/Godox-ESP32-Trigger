idf_component_register(SRCS "rf_transmitter.c" "rf_receiver.c" INCLUDE_DIRS "include"
    REQUIRES esp_common PRIV_REQUIRES firmware godox_waveform esp_timer esp_phy esp_wifi)
if(IDF_TARGET STREQUAL "esp32c3")
    target_link_options(${COMPONENT_LIB} INTERFACE "-T${CMAKE_CURRENT_LIST_DIR}/rf_memory_c3.ld")
else()
    target_link_options(${COMPONENT_LIB} INTERFACE "-T${CMAKE_CURRENT_LIST_DIR}/rf_memory.ld")
endif()

set_source_files_properties(rf_receiver.c PROPERTIES COMPILE_OPTIONS "-O2")
