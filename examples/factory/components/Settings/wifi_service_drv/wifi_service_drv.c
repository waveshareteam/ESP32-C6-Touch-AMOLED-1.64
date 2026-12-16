#include "wifi_service_drv.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "wifi_mgr";

#define WIFI_CFG_MAX_CB 8

/* 状态与角色 */
typedef enum {
    WIFI_STATE_DEINITED = 0,
    WIFI_STATE_INITED,
    WIFI_STATE_STARTED,
    WIFI_STATE_CONNECTED,
} wifi_lifecycle_state_t;



static wifi_lifecycle_state_t s_wifi_state = WIFI_STATE_DEINITED;
static wifi_role_t            s_wifi_role  = WIFI_ROLE_NONE;

static esp_netif_t *s_wifi_sta_netif = NULL;
static esp_netif_t *s_wifi_ap_netif  = NULL;

/* STA 重试计数（非阻塞重连） */
static int s_retry_num = 0;
static const int MAX_RETRY = 2;

static wifi_evt_callback_func_t s_cb_list[WIFI_CFG_MAX_CB];

/* ========== 统一事件回调：只维护状态 + 打 log，用户自己加回调 ========== */
static void wifi_event_handler(void *arg,esp_event_base_t event_base,int32_t event_id,void *event_data)
{
    if (event_base == WIFI_EVENT) 
    {
        switch (event_id) 
        {
            /* -------- STA 相关 -------- */
            case WIFI_EVENT_STA_START:
                ESP_LOGI(TAG, "WIFI_EVENT_STA_START -> esp_wifi_connect()");
                esp_wifi_connect();  
                s_wifi_state = WIFI_STATE_STARTED;
                break;

            case WIFI_EVENT_STA_DISCONNECTED:
                if (s_retry_num < MAX_RETRY) 
                {
                    s_retry_num++;
                    esp_wifi_connect();  // 再次尝试，仍然非阻塞
                } 
                else 
                {
                    s_retry_num = 0;
                    ESP_LOGE(TAG, "connect to AP fail (max retry reached)");
                    s_wifi_state = WIFI_STATE_STARTED;
                    // “失败通知”，可在这里自行加回调或事件组
                    for (int i = 0; i < WIFI_CFG_MAX_CB; ++i) {
                        if (s_cb_list[i]) {
                            s_cb_list[i](WIFI_EVT_TYPE_CONNECT_FAIL);
                        }
                    }
                }

                break;

            /* -------- AP 相关 -------- */
            case WIFI_EVENT_AP_START:
                ESP_LOGI(TAG, "WIFI_EVENT_AP_START");
                s_wifi_state = WIFI_STATE_STARTED;
                break;

            case WIFI_EVENT_AP_STACONNECTED:
                ESP_LOGI(TAG, "WIFI_EVENT_AP_STACONNECTED");
                s_wifi_state = WIFI_STATE_CONNECTED;
                // 用户如需“有 STA 接入”通知，在这里自己加
                break;

            case WIFI_EVENT_AP_STADISCONNECTED:
                ESP_LOGI(TAG, "WIFI_EVENT_AP_STADISCONNECTED");
                s_wifi_state = WIFI_STATE_STARTED;
                // 用户如需“STA 离开”通知，在这里自己加
                break;

            default:
                break;
        }
    } 
    else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) 
    {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "IP_EVENT_STA_GOT_IP, ip:" IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_num  = 0;
        s_wifi_state = WIFI_STATE_CONNECTED;

        for (int i = 0; i < WIFI_CFG_MAX_CB; ++i) 
        {
            if (s_cb_list[i]) {
                s_cb_list[i](WIFI_EVT_TYPE_CONNECTED);
            }
        }
    }
}

/* ========== 初始化 / 反初始化（一次性） ========== */
esp_err_t wifi_mgr_init(void)
{
    if (s_wifi_state != WIFI_STATE_DEINITED) {
        return ESP_OK;
    }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());  

    s_wifi_sta_netif = esp_netif_create_default_wifi_sta();
    s_wifi_ap_netif  = esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));              

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));

    s_wifi_state = WIFI_STATE_INITED;
    s_wifi_role  = WIFI_ROLE_NONE;

    ESP_LOGI(TAG, "wifi_mgr_init_nb: DEINITED -> INITED");
    return ESP_OK;
}

esp_err_t wifi_mgr_deinit(void)
{
    if (s_wifi_state == WIFI_STATE_DEINITED) {
        return ESP_OK;
    }

    esp_wifi_stop();
    esp_wifi_deinit(); 

    if (s_wifi_sta_netif) {
        esp_wifi_clear_default_wifi_driver_and_handlers(s_wifi_sta_netif);
        esp_netif_destroy(s_wifi_sta_netif);
        s_wifi_sta_netif = NULL;
    }
    if (s_wifi_ap_netif) {
        esp_wifi_clear_default_wifi_driver_and_handlers(s_wifi_ap_netif);
        esp_netif_destroy(s_wifi_ap_netif);
        s_wifi_ap_netif = NULL;
    }

    s_wifi_state = WIFI_STATE_DEINITED;
    s_wifi_role  = WIFI_ROLE_NONE;

    ESP_LOGI(TAG, "wifi_mgr_deinit_nb: INITED -> DEINITED");
    return ESP_OK;
}

/* ========== 启动 STA（非阻塞，多次自动重连） ========== */
esp_err_t wifi_mgr_start_sta(const char *ssid, const char *password)
{
    // if(ssid != NULL)
    // {
    //     ESP_LOGE(TAG,"start_sta-ssid:%s",ssid);
    //     ESP_LOGE(TAG,"start_sta-pass:%s",password);
    // }

    if (s_wifi_state == WIFI_STATE_DEINITED) {
        ESP_ERROR_CHECK(wifi_mgr_init());
    }

    s_retry_num = 0;

    wifi_config_t sta_cfg = {0};

    if (ssid == NULL || ssid[0] == '\0') 
    {
        // 从当前 STA 配置获取已保存的 SSID/密码
        esp_err_t err = esp_wifi_get_config(WIFI_IF_STA, &sta_cfg);
        if (err != ESP_OK || sta_cfg.sta.ssid[0] == '\0') {
            ESP_LOGE(TAG, "No SSID provided and no saved STA config, not connecting");
            return ESP_OK;
        }
        //ESP_LOGE(TAG,"已保存连接%s",sta_cfg.sta.ssid);
    } 
    else 
    {
        
        // 使用传入的 SSID/密码
        strncpy((char *)sta_cfg.sta.ssid, ssid, sizeof(sta_cfg.sta.ssid));
        sta_cfg.sta.ssid[sizeof(sta_cfg.sta.ssid) - 1] = '\0';

        if (password) {
            strncpy((char *)sta_cfg.sta.password, password, sizeof(sta_cfg.sta.password));
            sta_cfg.sta.password[sizeof(sta_cfg.sta.password) - 1] = '\0';
        }
        sta_cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

        //ESP_LOGE(TAG,"传入的连接%s",sta_cfg.sta.ssid);
    }

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());

    s_wifi_role = WIFI_ROLE_STA;
    ESP_LOGI(TAG, "wifi_mgr_start_sta: role=STA, state=STARTED");
    return ESP_OK;
}

/* ========== 启动 AP（非阻塞，用于配网） ========== */
esp_err_t wifi_mgr_start_ap(const char *ap_ssid,
                            const char *ap_pass,
                            uint8_t channel,
                            uint8_t max_conn)
{
    if (s_wifi_state == WIFI_STATE_DEINITED) {
        ESP_ERROR_CHECK(wifi_mgr_init());
    }

    
    wifi_config_t ap_cfg = { 0 };
    strncpy((char*)ap_cfg.ap.ssid, ap_ssid, sizeof(ap_cfg.ap.ssid) - 1);
    ap_cfg.ap.ssid[sizeof(ap_cfg.ap.ssid) - 1] = '\0';
    ap_cfg.ap.ssid_len       = strlen(ap_ssid);
    ap_cfg.ap.channel        = channel;
    ap_cfg.ap.max_connection = max_conn;

    /* 允许 ap_pass 为 NULL 或 "" 表示开放网络 */
    if (ap_pass == NULL || strlen(ap_pass) == 0) {
        ap_cfg.ap.authmode = WIFI_AUTH_OPEN;
    } else {
        ap_cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
        strncpy((char*)ap_cfg.ap.password, ap_pass, sizeof(ap_cfg.ap.password) - 1);
        ap_cfg.ap.password[sizeof(ap_cfg.ap.password) - 1] = '\0';
    }

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());

    s_wifi_role  = WIFI_ROLE_AP_CFG;
    s_wifi_state = WIFI_STATE_STARTED;

    ESP_LOGI(TAG, "wifi_mgr_start_ap: role=AP, SSID:%s, channel:%d",
             ap_ssid, channel);
    return ESP_OK;
}

/* ========== 模式切换：STA ↔ AP（非阻塞） ========== */

// STA -> AP（进入配网模式）
esp_err_t wifi_mgr_switch_sta_to_ap(const char *ap_ssid,const char *ap_pass,uint8_t channel,uint8_t max_conn)
{
    esp_wifi_disconnect();   
    return wifi_mgr_start_ap(ap_ssid, ap_pass, channel, max_conn);
}

// AP -> STA（拿到新 SSID/密码后）
esp_err_t wifi_mgr_switch_ap_to_sta(const char *new_ssid,
                                       const char *new_pass)
{
    esp_wifi_stop();         // 停掉 AP：STARTED/CONNECTED -> INITED
    return wifi_mgr_start_sta(new_ssid, new_pass);
}

esp_err_t wifi_evt_register_callback(wifi_evt_callback_func_t callback)
{
    if (!callback) return;

    for (int i = 0; i < WIFI_CFG_MAX_CB; ++i) {
        if (s_cb_list[i] == callback) {
            return ESP_FAIL;
        }
    }
    for (int i = 0; i < WIFI_CFG_MAX_CB; ++i) {
        if (s_cb_list[i] == NULL) {
            s_cb_list[i] = callback;
            return ESP_OK;
        }
    }
    return ESP_OK;
}

esp_err_t wifi_evt_unregister_callback(wifi_evt_callback_func_t callback)
{
    if (!callback) return ESP_FAIL;

    for (int i = 0; i < WIFI_CFG_MAX_CB; ++i) {
        if (s_cb_list[i] == callback) {
            s_cb_list[i] = NULL;
            return ESP_OK;
        }
    }
    return ESP_OK;
}

esp_err_t wifi_reconnect(void)
{
    if(s_wifi_state != WIFI_STATE_STARTED)
    {
        return ESP_FAIL;
    }
    s_wifi_state = WIFI_STATE_STARTED;
    s_retry_num = 0;
    esp_wifi_connect();  
    return ESP_OK;
}
