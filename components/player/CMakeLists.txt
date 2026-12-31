idf_component_register(SRCS "player.cpp" "sink.cpp" "cover.c" "image.c" INCLUDE_DIRS "."
    PRIV_REQUIRES core lvgl sendspin-cpp mdns nvs_flash esp_wifi esp_timer esp_driver_i2s esp_driver_gpio esp_app_format)
if(DEFINED ENV{KNOPF_EMULATOR})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KNOPF_EMULATOR)
endif()
