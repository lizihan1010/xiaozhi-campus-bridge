idf_component_register(
    SRCS "water798_client.cc" "shower.cc"
    INCLUDE_DIRS "."
    REQUIRES esp_http_client esp-tls espressif__cjson esp_wifi esp_timer esp_hw_support nvs_flash esp_rom
)
