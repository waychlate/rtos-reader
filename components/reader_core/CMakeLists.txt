idf_component_register(SRCS "reader_book.cpp" "reader_content.cpp" "reader_font.cpp"
    "reader_image.cpp" "reader_layout.cpp" "reader_application.cpp"
    INCLUDE_DIRS "include" REQUIRES reader_display reader_input reader_codecs)
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE -fstack-usage)
