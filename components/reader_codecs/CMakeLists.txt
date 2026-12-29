include(${CMAKE_CURRENT_LIST_DIR}/../../third_party/dependencies.cmake)
idf_component_register(SRCS ${READER_FT_SOURCES} ${READER_CODEC_SOURCES}
    INCLUDE_DIRS ${READER_DEP_INCLUDES})
target_compile_definitions(${COMPONENT_LIB} PRIVATE ${READER_DEP_DEFINES})
# GCC 15 diagnoses upstream stack-backed temporary streams/scan buffers after
# their last use; keep this compatibility suppression confined to vendor code.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-dangling-pointer -Wno-type-limits)
target_compile_options(${COMPONENT_LIB} PRIVATE -fstack-usage)
