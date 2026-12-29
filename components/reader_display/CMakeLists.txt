idf_component_register(
    SRCS "reader_framebuffer.c" "reader_epd.c" "reader_display_bringup.c"
    INCLUDE_DIRS "include"
    REQUIRES reader_board
    PRIV_REQUIRES esp_driver_gpio esp_driver_spi esp_timer freertos heap log
)
