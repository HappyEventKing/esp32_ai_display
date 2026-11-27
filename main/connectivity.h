#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
typedef struct {
    char uri[128];
    char user[64];
    char password[64];
    char prefix[96];
} mqtt_settings_t;
void connectivity_start(void);
bool connectivity_next_command(char *topic, size_t topic_size, char *value, size_t value_size);
void connectivity_touch(bool pressed, int x, int y);
bool connectivity_online(void);
esp_err_t mqtt_settings_save(const mqtt_settings_t *settings);
