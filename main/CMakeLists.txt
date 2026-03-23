idf_component_register(SRCS "main.c" "wifi_manager.c" "web_portal.c"
                       PRIV_REQUIRES esp_event esp_http_server esp_netif esp_wifi mdns nvs_flash
                       INCLUDE_DIRS "")
