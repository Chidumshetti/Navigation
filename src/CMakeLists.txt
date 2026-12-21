idf_component_register(
    SRCS "main.cpp" "clock_output.cpp" "speaker_output.cpp" "photodiode_adc.cpp" "room_detection.cpp" "../tests/speaker_test.cpp" "../tests/sense_sweep.cpp" "../tests/button_test.cpp"
    INCLUDE_DIRS "." "../include" "../tests/include"
    REQUIRES bt nvs_flash esp_wifi esp_netif esp_event lwip esp_adc esp_driver_gptimer esp_hal_ledc
)
