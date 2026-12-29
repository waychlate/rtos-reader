cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Components declare their dependencies; keep the initial firmware small.
idf_build_set_property(MINIMAL_BUILD ON)
project(rtos-reader)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/.idf-version" READER_IDF_VERSION)
if(NOT IDF_VER STREQUAL READER_IDF_VERSION)
    message(FATAL_ERROR "rtos-reader requires ESP-IDF ${READER_IDF_VERSION}; found ${IDF_VER}")
endif()
if(NOT IDF_TARGET STREQUAL "esp32c3")
    message(FATAL_ERROR "rtos-reader requires esp32c3. Run: idf.py set-target esp32c3")
endif()

if(NOT CONFIG_COMPILER_CXX_EXCEPTIONS OR NOT CONFIG_FATFS_LFN_HEAP)
    message(FATAL_ERROR "Reader requires C++ exceptions and heap long filenames. Use fresh sdkconfig.defaults (see README), or enable these options in menuconfig.")
endif()
