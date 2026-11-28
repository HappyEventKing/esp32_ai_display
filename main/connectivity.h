#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
typedef struct {
    char uri[128];
    char user[64];
    char password[64];
    char prefix[96];
    char device_name[48];
    char discovery_prefix[64];
    uint8_t default_style;
    bool discovery_enabled;
    char default_layout[24];
} mqtt_settings_t;
void connectivity_start(void);
bool connectivity_next_command(char *topic, size_t topic_size, char *value, size_t value_size);
void connectivity_touch(bool pressed, int x, int y);
bool connectivity_online(void);
esp_err_t mqtt_settings_save(const mqtt_settings_t *settings);
esp_err_t mqtt_settings_load(mqtt_settings_t *settings);
uint8_t connectivity_default_style(void);
const char *connectivity_default_layout(void);
void connectivity_publish_display_state(const char *style, const char *layout, const char *state, const char *expression);
void connectivity_publish_intensity(int intensity);
