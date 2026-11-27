#include "connectivity.h"
#include "sdkconfig.h"
#include <stdio.h>
#include <string.h>
#if CONFIG_AI_NETWORK_ENABLE
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "mqtt_client.h"
#include "nvs_flash.h"
#include "esp_timer.h"

static const char *TAG = "network";
typedef struct { char topic[24]; char value[48]; } command_t;
static QueueHandle_t commands;
static esp_mqtt_client_handle_t client;
static volatile bool connected;
static bool mqtt_started;
static char topic_command[160], topic_availability[160], topic_touch[160];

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
        const char *prefix = CONFIG_AI_MQTT_PREFIX "/set/";
        size_t plen = strlen(prefix);
        // Reject fragmented, oversized or malformed messages instead of accepting partial commands.
        if (event->current_data_offset || event->data_len != event->total_data_len ||
            event->topic_len <= plen || memcmp(event->topic, prefix, plen) ||
            event->topic_len - plen >= sizeof(((command_t *)0)->topic) ||
            event->data_len <= 0 || event->data_len >= sizeof(((command_t *)0)->value)) return;
        command_t cmd = {0};
        memcpy(cmd.topic, event->topic + plen, event->topic_len - plen);
        memcpy(cmd.value, event->data, event->data_len);
        if (xQueueSend(commands, &cmd, 0) != pdTRUE) ESP_LOGW(TAG, "Command queue full");
    }
}
static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) esp_wifi_connect();
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        connected = false;
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP && client && !mqtt_started) {
        if (esp_mqtt_client_start(client) == ESP_OK) mqtt_started = true;
    }
}
void connectivity_start(void)
{
    if (!CONFIG_AI_WIFI_SSID[0]) { ESP_LOGW(TAG, "Wi-Fi SSID is empty; running offline"); return; }
    commands = xQueueCreate(16, sizeof(command_t));
    if (!commands) { ESP_LOGE(TAG, "Cannot allocate command queue"); return; }
    snprintf(topic_command, sizeof(topic_command), "%s/set/+", CONFIG_AI_MQTT_PREFIX);
    snprintf(topic_availability, sizeof(topic_availability), "%s/availability", CONFIG_AI_MQTT_PREFIX);
    snprintf(topic_touch, sizeof(topic_touch), "%s/event/touch", CONFIG_AI_MQTT_PREFIX);
    esp_err_t err = nvs_flash_init();
    // Never erase existing NVS automatically.
    if (err != ESP_OK) { ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err)); return; }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL));
    esp_mqtt_client_config_t mqtt = {
        .broker.address.uri = CONFIG_AI_MQTT_URI,
        .credentials.username = CONFIG_AI_MQTT_USER[0] ? CONFIG_AI_MQTT_USER : NULL,
        .credentials.authentication.password = CONFIG_AI_MQTT_PASSWORD[0] ? CONFIG_AI_MQTT_PASSWORD : NULL,
        .session.last_will = { .topic = topic_availability, .msg = "offline", .qos = 1, .retain = 1 },
    };
    client = esp_mqtt_client_init(&mqtt);
    if (!client) { ESP_LOGE(TAG, "MQTT init failed"); return; }
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event, NULL);
    wifi_config_t wifi = {0};
    snprintf((char *)wifi.sta.ssid, sizeof(wifi.sta.ssid), "%s", CONFIG_AI_WIFI_SSID);
    snprintf((char *)wifi.sta.password, sizeof(wifi.sta.password), "%s", CONFIG_AI_WIFI_PASSWORD);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi));
    ESP_ERROR_CHECK(esp_wifi_start());
}
bool connectivity_next_command(char *topic, size_t ts, char *value, size_t vs)
{
    command_t cmd;
    if (!commands || xQueueReceive(commands, &cmd, 0) != pdTRUE) return false;
    snprintf(topic, ts, "%s", cmd.topic); snprintf(value, vs, "%s", cmd.value);
    return true;
}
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
#else
void connectivity_start(void) {}
bool connectivity_next_command(char *t, size_t ts, char *v, size_t vs) { return false; }
void connectivity_touch(bool pressed, int x, int y) {}
#endif
