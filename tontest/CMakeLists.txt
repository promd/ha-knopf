cmake_minimum_required(VERSION 3.16)
# Eigenständige Testfirmware für die Klinke. Partitionen und Einstellungen wie die Hauptfirmware,
# damit sie an 0x20000 passt und WLAN und Token unberührt lässt.
set(EXTRA_COMPONENT_DIRS ../components ../components/vendor)
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/../sdkconfig.defaults")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
set(COMPONENTS main)
idf_build_set_property(COMPILE_DEFINITIONS "LV_DRAW_SW_SUPPORT_RGB565_SWAPPED=1" APPEND)
project(tontest)
