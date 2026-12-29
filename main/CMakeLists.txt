idf_component_register(
    SRCS "main.c" "reader_runtime.cpp"
    PRIV_REQUIRES reader_core reader_device reader_input reader_display reader_board esp_system esp_common heap log
)
