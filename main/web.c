#include "web.h"
#include "network.h"
#include "connectivity.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "esp_http_server.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

extern const unsigned char index_html_start[] asm("_binary_index_html_start");
extern const unsigned char index_html_end[] asm("_binary_index_html_end");
static esp_err_t index_handler(httpd_req_t *r)
{
    httpd_resp_set_type(r,"text/html; charset=utf-8");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    return httpd_resp_send(r,(const char *)index_html_start,index_html_end-index_html_start-1);
}
static esp_err_t status_handler(httpd_req_t *r)
{
    char body[96];
    snprintf(body,sizeof(body),"{\"wifi\":%s,\"mqtt\":%s}",network_online()?"true":"false",connectivity_online()?"true":"false");
    httpd_resp_set_type(r,"application/json"); httpd_resp_set_hdr(r,"Cache-Control","no-store");
    return httpd_resp_sendstr(r,body);
}
static esp_err_t settings_handler(httpd_req_t *r)
{
    mqtt_settings_t s = {0};
    mqtt_settings_load(&s);
    char body[640];
    const char *styles[] = {"ocean","amber","rose","mono"};
    snprintf(body, sizeof(body), "{\"uri\":\"%s\",\"prefix\":\"%s\",\"device_name\":\"%s\",\"discovery_prefix\":\"%s\",\"style\":\"%s\",\"layout\":\"%s\",\"discovery\":%s}",
        s.uri, s.prefix, s.device_name, s.discovery_prefix, styles[s.default_style & 3], s.default_layout[0] ? s.default_layout : "eyes", s.discovery_enabled ? "true" : "false");
    memset(&s, 0, sizeof(s));
    httpd_resp_set_type(r, "application/json"); httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_sendstr(r, body);
}
static bool decode(char *s)
{
    char *d=s;
    while (*s) {
        if (*s=='+') { *d++=' '; s++; }
        else if (*s=='%') {
            if (!s[1] || !s[2] || !isxdigit((unsigned char)s[1]) || !isxdigit((unsigned char)s[2])) return false;
            char hex[3]={s[1],s[2],0}; int c=strtol(hex,NULL,16);
            if (!c) return false;
            *d++=c; s+=3;
        } else *d++=*s++;
    }
    *d=0; return true;
}
static bool field(const char *body, const char *key, char *out, size_t size)
{
    // URL encoding can triple the length of each byte.
    char encoded[400];
    if (httpd_query_key_value(body,key,encoded,sizeof(encoded)) != ESP_OK || !decode(encoded) || strlen(encoded)>=size) return false;
    strlcpy(out,encoded,size); memset(encoded,0,sizeof(encoded)); return true;
}
static bool read_body(httpd_req_t *r, char *body, size_t size)
{
    if (r->content_len<=0 || r->content_len>=size) return false;
    int used=0;
    while (used<r->content_len) { int n=httpd_req_recv(r,body+used,r->content_len-used); if(n<=0)return false; used+=n; }
    body[used]=0; return true;
}
static esp_err_t wifi_handler(httpd_req_t *r)
{
    char body[512]={0}, ssid[32]={0}, pass[64]={0};
    bool ok=read_body(r,body,sizeof(body)) && field(body,"ssid",ssid,sizeof(ssid)) && field(body,"pass",pass,sizeof(pass));
    memset(body,0,sizeof(body));
    if (!ok) { memset(pass,0,sizeof(pass)); httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Invalid Wi-Fi settings"); return ESP_OK; }
    esp_err_t e=network_connect(ssid,pass); memset(pass,0,sizeof(pass));
    if(e!=ESP_OK) { httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"Wi-Fi failed; previous settings restored"); return ESP_OK; }
    return httpd_resp_sendstr(r,"Wi-Fi connected. Find the device IP in the serial log or router; reconnect to your home network.");
}
static esp_err_t mqtt_handler(httpd_req_t *r)
{
    char body[1200]={0}; mqtt_settings_t s={0}, old={0};
    mqtt_settings_load(&old);
    strlcpy(s.user, old.user, sizeof(s.user)); strlcpy(s.password, old.password, sizeof(s.password));
    bool ok=read_body(r,body,sizeof(body)) && field(body,"uri",s.uri,sizeof(s.uri)) &&
        field(body,"prefix",s.prefix,sizeof(s.prefix)) && field(body,"device_name",s.device_name,sizeof(s.device_name)) &&
        field(body,"discovery_prefix",s.discovery_prefix,sizeof(s.discovery_prefix));
    char style[12]={0}, layout[24]={0}, clear_auth[8]={0}, discovery[8]={0};
    if (ok) ok=field(body,"style",style,sizeof(style)) && field(body,"layout",layout,sizeof(layout));
    char new_user[64]={0}, new_password[64]={0};
    if (ok && field(body,"user",new_user,sizeof(new_user)) && field(body,"password",new_password,sizeof(new_password))) {
        if (new_user[0]) strlcpy(s.user,new_user,sizeof(s.user));
        if (new_password[0]) strlcpy(s.password,new_password,sizeof(s.password));
    }
    if (ok && field(body,"clear_auth",clear_auth,sizeof(clear_auth)) && !strcmp(clear_auth,"1")) { memset(s.user,0,sizeof(s.user)); memset(s.password,0,sizeof(s.password)); }
    if (ok) {
        if (field(body,"discovery",discovery,sizeof(discovery))) s.discovery_enabled = !strcmp(discovery,"1");
        else s.discovery_enabled = false;
        s.default_style = !strcmp(style,"amber") ? 1 : !strcmp(style,"rose") ? 2 : !strcmp(style,"mono") ? 3 : 0;
        strlcpy(s.default_layout,layout,sizeof(s.default_layout));
    }
    memset(body,0,sizeof(body));
    memset(new_user,0,sizeof(new_user)); memset(new_password,0,sizeof(new_password));
    bool uri_ok = !strncmp(s.uri,"mqtt://",7) && s.uri[7];
    for (const char *p=s.uri; uri_ok && *p; p++) if (!( (*p>='a'&&*p<='z') || (*p>='A'&&*p<='Z') || (*p>='0'&&*p<='9') || strchr(".:/_-",*p))) uri_ok=false;
    bool name_ok = s.device_name[0] && strlen(s.device_name) <= 40;
    for (const char *p=s.device_name; name_ok && *p; p++) if (!( (*p>='a'&&*p<='z') || (*p>='A'&&*p<='Z') || (*p>='0'&&*p<='9') || strchr(" _-",*p))) name_ok=false;
    bool prefix_ok = s.prefix[0] && !strchr(s.prefix,'+') && !strchr(s.prefix,'#') && s.prefix[strlen(s.prefix)-1]!='/';
    bool discovery_ok = s.discovery_prefix[0] && !strchr(s.discovery_prefix,'+') && !strchr(s.discovery_prefix,'#') && s.discovery_prefix[strlen(s.discovery_prefix)-1]!='/';
    const char *layouts[] = {"eyes","nose","eyes_nose","mouth","eyes_mouth","nose_mouth","face","ears","eyes_ears","nose_ears","eyes_nose_ears","mouth_ears","eyes_mouth_ears","nose_mouth_ears","full"};
    bool layout_ok=false;
    for (size_t i=0;i<sizeof(layouts)/sizeof(layouts[0]);i++) if (!strcmp(layout,layouts[i])) layout_ok=true;
    bool style_ok = !strcmp(style,"ocean") || !strcmp(style,"amber") || !strcmp(style,"rose") || !strcmp(style,"mono");
    if (!ok || !uri_ok || !prefix_ok || !name_ok || !discovery_ok || !layout_ok || !style_ok) {
        memset(&s,0,sizeof(s)); memset(&old,0,sizeof(old)); httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Invalid settings"); return ESP_OK;
    }
    esp_err_t e=mqtt_settings_save(&s); memset(&s,0,sizeof(s)); memset(&old,0,sizeof(old));
    if(e!=ESP_OK) { httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"Could not save settings"); return ESP_OK; }
    return httpd_resp_sendstr(r,"MQTT settings saved. Restart the device to apply.");
}
static void restart_task(void *arg) { vTaskDelay(pdMS_TO_TICKS(1500)); esp_restart(); }
static esp_err_t restart_handler(httpd_req_t *r)
{
    if (xTaskCreate(restart_task,"restart",2048,NULL,3,NULL)!=pdPASS) { httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"Restart failed"); return ESP_OK; }
    return httpd_resp_sendstr(r,"Restarting");
}
esp_err_t web_start(void)
{
    httpd_config_t config=HTTPD_DEFAULT_CONFIG(); config.stack_size=8192;
    httpd_handle_t server; esp_err_t e=httpd_start(&server,&config); if(e!=ESP_OK)return e;
    const httpd_uri_t routes[]={
        {.uri="/",.method=HTTP_GET,.handler=index_handler},
        {.uri="/status",.method=HTTP_GET,.handler=status_handler},
        {.uri="/settings",.method=HTTP_GET,.handler=settings_handler},
        {.uri="/wifi",.method=HTTP_POST,.handler=wifi_handler},
        {.uri="/mqtt",.method=HTTP_POST,.handler=mqtt_handler},
        {.uri="/restart",.method=HTTP_POST,.handler=restart_handler},
    };
    for (size_t i=0;i<sizeof(routes)/sizeof(routes[0]);i++) if((e=httpd_register_uri_handler(server,&routes[i]))!=ESP_OK)return e;
    return ESP_OK;
}
