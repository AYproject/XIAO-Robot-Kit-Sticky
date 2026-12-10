idf_component_register(
    SRCS "controller.cpp" "link.cpp" "voice.cpp" "ui/robot_ui.cpp"
         "board/board.cpp" "devices/sticky_battery.cpp" "devices/sticky_buttons.cpp"
         "devices/sticky_buzzer.cpp" "devices/sticky_display.cpp" "devices/sticky_microphone.cpp"
         "devices/sticky_touch.cpp" "devices/sticky_sht40.cpp" "ui/canvas.cpp" "ui/font.cpp"
    INCLUDE_DIRS "." "board" "devices" "ui" "../../shared_protocol"
    REQUIRES bt nvs_flash esp_timer esp_driver_gpio esp_driver_i2c esp_driver_i2s
             esp_driver_ledc esp_driver_spi esp_hw_support bq27220 button gt911 seeed_epaper)
