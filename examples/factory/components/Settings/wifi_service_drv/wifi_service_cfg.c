
#include "wifi_service_cfg.h"
#include <sys/param.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_wifi.h"

#include "lwip/inet.h"

#include "esp_http_server.h"
#include "dns_server.h"
#include <stdio.h>
#include <string.h>
#include "cJSON.h"

extern const char root_start[] asm("_binary_root_html_start");
extern const char root_end[] asm("_binary_root_html_end");

typedef enum {
    WIFI_CFG_DEINIT = 0,
    WIFI_CFG_INIT,
    WIFI_CFG_RUNNING, 
} wifi_cfg_status_t;


static httpd_handle_t server = NULL;
static dns_server_handle_t dns_serve = NULL;
static wifi_cfg_callback_func_t g_callback = NULL;
static wifi_cfg_status_t wifi_cfg_status = WIFI_CFG_DEINIT;
static EventGroupHandle_t s_wifi_cfg_event = NULL;
static TaskHandle_t s_wifi_cfg_task = NULL;
static   WifiCredentials creds = {0}; 

#define WIFI_CFG_EVT_START   BIT0
#define WIFI_CFG_EVT_EXIT    BIT1
#define WIFI_CFG_EVT_GET_SSID_PASSWORD    BIT2

static const char *TAG = "wifi cfg";

static esp_err_t parse_wifi_credentials(const char *json_str, WifiCredentials *creds) 
{
    if (json_str == NULL || creds == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    // 解析JSON字符串
    cJSON *root = cJSON_Parse(json_str);
    if (root == NULL) {
        const char *error_ptr = cJSON_GetErrorPtr();
        if (error_ptr != NULL) {
            printf("JSON parse error: %s\n", error_ptr);
        }
        return ESP_FAIL;
    }

    // 获取ssid字段
    cJSON *ssid = cJSON_GetObjectItemCaseSensitive(root, "ssid");
    if (!cJSON_IsString(ssid) || (ssid->valuestring == NULL)) {
        printf("Missing or invalid 'ssid' field\n");
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    // 获取password字段
    cJSON *password = cJSON_GetObjectItemCaseSensitive(root, "password");
    if (!cJSON_IsString(password) || (password->valuestring == NULL)) {
        printf("Missing or invalid 'password' field\n");
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    // 复制解析到的值到结构体中，注意长度限制
    strncpy(creds->ssid, ssid->valuestring, sizeof(creds->ssid) - 1);
    creds->ssid[sizeof(creds->ssid) - 1] = '\0';  // 确保字符串以null结尾

    strncpy(creds->password, password->valuestring, sizeof(creds->password) - 1);
    creds->password[sizeof(creds->password) - 1] = '\0';  // 确保字符串以null结尾

    // 释放cJSON分配的内存
    cJSON_Delete(root);

    return ESP_OK;
}

static void dhcp_set_captiveportal_url(void) 
{
    // get the IP of the access point to redirect to
    esp_netif_ip_info_t ip_info;
    esp_netif_get_ip_info(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF"), &ip_info);

    char ip_addr[16];
    inet_ntoa_r(ip_info.ip.addr, ip_addr, 16);
    ESP_LOGI(TAG, "Set up softAP with IP: %s", ip_addr);

    // turn the IP into a URI
    char* captiveportal_uri = (char*) malloc(32 * sizeof(char));
    assert(captiveportal_uri && "Failed to allocate captiveportal_uri");
    strcpy(captiveportal_uri, "http://");
    strcat(captiveportal_uri, ip_addr);

    // get a handle to configure DHCP with
    esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");

    // set the DHCP option 114
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_dhcps_stop(netif));
    ESP_ERROR_CHECK(esp_netif_dhcps_option(netif, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, captiveportal_uri, strlen(captiveportal_uri)));
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_dhcps_start(netif));
}

/* An HTTP POST handler */
static esp_err_t wifi_config_post_handler(httpd_req_t *req)
{
    char buf[100];
    int ret, remaining = req->content_len;
    esp_err_t result = ESP_FAIL;
    while (remaining > 0) 
    {
        /* Read the data for the request */
        if ((ret = httpd_req_recv(req, buf,
                        MIN(remaining, sizeof(buf)))) <= 0) {
            if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
                /* Retry receiving if timeout occurred */
                continue;
            }
            return ESP_FAIL;
        }

        /* Send back the same data */
        httpd_resp_send_chunk(req, buf, ret);
        remaining -= ret;
        /* Log data received */
        ESP_LOGI(TAG, "%.*s", ret, buf);
        result = parse_wifi_credentials(buf, &creds);

    }
    // End response
    httpd_resp_send_chunk(req, NULL, 0);

    if (result == ESP_OK) {
        printf("解析成功:\n");
        printf("SSID: %s\n", creds.ssid);
        printf("Password: %s\n", creds.password);
        xEventGroupSetBits(s_wifi_cfg_event, WIFI_CFG_EVT_GET_SSID_PASSWORD);
        
    } 
    else 
    {
        printf("解析失败\n");
    }
    return ESP_OK;
}

static const httpd_uri_t wifi_config = {
    .uri       = "/wifi_config",
    .method    = HTTP_POST,
    .handler   = wifi_config_post_handler,
    .user_ctx  = NULL
};

// HTTP GET Handler
static esp_err_t root_get_handler(httpd_req_t *req)
{
    const uint32_t root_len = root_end - root_start;

    ESP_LOGI(TAG, "Serve root");
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, root_start, root_len);

    return ESP_OK;
}

static const httpd_uri_t root = {
    .uri = "/",
    .method = HTTP_GET,
    .handler = root_get_handler
};

// HTTP Error (404) Handler - Redirects all requests to the root page
esp_err_t http_404_error_handler(httpd_req_t *req, httpd_err_code_t err)
{
    // Set status
    httpd_resp_set_status(req, "302 Temporary Redirect");
    // Redirect to the "/" root directory
    httpd_resp_set_hdr(req, "Location", "/");
    // iOS requires content in the response to detect a captive portal, simply redirecting is not sufficient.
    httpd_resp_send(req, "Redirect to the captive portal", HTTPD_RESP_USE_STRLEN);

    ESP_LOGI(TAG, "Redirecting to root");
    return ESP_OK;
}

static httpd_handle_t start_webserver(void)
{

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_open_sockets = 4;
    config.lru_purge_enable = true;
    
    // Start the httpd server
    ESP_LOGI(TAG, "Starting server on port: '%d'", config.server_port);
    if (httpd_start(&server, &config) == ESP_OK) {
        // Set URI handlers
        ESP_LOGI(TAG, "Registering URI handlers");
        httpd_register_uri_handler(server, &root);
        httpd_register_uri_handler(server, &wifi_config);
        httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, http_404_error_handler);
    }
    return server;
}

static void wifi_cfg_task(void *arg)
{
    bool running = true;

    while (running) {
        EventBits_t bits = xEventGroupWaitBits(s_wifi_cfg_event,
                                               WIFI_CFG_EVT_START |
                                               WIFI_CFG_EVT_EXIT |
                                               WIFI_CFG_EVT_GET_SSID_PASSWORD,
                                               pdTRUE, pdFALSE,
                                               portMAX_DELAY);
        if ((bits & WIFI_CFG_EVT_START) && wifi_cfg_status == WIFI_CFG_INIT) {
            wifi_cfg_status = WIFI_CFG_RUNNING;

            dhcp_set_captiveportal_url();

            // Start the server for the first time
            start_webserver();

            // Start the DNS server that will redirect all queries to the softAP IP
            dns_server_config_t config = DNS_SERVER_CONFIG_SINGLE("*" /* all A queries */, "WIFI_AP_DEF" /* softAP netif ID */);
            dns_serve = start_dns_server(&config);
    
        }
        if (bits & WIFI_CFG_EVT_EXIT) {

            vTaskDelay(pdMS_TO_TICKS(1000));
            // 确保服务已停
            if (server != NULL) {
                httpd_stop(server);
                server = NULL;
            }
            if (dns_serve != NULL) {
                stop_dns_server(dns_serve);
                dns_serve = NULL;
            }
            wifi_cfg_status = WIFI_CFG_DEINIT;
            running = false;      // 退出循环
            if(g_callback != NULL)
            {
                g_callback(WIFI_CB_TYPE_HTTP_RB_DONE,NULL);
            }
            
        }
        if (bits & WIFI_CFG_EVT_GET_SSID_PASSWORD) {
            
            if(g_callback != NULL)
            {
                g_callback(WIFI_CB_TYPE_GET_READ_CON_SSID,&creds);
            }
        }

        
    }
    vEventGroupDelete(s_wifi_cfg_event);
    s_wifi_cfg_event = NULL;
    s_wifi_cfg_task = NULL;
    g_callback = NULL;
    wifi_cfg_status = WIFI_CFG_DEINIT;
    vTaskDelete(NULL);
}

esp_err_t init_wifi_cfg(void)
{
    if(wifi_cfg_status != WIFI_CFG_DEINIT)
    {
        ESP_LOGE(TAG, "can not init wifi cfg");
        return ESP_FAIL;
    }
    if (server != NULL || dns_serve!= NULL) {
        ESP_LOGE(TAG, "can not init wifi cfg");
        return ESP_FAIL;
    }

    s_wifi_cfg_event = xEventGroupCreate();
    if (s_wifi_cfg_event == NULL) {
        return ESP_FAIL;
    }
    if (xTaskCreate(wifi_cfg_task, "wifi_cfg_task", 4096, NULL, 3, &s_wifi_cfg_task) != pdPASS) {
        vEventGroupDelete(s_wifi_cfg_event);
        s_wifi_cfg_event = NULL;
        return ESP_FAIL;
    }
    wifi_cfg_status = WIFI_CFG_INIT;
    return ESP_OK; 
}

esp_err_t deinit_wifi_cfg(void)
{
    if (wifi_cfg_status == WIFI_CFG_DEINIT) {
        return ESP_OK;
    }

    if (s_wifi_cfg_event == NULL || s_wifi_cfg_task == NULL) {
        return ESP_FAIL;
    }

    // 通知任务退出并清理
    xEventGroupSetBits(s_wifi_cfg_event, WIFI_CFG_EVT_EXIT);

    return ESP_OK;
}

esp_err_t start_wifi_cfg(void)
{
    if (!s_wifi_cfg_event) return ESP_FAIL;
    if (wifi_cfg_status != WIFI_CFG_INIT) {
        return ESP_ERR_INVALID_STATE;
    }
    xEventGroupSetBits(s_wifi_cfg_event, WIFI_CFG_EVT_START);
    return ESP_OK;
}

/**
 * @brief 注册回调函数
 * 
 * @param callback 要注册的回调函数
 */
void wifi_cfg_register_callback(wifi_cfg_callback_func_t callback) 
{
    if (callback != NULL) 
        g_callback = callback;
}


/**
 * @brief 注销回调函数
 * 
 * @param callback 要注册的回调函数
 */
void wifi_cfg_unregister_callback(void) 
{
    g_callback = NULL;
}

