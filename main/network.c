#include <string.h>
#include <stdio.h>
#include "network.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
static const char *TAG="network";
static EventGroupHandle_t events;
static bool configured, trying;
static void on_event(void *arg,esp_event_base_t base,int32_t id,void *data){
 if(base==WIFI_EVENT && id==WIFI_EVENT_STA_START && configured)esp_wifi_connect();
 if(base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED){xEventGroupClearBits(events,BIT0);if(configured && !trying)esp_wifi_connect();}
 if(base==IP_EVENT && id==IP_EVENT_STA_GOT_IP){ip_event_got_ip_t *ip=data;xEventGroupSetBits(events,BIT0);ESP_LOGI(TAG,"Display: http://" IPSTR "/",IP2STR(&ip->ip_info.ip));}
}
bool network_online(void){return (xEventGroupGetBits(events)&BIT0)!=0;}
esp_err_t network_connect(const char *ssid,const char *password){
 if(!ssid[0] || strlen(ssid)>31 || strlen(password)>63 || (strlen(password)>0 && strlen(password)<8))return ESP_ERR_INVALID_ARG;
 trying=true;configured=false;esp_wifi_disconnect();xEventGroupClearBits(events,BIT0);wifi_config_t c={0};strlcpy((char*)c.sta.ssid,ssid,sizeof(c.sta.ssid));strlcpy((char*)c.sta.password,password,sizeof(c.sta.password));
 esp_err_t e=esp_wifi_set_config(WIFI_IF_STA,&c);memset(&c,0,sizeof(c));if(e==ESP_OK)e=esp_wifi_connect();
 if(e==ESP_OK && !(xEventGroupWaitBits(events,BIT0,pdFALSE,pdFALSE,pdMS_TO_TICKS(18000))&BIT0))e=ESP_FAIL;
 if(e==ESP_OK){nvs_handle_t n;e=nvs_open("ai_wifi",NVS_READWRITE,&n);if(e==ESP_OK){e=nvs_set_str(n,"ssid",ssid);if(e==ESP_OK)e=nvs_set_str(n,"pass",password);if(e==ESP_OK)e=nvs_commit(n);nvs_close(n);}configured=(e==ESP_OK);}
 if(e!=ESP_OK){
  wifi_config_t old={0};nvs_handle_t n;size_t sz=sizeof(old.sta.ssid);
  if(nvs_open("ai_wifi",NVS_READONLY,&n)==ESP_OK){bool have=nvs_get_str(n,"ssid",(char*)old.sta.ssid,&sz)==ESP_OK;sz=sizeof(old.sta.password);have=have&&nvs_get_str(n,"pass",(char*)old.sta.password,&sz)==ESP_OK;nvs_close(n);if(have){esp_wifi_disconnect();esp_wifi_set_config(WIFI_IF_STA,&old);configured=true;esp_wifi_connect();}}
  memset(&old,0,sizeof(old));
 }
 trying=false;return e;
}
static void ap_manager(void *arg){
 unsigned online_seconds=0, offline_seconds=0;
 for(;;){vTaskDelay(pdMS_TO_TICKS(1000));wifi_mode_t mode;if(esp_wifi_get_mode(&mode)!=ESP_OK)continue;
  if(network_online()){offline_seconds=0;if(++online_seconds>=15 && mode==WIFI_MODE_APSTA){esp_wifi_set_mode(WIFI_MODE_STA);ESP_LOGI(TAG,"Setup AP stopped");}}
  else{online_seconds=0;if(++offline_seconds>=60 && mode==WIFI_MODE_STA){esp_wifi_set_mode(WIFI_MODE_APSTA);ESP_LOGI(TAG,"Setup AP restarted after connection loss");}}
 }
}
esp_err_t network_start(void){
 events=xEventGroupCreate();if(!events)return ESP_ERR_NO_MEM;
 ESP_ERROR_CHECK(esp_netif_init());ESP_ERROR_CHECK(esp_event_loop_create_default());esp_netif_create_default_wifi_sta();esp_netif_create_default_wifi_ap();
 wifi_init_config_t w=WIFI_INIT_CONFIG_DEFAULT();ESP_ERROR_CHECK(esp_wifi_init(&w));ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
 ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,on_event,NULL));ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,on_event,NULL));
 char pass[17]={0};nvs_handle_t n;ESP_ERROR_CHECK(nvs_open("ai_wifi",NVS_READWRITE,&n));size_t sz=sizeof(pass);
 if(nvs_get_str(n,"ap_pass",pass,&sz)!=ESP_OK){snprintf(pass,sizeof(pass),"%08lx%04lx",(unsigned long)esp_random(),(unsigned long)(esp_random()&0xffff));ESP_ERROR_CHECK(nvs_set_str(n,"ap_pass",pass));ESP_ERROR_CHECK(nvs_commit(n));}
 uint8_t mac[6];esp_read_mac(mac,ESP_MAC_WIFI_SOFTAP);wifi_config_t ap={0};snprintf((char*)ap.ap.ssid,sizeof(ap.ap.ssid),"AI-EYES-%02X%02X%02X",mac[3],mac[4],mac[5]);strlcpy((char*)ap.ap.password,pass,sizeof(ap.ap.password));ap.ap.ssid_len=strlen((char*)ap.ap.ssid);ap.ap.max_connection=4;ap.ap.authmode=WIFI_AUTH_WPA2_PSK;
 ESP_LOGI(TAG,"Setup AP %s password %s; open http://192.168.4.1/",ap.ap.ssid,pass);memset(pass,0,sizeof(pass));
 wifi_config_t sta={0};sz=sizeof(sta.sta.ssid);configured=nvs_get_str(n,"ssid",(char*)sta.sta.ssid,&sz)==ESP_OK;sz=sizeof(sta.sta.password);if(configured && nvs_get_str(n,"pass",(char*)sta.sta.password,&sz)!=ESP_OK)configured=false;nvs_close(n);
 ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP,&ap));if(configured)ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&sta));memset(&sta,0,sizeof(sta));ESP_ERROR_CHECK(esp_wifi_start());ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));if(xTaskCreate(ap_manager,"ap_manager",3072,NULL,4,NULL)!=pdPASS)return ESP_ERR_NO_MEM;return ESP_OK;
}
