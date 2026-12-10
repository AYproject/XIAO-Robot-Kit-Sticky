idf_component_register(
    SRCS "head_main.cpp" "head_face.cpp" "head_imu.cpp" "head_sound.cpp"
         "head_input.cpp"
         "../../sticky_controller/main/board/board.cpp"
         "../../sticky_controller/main/devices/sticky_battery.cpp"
         "../../sticky_controller/main/devices/sticky_display.cpp"
         "../../sticky_controller/main/devices/sticky_sht40.cpp"
         "../../sticky_controller/main/ui/canvas.cpp"
         "../../sticky_controller/main/ui/font.cpp"
    INCLUDE_DIRS "." "../../sticky_controller/main"
                 "../../sticky_controller/main/board"
                 "../../sticky_controller/main/devices"
                 "../../sticky_controller/main/ui"
    REQUIRES nvs_flash esp_timer esp_driver_gpio esp_driver_i2c
             esp_driver_ledc esp_driver_spi esp_hw_support
             bq27220 button gt911 seeed_epaper)
