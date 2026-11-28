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
#include "esp_mac.h"
#include "network.h"
#include "web.h"

static const char *TAG = "mqtt";
typedef struct { char topic[24]; char value[48]; } command_t;
static QueueHandle_t commands;
static esp_mqtt_client_handle_t client;
static volatile bool connected;
static mqtt_settings_t settings;
static char topic_command[128], topic_availability[128], topic_touch[128], topic_prefix[104];
static char topic_style_state[128], topic_mode_state[128], topic_expression_state[128];
static char topic_layout_state[128];
static char topic_intensity_state[128];
static char unique_id[32];
static int current_intensity = 75;
static portMUX_TYPE state_lock = portMUX_INITIALIZER_UNLOCKED;
static char current_style[12], current_layout[24], current_mode[16] = "auto", current_expression[24] = "clear";

static void publish_discovery(const char *component, const char *object, const char *payload)
{
    char topic[192];
    int n = snprintf(topic, sizeof(topic), "%s/%s/%s_%s/config", settings.discovery_prefix, component, unique_id, object);
    if (n > 0 && n < sizeof(topic)) esp_mqtt_client_publish(client, topic, payload, 0, 1, 1);
}

static void publish_ha_discovery(void)
{
    if (!settings.discovery_prefix[0]) return;
    char mac[13], payload[1200];
    uint8_t address[6];
    esp_read_mac(address, ESP_MAC_WIFI_STA);
    snprintf(mac, sizeof(mac), "%02X%02X%02X%02X%02X%02X", address[0], address[1], address[2], address[3], address[4], address[5]);
    snprintf(unique_id, sizeof(unique_id), "aied_%s", mac);
    if (!settings.discovery_enabled) {
        publish_discovery("select", "style", "");
        publish_discovery("select", "mode", "");
        publish_discovery("select", "layout", "");
        publish_discovery("select", "expression", "");
        publish_discovery("number", "intensity", "");
        const char *expressions[] = {"neutral", "curious", "happy", "surprised", "sleepy", "sad", "angry", "love", "confused", "excited", "clear"};
        for (size_t i = 0; i < sizeof(expressions) / sizeof(expressions[0]); i++) publish_discovery("button", expressions[i], "");
        publish_discovery("binary_sensor", "touch", "");
        publish_discovery("sensor", "touch_x", "");
        publish_discovery("sensor", "touch_y", "");
        return;
    }
    snprintf(payload, sizeof(payload), "{\"name\":\"Color palette\",\"unique_id\":\"%s_style\",\"state_topic\":\"%s\",\"command_topic\":\"%s/set/style\",\"options\":[\"ocean\",\"amber\",\"rose\",\"mono\"],\"availability_topic\":\"%s\",\"payload_available\":\"online\",\"payload_not_available\":\"offline\",\"device\":{\"identifiers\":[\"%s\"],\"name\":\"%s\",\"manufacturer\":\"ESP32 AI Display\",\"model\":\"4.3 inch RGB Touch\"}}", unique_id, topic_style_state, settings.prefix, topic_availability, unique_id, settings.device_name);
    publish_discovery("select", "style", payload);
    snprintf(payload, sizeof(payload), "{\"name\":\"Layout\",\"unique_id\":\"%s_layout\",\"state_topic\":\"%s\",\"command_topic\":\"%s/set/layout\",\"options\":[\"eyes\",\"nose\",\"eyes_nose\",\"mouth\",\"eyes_mouth\",\"nose_mouth\",\"face\",\"ears\",\"eyes_ears\",\"nose_ears\",\"eyes_nose_ears\",\"mouth_ears\",\"eyes_mouth_ears\",\"nose_mouth_ears\",\"full\"],\"availability_topic\":\"%s\",\"payload_available\":\"online\",\"payload_not_available\":\"offline\",\"device\":{\"identifiers\":[\"%s\"]}}", unique_id, topic_layout_state, settings.prefix, topic_availability, unique_id);
    publish_discovery("select", "layout", payload);
    snprintf(payload, sizeof(payload), "{\"name\":\"Expression\",\"unique_id\":\"%s_expression\",\"state_topic\":\"%s\",\"command_topic\":\"%s/set/expression\",\"options\":[\"clear\",\"neutral\",\"joy\",\"laughter\",\"affection\",\"shame\",\"relief\",\"sadness\",\"teary\",\"crying\",\"sobbing\",\"wailing\",\"anger\",\"curiosity\",\"surprise\",\"fear\",\"disgust\",\"confusion\",\"sleepiness\"],\"availability_topic\":\"%s\",\"device\":{\"identifiers\":[\"%s\"]}}", unique_id, topic_expression_state, settings.prefix, topic_availability, unique_id);
    publish_discovery("select", "expression", payload);
    snprintf(payload, sizeof(payload), "{\"name\":\"Expression intensity\",\"unique_id\":\"%s_intensity\",\"state_topic\":\"%s\",\"command_topic\":\"%s/set/intensity\",\"min\":0,\"max\":100,\"step\":1,\"mode\":\"slider\",\"availability_topic\":\"%s\",\"device\":{\"identifiers\":[\"%s\"]}}", unique_id, topic_intensity_state, settings.prefix, topic_availability, unique_id);
    publish_discovery("number", "intensity", payload);
    snprintf(payload, sizeof(payload), "{\"name\":\"Mode\",\"unique_id\":\"%s_mode\",\"state_topic\":\"%s\",\"command_topic\":\"%s/set/state\",\"options\":[\"auto\",\"idle\",\"listening\",\"thinking\",\"speaking\"],\"availability_topic\":\"%s\",\"payload_available\":\"online\",\"payload_not_available\":\"offline\",\"device\":{\"identifiers\":[\"%s\"]}}", unique_id, topic_mode_state, settings.prefix, topic_availability, unique_id);
    publish_discovery("select", "mode", payload);
    const char *expressions[] = {"neutral", "curious", "happy", "surprised", "sleepy", "sad", "angry", "love", "confused", "excited", "clear"};
    for (size_t i = 0; i < sizeof(expressions) / sizeof(expressions[0]); i++) {
        snprintf(payload, sizeof(payload), "{\"name\":\"%s\",\"unique_id\":\"%s_expression_%s\",\"command_topic\":\"%s/set/expression\",\"payload_press\":\"%s\",\"availability_topic\":\"%s\",\"payload_available\":\"online\",\"payload_not_available\":\"offline\",\"device\":{\"identifiers\":[\"%s\"]}}", expressions[i], unique_id, expressions[i], settings.prefix, expressions[i], topic_availability, unique_id);
        publish_discovery("button", expressions[i], payload);
    }
    snprintf(payload, sizeof(payload), "{\"name\":\"Touch\",\"unique_id\":\"%s_touch\",\"state_topic\":\"%s\",\"value_template\":\"{{ value_json.pressed }}\",\"payload_on\":\"true\",\"payload_off\":\"false\",\"device_class\":\"occupancy\",\"availability_topic\":\"%s\",\"payload_available\":\"online\",\"payload_not_available\":\"offline\",\"device\":{\"identifiers\":[\"%s\"]}}", unique_id, topic_touch, topic_availability, unique_id);
    publish_discovery("binary_sensor", "touch", payload);
    snprintf(payload, sizeof(payload), "{\"name\":\"Touch X\",\"unique_id\":\"%s_touch_x\",\"state_topic\":\"%s\",\"value_template\":\"{{ value_json.x }}\",\"availability_topic\":\"%s\",\"payload_available\":\"online\",\"payload_not_available\":\"offline\",\"device\":{\"identifiers\":[\"%s\"]}}", unique_id, topic_touch, topic_availability, unique_id);
    publish_discovery("sensor", "touch_x", payload);
    snprintf(payload, sizeof(payload), "{\"name\":\"Touch Y\",\"unique_id\":\"%s_touch_y\",\"state_topic\":\"%s\",\"value_template\":\"{{ value_json.y }}\",\"availability_topic\":\"%s\",\"payload_available\":\"online\",\"payload_not_available\":\"offline\",\"device\":{\"identifiers\":[\"%s\"]}}", unique_id, topic_touch, topic_availability, unique_id);
    publish_discovery("sensor", "touch_y", payload);
}

static void mqtt_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_mqtt_event_handle_t event = data;
    if (id == MQTT_EVENT_CONNECTED) {
        connected = true;
        esp_mqtt_client_subscribe(client, topic_command, 1);
        esp_mqtt_client_publish(client, topic_availability, "online", 0, 1, 1);
        publish_ha_discovery();
        char style[sizeof(current_style)], layout[sizeof(current_layout)], mode[sizeof(current_mode)], expression[sizeof(current_expression)];
        int intensity;
        portENTER_CRITICAL(&state_lock);
        memcpy(style, current_style, sizeof(style)); memcpy(layout, current_layout, sizeof(layout));
        memcpy(mode, current_mode, sizeof(mode)); memcpy(expression, current_expression, sizeof(expression));
        intensity = current_intensity;
        portEXIT_CRITICAL(&state_lock);
        connectivity_publish_display_state(style, layout, mode, expression);
        connectivity_publish_intensity(intensity);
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
esp_err_t mqtt_settings_load(mqtt_settings_t *v)
{
    nvs_handle_t n;
    esp_err_t err = nvs_open("ai_mqtt", NVS_READONLY, &n);
    if (err != ESP_OK) return err;
    size_t size = sizeof(*v);
    err = nvs_get_blob(n, "config", v, &size);
    nvs_close(n);
    if (err != ESP_OK) return err;
    const size_t legacy_size = offsetof(mqtt_settings_t, device_name);
    if (size == legacy_size) {
        memset((uint8_t *)v + legacy_size, 0, sizeof(*v) - legacy_size);
        strlcpy(v->device_name, "AI Display", sizeof(v->device_name));
        strlcpy(v->discovery_prefix, "homeassistant", sizeof(v->discovery_prefix));
        v->discovery_enabled = true;
        strlcpy(v->default_layout, "eyes", sizeof(v->default_layout));
    } else if (size == offsetof(mqtt_settings_t, default_layout)) {
        memset((uint8_t *)v + size, 0, sizeof(*v) - size);
        strlcpy(v->default_layout, "eyes", sizeof(v->default_layout));
    } else if (size != sizeof(*v)) {
        memset(v, 0, sizeof(*v));
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}
uint8_t connectivity_default_style(void) { return settings.default_style; }
const char *connectivity_default_layout(void) { return settings.default_layout[0] ? settings.default_layout : "eyes"; }
void connectivity_publish_display_state(const char *style, const char *layout, const char *state, const char *expression)
{
    portENTER_CRITICAL(&state_lock);
    if (style) strlcpy(current_style, style, sizeof(current_style));
    if (layout) strlcpy(current_layout, layout, sizeof(current_layout));
    if (state) strlcpy(current_mode, state, sizeof(current_mode));
    if (expression) strlcpy(current_expression, expression, sizeof(current_expression));
    portEXIT_CRITICAL(&state_lock);
    if (!connected) return;
    if (style) esp_mqtt_client_publish(client, topic_style_state, style, 0, 1, 1);
    if (layout) esp_mqtt_client_publish(client, topic_layout_state, layout, 0, 1, 1);
    if (state) esp_mqtt_client_publish(client, topic_mode_state, state, 0, 1, 1);
    if (expression) esp_mqtt_client_publish(client, topic_expression_state, expression, 0, 1, 1);
}
void connectivity_publish_intensity(int intensity)
{
    portENTER_CRITICAL(&state_lock);
    current_intensity = intensity;
    portEXIT_CRITICAL(&state_lock);
    if (!connected) return;
    char value[4];
    snprintf(value, sizeof(value), "%d", intensity);
    esp_mqtt_client_publish(client, topic_intensity_state, value, 0, 1, 1);
}
static void mqtt_start_task(void *arg)
{
    while (!network_online()) vTaskDelay(pdMS_TO_TICKS(1000));
    snprintf(topic_prefix, sizeof(topic_prefix), "%s/set/", settings.prefix);
    snprintf(topic_command, sizeof(topic_command), "%s+", topic_prefix);
    snprintf(topic_availability, sizeof(topic_availability), "%s/availability", settings.prefix);
    snprintf(topic_touch, sizeof(topic_touch), "%s/event/touch", settings.prefix);
    snprintf(topic_style_state, sizeof(topic_style_state), "%s/state/style", settings.prefix);
    snprintf(topic_mode_state, sizeof(topic_mode_state), "%s/state/mode", settings.prefix);
    snprintf(topic_expression_state, sizeof(topic_expression_state), "%s/state/expression", settings.prefix);
    snprintf(topic_layout_state, sizeof(topic_layout_state), "%s/state/layout", settings.prefix);
    snprintf(topic_intensity_state, sizeof(topic_intensity_state), "%s/state/intensity", settings.prefix);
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
    memset(&settings, 0, sizeof(settings));
    if (mqtt_settings_load(&settings) != ESP_OK) memset(&settings, 0, sizeof(settings));
    strlcpy(current_style, (const char *[]) {"ocean", "amber", "rose", "mono"}[settings.default_style & 3], sizeof(current_style));
    strlcpy(current_layout, connectivity_default_layout(), sizeof(current_layout));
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
        esp_mqtt_client_enqueue(client, topic_touch, payload, 0, 0, 0, false);
        last = now;
    }
    previous = pressed;
}
