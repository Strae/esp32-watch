idf_component_register(
    SRCS "pet_app.c" "pet_ui.c" "pet_ui_shell.c" "pet_ui_timer.c" "pet_ui_face.c" "pet_ui_sync.c" "pet_ui_studio.c" "pet_ui_gallery.c" "pet_ui_lang.c" "pet_i18n.c" "pet_weather.c" "pet_media.c" "pet_radio.c" "pet_store.c" "pet_log.c" "pet_audio.c"
         "fonts/pet_font_s.c" "fonts/pet_font_m.c" "fonts/pet_font_l.c" "fonts/pet_font_clock.c"
    INCLUDE_DIRS "include"
    REQUIRES watch_board lvgl pet_core pet_render pet_game pet_sound maze_game
    PRIV_REQUIRES esp_timer esp_wifi esp_event esp_hw_support nvs_flash esp_netif esp_http_client esp-tls mbedtls esp_http_server fatfs vfs waveshare__esp32_s3_touch_amoled_2_06
)
