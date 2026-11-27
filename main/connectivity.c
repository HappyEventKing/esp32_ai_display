#include "connectivity.h"
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_event.h"
#include "esp_log.h"
#include "mqtt_client.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_timer.h"
#include "network.h"
#include "web.h"

static const char *TAG = "mqtt";
typedef struct { char topic[24]; char value[48]; } command_t;
static QueueHandle_t commands;
static esp_mqtt_client_handle_t client;
static volatile bool connected;
static mqtt_settings_t settings;
static char topic_command[128], topic_availability[128], topic_touch[128], topic_prefix[104];

static void mqtt_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_mqtt_event_handle_t event = data;
    if (id == MQTT_EVENT_CONNECTED) {
        connected = true;
        esp_mqtt_client_subscribe(client, topic_command, 1);
        esp_mqtt_client_publish(client, topic_availability, "online", 0, 1, 1);
        ESP_LOGI(TAG, "MQTT connected");
    } else if (id == MQTT_EVENT_DISCONNECTED) {
        connected = false;
        ESP_LOGW(TAG, "MQTT disconnected");
    } else if (id == MQTT_EVENT_DATA) {
        size_t plen = strlen(topic_prefix);
        if (event->current_data_offset || event->data_len != event->total_data_len ||
            event->topic_len <= plen || memcmp(event->topic, topic_prefix, plen) ||
            event->topic_len - plen >= sizeof(((command_t *)0)->topic) ||
            event->data_len <= 0 || event->data_len >= sizeof(((command_t *)0)->value)) return;
        command_t cmd = {0};
        memcpy(cmd.topic, event->topic + plen, event->topic_len - plen);
        memcpy(cmd.value, event->data, event->data_len);
        if (xQueueSend(commands, &cmd, 0) != pdTRUE) ESP_LOGW(TAG, "Command queue full");
    }
}
esp_err_t mqtt_settings_save(const mqtt_settings_t *v)
{
    nvs_handle_t n;
    esp_err_t err = nvs_open("ai_mqtt", NVS_READWRITE, &n);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(n, "config", v, sizeof(*v));
    if (err == ESP_OK) err = nvs_commit(n);
    nvs_close(n);
    return err;
}
static void mqtt_start_task(void *arg)
{
    while (!network_online()) vTaskDelay(pdMS_TO_TICKS(1000));
    snprintf(topic_prefix, sizeof(topic_prefix), "%s/set/", settings.prefix);
    snprintf(topic_command, sizeof(topic_command), "%s+", topic_prefix);
    snprintf(topic_availability, sizeof(topic_availability), "%s/availability", settings.prefix);
    snprintf(topic_touch, sizeof(topic_touch), "%s/event/touch", settings.prefix);
    esp_mqtt_client_config_t mqtt = {
        .broker.address.uri = settings.uri,
        .credentials.username = settings.user[0] ? settings.user : NULL,
        .credentials.authentication.password = settings.password[0] ? settings.password : NULL,
        .session.last_will = { .topic = topic_availability, .msg = "offline", .qos = 1, .retain = 1 },
    };
    client = esp_mqtt_client_init(&mqtt);
    if (client) {
        esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event, NULL);
        if (esp_mqtt_client_start(client) != ESP_OK) ESP_LOGE(TAG, "MQTT start failed");
    } else ESP_LOGE(TAG, "MQTT init failed");
    vTaskDelete(NULL);
}
void connectivity_start(void)
{
    commands = xQueueCreate(16, sizeof(command_t));
    if (!commands) { ESP_LOGE(TAG, "Cannot allocate command queue"); return; }
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) { ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err)); return; }
    nvs_handle_t n;
    size_t size = sizeof(settings);
    if (nvs_open("ai_mqtt", NVS_READONLY, &n) == ESP_OK) {
        if (nvs_get_blob(n, "config", &settings, &size) != ESP_OK || size != sizeof(settings)) memset(&settings, 0, sizeof(settings));
        nvs_close(n);
    }
    if (network_start() != ESP_OK || web_start() != ESP_OK) { ESP_LOGE(TAG, "Network setup failed"); return; }
    if (settings.uri[0] && settings.prefix[0] && xTaskCreate(mqtt_start_task, "mqtt_start", 4096, NULL, 3, NULL) != pdPASS)
        ESP_LOGE(TAG, "Cannot start MQTT task");
}
bool connectivity_next_command(char *topic, size_t ts, char *value, size_t vs)
{
    command_t cmd;
    if (!commands || xQueueReceive(commands, &cmd, 0) != pdTRUE) return false;
    snprintf(topic, ts, "%s", cmd.topic); snprintf(value, vs, "%s", cmd.value); return true;
}
bool connectivity_online(void) { return connected; }
void connectivity_touch(bool pressed, int x, int y)
{
    static bool previous;
    static int64_t last;
    int64_t now = esp_timer_get_time();
    if (connected && (pressed != previous || (pressed && now - last >= 200000))) {
        char payload[96];
        snprintf(payload, sizeof(payload), "{\"pressed\":%s,\"x\":%d,\"y\":%d}", pressed ? "true" : "false", x, y);
        esp_mqtt_client_enqueue(client, topic_touch, payload, 0, 0, 0, true);
        last = now;
    }
    previous = pressed;
}
