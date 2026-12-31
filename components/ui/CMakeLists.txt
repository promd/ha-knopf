file(GLOB FONTS "fonts/*.c")
idf_component_register(SRCS "ui.c" "ui_music.c" "icons.c" ${FONTS} INCLUDE_DIRS "." REQUIRES core lvgl)
