#pragma once

#include "bsp/esp-bsp.h"

#ifdef __cplusplus
extern "C" {
#endif


typedef enum {
    WIFI_CB_TYPE_GET_READ_CON_SSID,    // 获取到准备连接的WIFI ssid和password
    WIFI_CB_TYPE_HTTP_RB_DONE,    // 已经响应HTTP并清理HTTP资源，可以发起AP -> STA
} wifi_cb_types_t;

// 定义结构体存储解析结果
typedef struct {
    char ssid[32];       // SSID通常不超过32个字符
    char password[64];   // WiFi密码通常不超过64个字符
} WifiCredentials;

typedef void (*wifi_cfg_callback_func_t)(wifi_cb_types_t wifi_cb_types,WifiCredentials *WifiCred_data);


esp_err_t init_wifi_cfg(void);
esp_err_t start_wifi_cfg(void);
esp_err_t deinit_wifi_cfg(void);

void wifi_cfg_register_callback(wifi_cfg_callback_func_t callback) ;
void wifi_cfg_unregister_callback(void) ;



#ifdef __cplusplus
}
#endif
