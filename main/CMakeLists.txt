idf_component_register(SRCS "rgb_lcd_example_main.c" "eyes_ui.c" "connectivity.c" "network.c" "web.c"
                       PRIV_REQUIRES esp_lcd esp_timer driver esp_wifi esp_event esp_netif nvs_flash mqtt esp_http_server
                       INCLUDE_DIRS "."
                       EMBED_TXTFILES "index.html")
