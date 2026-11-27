#pragma once
#include "esp_err.h"
#include <stdbool.h>
esp_err_t network_start(void);
esp_err_t network_connect(const char *ssid,const char *password);
bool network_online(void);
