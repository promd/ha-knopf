cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS components/vendor)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
set(COMPONENTS main)
# LVGL 9.4 hat für dieses Farbformat keinen Kconfig-Eintrag und schaltet es unter ESP-IDF sonst stillschweigend ab.
# Dann bleiben die Bildpuffer leer und das Display zeigt nur Rauschen.
idf_build_set_property(COMPILE_DEFINITIONS "LV_DRAW_SW_SUPPORT_RGB565_SWAPPED=1" APPEND)
set(PROJECT_VER "12")
project(knopf)
