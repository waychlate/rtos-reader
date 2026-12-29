set(READER_VENDOR "${CMAKE_CURRENT_LIST_DIR}/vendor")
set(READER_FT_CONFIG "${CMAKE_CURRENT_LIST_DIR}/config")
set(READER_FT_SOURCES
    ${READER_VENDOR}/freetype/src/base/ftbase.c
    ${READER_VENDOR}/freetype/src/base/ftinit.c
    ${READER_VENDOR}/freetype/src/base/ftsystem.c
    ${READER_VENDOR}/freetype/src/base/ftdebug.c
    ${READER_VENDOR}/freetype/src/base/ftbitmap.c
    ${READER_VENDOR}/freetype/src/base/ftglyph.c
    ${READER_VENDOR}/freetype/src/base/ftbbox.c
    ${READER_VENDOR}/freetype/src/truetype/truetype.c
    ${READER_VENDOR}/freetype/src/sfnt/sfnt.c
    ${READER_VENDOR}/freetype/src/smooth/smooth.c
    ${READER_VENDOR}/freetype/src/raster/raster.c
)
set(READER_CODEC_SOURCES
    ${READER_VENDOR}/miniz/miniz.c
    ${READER_VENDOR}/miniz/miniz_tinfl.c
    ${READER_VENDOR}/pngle/src/pngle.c
    ${READER_VENDOR}/esp_jpeg/tjpgd/tjpgd.c
)
set(READER_DEP_INCLUDES
    ${READER_VENDOR}/freetype/include ${READER_FT_CONFIG}
    ${READER_VENDOR}/miniz ${READER_VENDOR}/pngle/src ${READER_VENDOR}/esp_jpeg/tjpgd
)
set(READER_DEP_DEFINES FT2_BUILD_LIBRARY
    FT_CONFIG_MODULES_H="reader_ftmodule.h" FT_CONFIG_OPTIONS_H="reader_ftoption.h")
