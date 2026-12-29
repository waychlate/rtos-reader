cmake_minimum_required(VERSION 3.22)
project(reader_host_tests C CXX)
enable_testing()
option(READER_SANITIZE "Enable host AddressSanitizer/UBSan" OFF)
if(READER_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

add_executable(board_tests
    test_board.c
    ../components/reader_board/reader_board.c
)
target_include_directories(board_tests PRIVATE ../components/reader_board/include)
target_compile_features(board_tests PRIVATE c_std_11)
target_compile_options(board_tests PRIVATE -Wall -Wextra -Werror -Wpedantic)
add_test(NAME board_validation COMMAND board_tests)

add_executable(framebuffer_tests
    test_framebuffer.c
    ../components/reader_display/reader_framebuffer.c
)
add_executable(epd_tests
    test_epd.c
    ../components/reader_display/reader_epd.c
)
foreach(target framebuffer_tests epd_tests)
    target_include_directories(${target} PRIVATE
        ../components/reader_display/include
        ../components/reader_board/include
    )
    target_compile_features(${target} PRIVATE c_std_11)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -Wpedantic)
endforeach()
add_test(NAME framebuffer_geometry COMMAND framebuffer_tests)
add_test(NAME panel_protocol_and_faults COMMAND epd_tests)
add_executable(gesture_tests test_gesture.c ../components/reader_input/reader_gesture.c)
target_include_directories(gesture_tests PRIVATE ../components/reader_input/include)
target_compile_options(gesture_tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME gestures COMMAND gesture_tests)
include(../third_party/dependencies.cmake)
add_library(reader_codecs_host STATIC ${READER_FT_SOURCES} ${READER_CODEC_SOURCES})
target_include_directories(reader_codecs_host PUBLIC ${READER_DEP_INCLUDES})
target_compile_definitions(reader_codecs_host PRIVATE ${READER_DEP_DEFINES})
target_link_libraries(reader_codecs_host PUBLIC m)
add_library(reader_core_host STATIC
    ../components/reader_core/reader_application.cpp
    ../components/reader_core/reader_book.cpp
    ../components/reader_core/reader_content.cpp
    ../components/reader_core/reader_image.cpp
    ../components/reader_core/reader_layout.cpp
    ../components/reader_core/reader_font.cpp
    ../components/reader_display/reader_framebuffer.c
)
target_include_directories(reader_core_host PUBLIC ../components/reader_core/include
    ../components/reader_display/include ../components/reader_board/include ../components/reader_input/include)
target_compile_features(reader_core_host PUBLIC cxx_std_17)
target_compile_options(reader_core_host PRIVATE -Wall -Wextra)
target_link_libraries(reader_core_host PUBLIC reader_codecs_host)
add_executable(core_tests test_core.cpp)
target_link_libraries(core_tests PRIVATE reader_core_host)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME generate_fixtures COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/make_fixtures.py ${CMAKE_BINARY_DIR}/fixtures)
set_tests_properties(generate_fixtures PROPERTIES WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/.. FIXTURES_SETUP epub_fixture)
add_test(NAME book_font_image_layout_resume COMMAND core_tests ${CMAKE_BINARY_DIR}/fixtures)
set_tests_properties(book_font_image_layout_resume PROPERTIES FIXTURES_REQUIRED epub_fixture)
add_executable(application_tests test_application.cpp)
target_link_libraries(application_tests PRIVATE reader_core_host)
add_test(NAME application_integration COMMAND application_tests ${CMAKE_BINARY_DIR}/fixtures)
set_tests_properties(application_integration PROPERTIES FIXTURES_REQUIRED epub_fixture RUN_SERIAL TRUE DEPENDS book_font_image_layout_resume)
add_executable(reader_sim ../tools/reader_sim.cpp)
target_link_libraries(reader_sim PRIVATE reader_core_host)
add_executable(fault_tests test_faults.cpp)
target_link_libraries(fault_tests PRIVATE reader_core_host)
add_test(NAME malformed_inputs_and_recovery COMMAND fault_tests ${CMAKE_BINARY_DIR}/fixtures)
set_tests_properties(malformed_inputs_and_recovery PROPERTIES FIXTURES_REQUIRED epub_fixture RUN_SERIAL TRUE DEPENDS application_integration)

if(READER_SANITIZE)
    get_property(READER_TEST_NAMES DIRECTORY PROPERTY TESTS)
    set_tests_properties(${READER_TEST_NAMES} PROPERTIES ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1")
endif()
