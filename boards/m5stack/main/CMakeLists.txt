set(terminal "../../../main")
set(bsp "../../../components/bsp")
idf_component_register(
    SRCS "main.cpp"
         "${bsp}/src/bsp_m5stack.cpp"
         "${terminal}/demo_ble.c"
         "${terminal}/demo_radio.c"
         "${terminal}/passport_protocol.c"
         "${terminal}/passport_host.c"
         "${terminal}/passport_theme.c"
         "${terminal}/adpcm.c"
         "${terminal}/lv_font_terminal_zh_16.c"
         "${terminal}/lv_font_terminal_extra_16.c"
    INCLUDE_DIRS "${terminal}" "${bsp}/include"
    REQUIRES bt esp_event esp_netif esp_timer esp_pm esp_lcd nvs_flash
)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    PASSPORT_M5STACK=1 PASSPORT_DEVICE_NAME="AI Passport ${PASSPORT_BOARD}")
