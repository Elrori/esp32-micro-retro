idf_component_register(SRCS "main.c" "pdm_audio.c" INCLUDE_DIRS "." REQUIRES retro-go gpsp xjit esp_timer heap esp_driver_i2s)
rg_setup_compile_options(-O2)
