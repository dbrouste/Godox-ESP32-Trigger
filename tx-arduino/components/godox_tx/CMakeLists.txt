get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
idf_component_register(
    SRCS "godox_tx.c"
         "${ROOT}/components/godox_protocol/godox_protocol.c"
         "${ROOT}/components/godox_waveform/godox_dsp.c"
    INCLUDE_DIRS "."
    PRIV_INCLUDE_DIRS "${ROOT}/components/godox_protocol/include"
                     "${ROOT}/components/godox_waveform/include"
    REQUIRES esp_common
    PRIV_REQUIRES firmware freertos)
target_compile_definitions(${COMPONENT_LIB} PRIVATE GODOX_DSP_FLASH_TABLES=1 GODOX_DSP_DEFAULT_PROFILE=3)
target_compile_options(${COMPONENT_LIB} PRIVATE -O3)
target_link_options(${COMPONENT_LIB} INTERFACE
    "-T${ROOT}/components/rf_transmitter/rf_memory_c3.ld")
