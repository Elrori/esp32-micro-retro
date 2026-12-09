idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES retro-go gpsp xjit esp_timer heap)
rg_setup_compile_options(-O2)
