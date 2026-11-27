#pragma once
#include <stdbool.h>
#include <stddef.h>
void connectivity_start(void);
bool connectivity_next_command(char *topic, size_t topic_size, char *value, size_t value_size);
void connectivity_touch(bool pressed, int x, int y);
