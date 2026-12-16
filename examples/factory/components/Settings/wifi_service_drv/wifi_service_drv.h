#pragma once

#include "bsp/esp-bsp.h"

#ifdef __cplusplus
extern "C" {
#endif


typedef enum {
    WIFI_EVT_TYPE_CONNECTED,  
    WIFI_EVT_TYPE_CONNECT_FAIL,
} wifi_evt_cb_types_t;

typedef enum {
    WIFI_ROLE_NONE = 0,
    WIFI_ROLE_STA,
    WIFI_ROLE_AP_CFG,
} wifi_role_t;

typedef void (*wifi_evt_callback_func_t)(wifi_evt_cb_types_t wifi_cb_types);

esp_err_t wifi_mgr_init(void);
esp_err_t wifi_mgr_deinit(void);

esp_err_t wifi_mgr_start_sta(const char *ssid, const char *password);
esp_err_t wifi_mgr_start_ap(const char *ap_ssid,const char *ap_pass,uint8_t channel,uint8_t max_conn);

esp_err_t wifi_mgr_switch_sta_to_ap(const char *ap_ssid,const char *ap_pass,uint8_t channel,uint8_t max_conn);
esp_err_t wifi_mgr_switch_ap_to_sta(const char *new_ssid,const char *new_pass);

esp_err_t wifi_evt_register_callback(wifi_evt_callback_func_t callback);
esp_err_t wifi_evt_unregister_callback(wifi_evt_callback_func_t callback);

esp_err_t wifi_reconnect(void);

#ifdef __cplusplus
}
#endif
