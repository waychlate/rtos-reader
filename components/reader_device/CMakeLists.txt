idf_component_register(SRCS "reader_device.c" INCLUDE_DIRS "include"
    REQUIRES reader_display freertos
    PRIV_REQUIRES esp_driver_gpio esp_driver_spi esp_driver_sdspi sdmmc fatfs esp_timer heap log)
