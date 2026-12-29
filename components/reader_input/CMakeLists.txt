idf_component_register(SRCS "reader_gesture.c" "reader_input.c" INCLUDE_DIRS "include"
    REQUIRES reader_board freertos PRIV_REQUIRES esp_driver_gpio esp_timer log)
