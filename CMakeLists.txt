# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/third_party/esp32_iq_tx/firmware")
set(PROJECT_VER "0.7.0-c3")
set(COMPONENTS main)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(Godox-S3-Trigger)
if(NOT IDF_TARGET STREQUAL "esp32s3" AND NOT IDF_TARGET STREQUAL "esp32c3")
    message(FATAL_ERROR "Only ESP32-S3 and ESP32-C3 are supported; got ${IDF_TARGET}")
endif()
include("$ENV{IDF_PATH}/tools/cmake/version.cmake")
if(NOT "${IDF_VERSION_MAJOR}.${IDF_VERSION_MINOR}" STREQUAL "5.5")
    message(FATAL_ERROR "Private PHY integration requires ESP-IDF 5.5.x; got $ENV{IDF_VERSION}")
endif()
