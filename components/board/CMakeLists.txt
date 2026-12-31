idf_component_register(SRCS "board.c" INCLUDE_DIRS "." REQUIRES core lvgl PRIV_REQUIRES driver esp_driver_i2c esp_driver_spi esp_driver_ledc esp_driver_gpio esp_lcd esp_lcd_st77916 esp_timer)
if(DEFINED ENV{KNOPF_EMULATOR})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KNOPF_EMULATOR)
endif()
