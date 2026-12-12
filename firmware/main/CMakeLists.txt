idf_component_register(SRCS "main.c" "board.c" "audio.c" "network.c" "wire.c" INCLUDE_DIRS "."
  REQUIRES core esp_driver_gpio esp_driver_ledc esp_driver_i2s esp_driver_i2c esp_driver_spi
           esp_http_client esp_http_server esp_wifi esp_netif esp_lcd esp_adc esp_timer
           nvs_flash esp_partition app_update esp_event mbedtls esp_system)
