idf_component_register(SRCS "net.c" "setup.c" "settings.c" "update.c" "art.c" INCLUDE_DIRS "." REQUIRES core ui
    PRIV_REQUIRES esp_wifi esp_netif esp_event esp_http_server esp_http_client nvs_flash esp_websocket_client mbedtls esp_timer json player app_update esp_app_format bootloader_support esp_eth)
if(DEFINED ENV{KNOPF_EMULATOR})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KNOPF_EMULATOR)
    if(DEFINED ENV{KNOPF_TOKEN})
        target_compile_definitions(${COMPONENT_LIB} PRIVATE KNOPF_TOKEN="$ENV{KNOPF_TOKEN}")
    endif()
endif()
