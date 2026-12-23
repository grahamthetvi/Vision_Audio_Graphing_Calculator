idf_component_register(
    SRCS "keypad.cpp" "numpad_decoder.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_timer usb
)
