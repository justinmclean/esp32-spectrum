idf_component_register(
    SRCS "main.cpp" "screen.cpp" "lines.cpp" "labels.cpp" "phones.cpp" "scan.cpp" "dect.cpp" "zigbee.cpp" "preamble.cpp"
    INCLUDE_DIRS "."
    REQUIRES receiver driver esp_lcd esp_adc esp_mm esp_timer efuse nvs_flash esp_driver_usb_serial_jtag)
