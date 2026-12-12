set(MINIZ_DIR "${CMAKE_CURRENT_LIST_DIR}/../../components/retro-go/libs/miniz")
idf_component_register(SRCS "main.c" "pdm_audio.c" "rom_loader.c" "${MINIZ_DIR}/miniz.c"
    INCLUDE_DIRS "." REQUIRES retro-go gpsp xjit esp_timer heap esp_driver_i2s)
rg_setup_compile_options(-O2)
# The ESP ROM miniz has a different ABI and no ZIP reader. Keep our copy local.
set_property(SOURCE rom_loader.c "${MINIZ_DIR}/miniz.c" APPEND PROPERTY COMPILE_DEFINITIONS
    MINIZ_NO_TIME MINIZ_NO_DEFLATE_APIS MINIZ_NO_ZLIB_APIS MINIZ_NO_ZLIB_COMPATIBLE_NAMES
    mz_free=gba_mz_free mz_crc32=gba_mz_crc32 mz_adler32=gba_mz_adler32
    tinfl_decompress=gba_tinfl_decompress tinfl_decompress_mem_to_heap=gba_tinfl_heap
    tinfl_decompress_mem_to_mem=gba_tinfl_mem tinfl_decompress_mem_to_callback=gba_tinfl_cb)
