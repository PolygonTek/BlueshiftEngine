cmake_minimum_required(VERSION 3.10)

project(libtiff C)

# libtiff 4.7.2 from https://download.osgeo.org/libtiff/tiff-4.7.2.tar.gz
# Build the C library with the engine's zlib and only the codecs used by Image.
include(TestBigEndian)
test_big_endian(HOST_BIG_ENDIAN)
set(WORDS_BIGENDIAN ${HOST_BIG_ENDIAN})
set(SIZEOF_SIZE_T ${CMAKE_SIZEOF_VOID_P})
math(EXPR size_bits "${SIZEOF_SIZE_T} * 8")
set(TIFF_SSIZE_T int${size_bits}_t)
foreach(bits 8 16 32 64)
    set(TIFF_INT${bits}_T int${bits}_t)
    set(TIFF_UINT${bits}_T uint${bits}_t)
endforeach()

set(HAVE_IEEEFP 1)
set(HAVE_ASSERT_H 1)
set(HAVE_FCNTL_H 1)
set(HAVE_SYS_TYPES_H 1)
if(WIN32)
    set(HAVE_IO_H 1)
else()
    set(HAVE_UNISTD_H 1)
    set(HAVE_FSEEKO 1)
endif()

set(LZW_SUPPORT 1)
set(PACKBITS_SUPPORT 1)
set(ZIP_SUPPORT 1)
set(TIFF_MAX_DIR_COUNT 1048576)
configure_file(tiffconf.h.cmake.in tiffconf.h @ONLY)
configure_file(tif_config.h.cmake.in tif_config.h @ONLY)

add_library(libtiff STATIC
    tif_aux.c
    tif_close.c
    tif_codec.c
    tif_color.c
    tif_compress.c
    tif_dir.c
    tif_dirinfo.c
    tif_dirread.c
    tif_dirwrite.c
    tif_dumpmode.c
    tif_error.c
    tif_extension.c
    tif_flush.c
    tif_getimage.c
    tif_hash_set.c
    tif_lzw.c
    tif_open.c
    tif_packbits.c
    tif_predict.c
    tif_print.c
    tif_read.c
    tif_strip.c
    tif_swab.c
    tif_tile.c
    tif_unix.c
    tif_version.c
    tif_warning.c
    tif_write.c
    tif_zip.c)

# The portable I/O backend uses the POSIX spellings of CRT functions on Windows.
if(MSVC)
    target_compile_definitions(libtiff PRIVATE _CRT_NONSTDC_NO_WARNINGS _CRT_SECURE_NO_WARNINGS)
endif()
target_include_directories(libtiff PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(libtiff PRIVATE zlib)
set_target_properties(libtiff PROPERTIES
    FOLDER ThirdParty
    PREFIX ""
    ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/Library/${ENGINE_BUILD_PLATFORM_DIR})
