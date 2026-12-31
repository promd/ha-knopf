idf_component_register(SRCS "main.c" "tone.c" PRIV_REQUIRES ui board lvgl core esp_timer esp_driver_i2s esp_driver_gpio)
if(DEFINED ENV{KNOPF_EMULATOR})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KNOPF_EMULATOR)
endif()
