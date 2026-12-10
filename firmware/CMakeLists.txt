idf_component_register(
    SRCS "water798_client.cc"
    INCLUDE_DIRS "."
    REQUIRES esp_http_client esp-tls espressif__cjson
)
