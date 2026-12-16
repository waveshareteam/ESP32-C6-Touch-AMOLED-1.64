#include "weather_ui.h"
#include "wifi_service_drv/wifi_service_drv.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_http_client.h"
#include "esp_tls.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include <stdlib.h>
#include <string.h>
#include "cJSON.h" 

typedef struct {
    char *buffer;
    int len;
} http_response_t;


typedef struct {
    bool status;        // true = "success"，其他值均为 false
    char country[32];
    char city[32];
    char lat[16];
    char lon[16];
} weather_location_t;

typedef struct {
    bool status;            // 解析成功为 true
    float temperature;      // 温度 °C
    float windspeed;        // 风速 km/h
    int winddirection;      // 风向 °
    int weathercode;        // 天气代码
    int is_day;             // 1=白天，0=夜晚
    char time[32];          // 时间字符串
} weather_current_t;

typedef struct {
    lv_obj_t *image_bg_obj;
    lv_obj_t *label_temp_obj;
    lv_obj_t *label_windspeed_obj;
    lv_obj_t *label_winddirection_obj;
    lv_obj_t *label_location;
    lv_obj_t *image_weathercode_obj;
    lv_obj_t *wind_container;
    lv_obj_t *wind_dir_icon;
    lv_obj_t *wind_speed_icon;
} weather_obj_t;

static const char *TAG = "weather_https";
static weather_location_t location = {0};
static weather_current_t current_weather;
static TaskHandle_t weather_handle = NULL;
static EventGroupHandle_t wifi_event_group = NULL;
static weather_obj_t ui_obj;
static lv_style_t style_wind_container_day;  // 白天容器样式（毛玻璃）
static lv_style_t style_wind_text_day;       // 白天文字样式
static lv_style_t style_wind_container_night;// 夜间容器样式（深色毛玻璃）
static lv_style_t style_wind_text_night;     // 夜间文字样式
static lv_style_t style_temp_text_day;    // 白天温度文字样式
static lv_style_t style_temp_text_night;  // 夜间温度文字样式

//tmp
char temp_text[20];

static esp_err_t parse_weather_location(const char *json_str, weather_location_t *out);
static esp_err_t https_get_open_meteo(const char *lat, const char *lon);
static esp_err_t parse_open_meteo(const char *json_str, weather_current_t *out);
static void switch_wind_theme(bool is_day);

#define MAX_HTTP_OUTPUT_BUFFER 2048
#define WIFI_CONNECTED_BIT BIT0
#define DEFAULT_API "https://api.open-meteo.com/v1/forecast?latitude=22.5455&longitude=114.0683&current_weather=true&timezone=Asia/Shanghai"

//日间
LV_IMG_DECLARE(weather_bg_day);
LV_IMG_DECLARE(sunny);
LV_IMG_DECLARE(cloudy);
LV_IMG_DECLARE(cloudy_day);

//夜间
LV_IMG_DECLARE(weather_bg_night);
LV_IMG_DECLARE(clear_night);
LV_IMG_DECLARE(Cloudy_night);

//
LV_IMG_DECLARE(heavy_rain);
LV_IMG_DECLARE(wind_speed);
LV_IMG_DECLARE(wind_dir);

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    http_response_t *resp = (http_response_t *)evt->user_data;

    switch (evt->event_id)
    {
        case HTTP_EVENT_ON_DATA:
            if (resp && (resp->len + evt->data_len < MAX_HTTP_OUTPUT_BUFFER))
            {
                memcpy(resp->buffer + resp->len, evt->data, evt->data_len);
                resp->len += evt->data_len;
                resp->buffer[resp->len] = '\0';
            }
            break;
        case HTTP_EVENT_ON_FINISH:
            ESP_LOGI(TAG, "HTTP request finished");
            break;
        case HTTP_EVENT_DISCONNECTED:
            ESP_LOGI(TAG, "HTTP disconnected");
            break;
        default:
            break;
    }
    return ESP_OK;
}

esp_err_t http_get_location(void)
{
    http_response_t resp = {
        .buffer = malloc(MAX_HTTP_OUTPUT_BUFFER),
        .len = 0,
    };

    if (resp.buffer == NULL)
    {
        ESP_LOGE(TAG, "Failed to allocate response buffer");
        return ESP_FAIL;
    }
    memset(resp.buffer, 0, MAX_HTTP_OUTPUT_BUFFER);

    esp_http_client_config_t config = {
        .url = "http://ip-api.com/json/?fields=status,country,city,lat,lon",
        .event_handler = http_event_handler,
        .user_data = &resp,
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL)
    {
        ESP_LOGE(TAG, "Failed to init HTTP client");
        free(resp.buffer);
        return ESP_FAIL;
    }

    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK)
    {
        int status_code = esp_http_client_get_status_code(client);
        ESP_LOGI(TAG, "HTTP status: %d", status_code);

        parse_weather_location(resp.buffer, &location);
        // ===== JSON 解析结束 =====
    }
    else
    {
        ESP_LOGE(TAG, "HTTP request failed: %s", esp_err_to_name(err));
    }

    esp_http_client_cleanup(client);
    free(resp.buffer);
    resp.buffer = NULL;

    return err;
}

static esp_err_t https_get_open_meteo(const char *lat, const char *lon)
{
    char url[256];
    snprintf(url, sizeof(url),
        "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s&current_weather=true&timezone=Asia/Shanghai",
        lat, lon);

    http_response_t resp = {
        .buffer = malloc(MAX_HTTP_OUTPUT_BUFFER),
        .len = 0,
    };
    if (resp.buffer == NULL)
    {
        ESP_LOGE(TAG, "Failed to allocate response buffer");
        return ESP_FAIL;
    }
    memset(resp.buffer, 0, MAX_HTTP_OUTPUT_BUFFER);

    esp_http_client_config_t config = {
        .url = url,
        .event_handler = http_event_handler,
        .user_data = &resp,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL)
    {
        ESP_LOGE(TAG, "Failed to init HTTP client");
        free(resp.buffer);
        return ESP_FAIL;
    }

    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK)
    {
        ESP_LOGI(TAG, "Open-Meteo HTTP status: %d", esp_http_client_get_status_code(client));
        //ESP_LOGI(TAG, "Raw JSON: %s", resp.buffer);  // 先打印原始 JSON
        parse_open_meteo(resp.buffer, &current_weather);
    }
    else
    {
        ESP_LOGE(TAG, "Open-Meteo request failed: %s", esp_err_to_name(err));
    }

    esp_http_client_cleanup(client);
    free(resp.buffer);
    resp.buffer = NULL;
    return err;
}

static void wifi_evt_cb(wifi_evt_cb_types_t wifi_cb_types)
{
    switch (wifi_cb_types)
    {
        case WIFI_EVT_TYPE_CONNECTED:
            // 联网时设置标志位
            xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_BIT);
            break;
        case WIFI_EVT_TYPE_CONNECT_FAIL:
        // case WIFI_EVT_TYPE_DISCONNECTED: // 根据实际枚举值添加
            // 断网时清除标志位
            xEventGroupClearBits(wifi_event_group, WIFI_CONNECTED_BIT);
            break;
        default:
            break;
    }
}

void weather_task(void *args)
{
    bool location_valid = false;

    while (1)
    {
        xEventGroupWaitBits(wifi_event_group, WIFI_CONNECTED_BIT,
                            pdFALSE, pdTRUE, portMAX_DELAY);



        if (!location_valid)
        {
            esp_err_t err = http_get_location();
            if (err == ESP_OK && location.status)
            {
                location_valid = true;
                ESP_LOGI(TAG, "City: %s, Lat: %s, Lon: %s",location.city, location.lat, location.lon);
                bsp_display_lock(-1);
                lv_label_set_text_fmt(ui_obj.label_location, "%s",location.city);
                bsp_display_unlock();
                vTaskDelay(pdMS_TO_TICKS(500));  // 给系统时间回收内存
            }
        }

        if (location_valid && location.status)
        {
            https_get_open_meteo(location.lat, location.lon);  // 用经纬度获取天气
            if (current_weather.status)
            {
                ESP_LOGI(TAG, "Time:         %s", current_weather.time);
                ESP_LOGI(TAG, "Temperature:  %.1f °C", current_weather.temperature);
                ESP_LOGI(TAG, "Windspeed:    %.1f km/h", current_weather.windspeed);
                ESP_LOGI(TAG, "Winddirection:%d °", current_weather.winddirection);
                ESP_LOGI(TAG, "Weathercode:  %d", current_weather.weathercode);
                ESP_LOGI(TAG, "Is day:       %d", current_weather.is_day);

                // TODO: 更新 LVGL UI
                bsp_display_lock(-1);

                switch_wind_theme(current_weather.is_day);
                
                {
                    memset(temp_text,0,sizeof(temp_text));
                    snprintf(temp_text, sizeof(temp_text), "%.1f", current_weather.temperature);
                    lv_label_set_text_fmt(ui_obj.label_temp_obj, "%s °C",temp_text);

                    memset(temp_text,0,sizeof(temp_text));
                    snprintf(temp_text, sizeof(temp_text), "%.1f", current_weather.windspeed);
                    lv_label_set_text_fmt(ui_obj.label_windspeed_obj, "%s km/h",temp_text);

                    lv_label_set_text_fmt(ui_obj.label_winddirection_obj, "%d °",current_weather.winddirection);
                }
                

                bsp_display_unlock();
            }
            else
            {
                ESP_LOGW(TAG, "Open-Meteo parse failed");
            }
            
        }
        else
        {
            location_valid = false;
            ESP_LOGW(TAG, "Location fetch failed, skipping weather request");
        }
        




        vTaskDelay(pdMS_TO_TICKS(5000)); 
    }
}

void weather_drv_init(void)
{
    location.status = 0;
    // 创建 Event Group
    wifi_event_group = xEventGroupCreate();

    // 注册 WiFi 回调
    wifi_evt_register_callback(wifi_evt_cb);

    // 创建天气任务
    if (weather_handle == NULL)
    {
        xTaskCreate(weather_task, "weather_task", 1024 * 4, NULL, 4, &weather_handle);
    }

    vTaskSuspend(weather_handle);
}

// 3. 初始化白天/夜间静态样式（仅调用一次）
static void init_wind_styles(void)
{
    /********************* 白天主题样式 *********************/
    // 白天容器样式（浅白半透毛玻璃 + 圆角 + 轻微阴影）
    lv_style_init(&style_wind_container_day);
    lv_style_set_size(&style_wind_container_day, 260, 120); // 固定尺寸260*120
    lv_style_set_radius(&style_wind_container_day, 20);    // 圆角20px
    lv_style_set_bg_color(&style_wind_container_day, lv_color_hex(0xFFFFFF)); // 白背景
    lv_style_set_bg_opa(&style_wind_container_day, 25);     // 透明度25（浅透）
    lv_style_set_shadow_color(&style_wind_container_day, lv_color_hex(0x000000)); // 黑阴影
    lv_style_set_shadow_opa(&style_wind_container_day, 25); // 阴影透明度
    lv_style_set_shadow_width(&style_wind_container_day, 8); // 阴影宽度
    lv_style_set_shadow_offset_x(&style_wind_container_day, 0);
    lv_style_set_shadow_offset_y(&style_wind_container_day, 2);
    lv_style_set_border_color(&style_wind_container_day, lv_color_hex(0xFFFFFF)); // 白边框
    lv_style_set_border_opa(&style_wind_container_day, 40);   // 边框透明度
    lv_style_set_border_width(&style_wind_container_day, 1);  // 边框宽度

    // 白天文字样式（白色 + 字体18）
    lv_style_init(&style_wind_text_day);
    lv_style_set_text_font(&style_wind_text_day, &lv_font_montserrat_22);
    lv_style_set_text_color(&style_wind_text_day, lv_color_white()); // 白色文字

    /********************* 夜间主题样式 *********************/
    // 夜间容器样式（深灰半透毛玻璃 + 圆角 + 浅阴影）
    lv_style_init(&style_wind_container_night);
    lv_style_set_size(&style_wind_container_night, 260, 120); // 尺寸不变
    lv_style_set_radius(&style_wind_container_night, 20);    // 圆角不变
    lv_style_set_bg_color(&style_wind_container_night, lv_color_hex(0x1A1A1A)); // 深灰背景
    lv_style_set_bg_opa(&style_wind_container_night, 45);     // 透明度更高（40）
    lv_style_set_shadow_color(&style_wind_container_night, lv_color_hex(0xFFFFFF)); // 白阴影
    lv_style_set_shadow_opa(&style_wind_container_night, 10); // 阴影更淡
    lv_style_set_shadow_width(&style_wind_container_night, 6);
    lv_style_set_shadow_offset_x(&style_wind_container_night, 0);
    lv_style_set_shadow_offset_y(&style_wind_container_night, 1);
    lv_style_set_border_color(&style_wind_container_night, lv_color_hex(0x333333)); // 灰边框
    lv_style_set_border_opa(&style_wind_container_night, 50);
    lv_style_set_border_width(&style_wind_container_night, 1);
    
    // 夜间文字样式（浅灰色/白色 + 字体18）
    lv_style_init(&style_wind_text_night);
    lv_style_set_text_font(&style_wind_text_night, &lv_font_montserrat_22);
    lv_style_set_text_color(&style_wind_text_night, lv_color_hex(0xF0F0F0)); // 浅白文字（更柔和）

    // 白天温度文字样式（白色 + 36号字体 + 轻微文字阴影）
    lv_style_init(&style_temp_text_day);
    lv_style_set_text_font(&style_temp_text_day, &lv_font_montserrat_36); // 36号字体
    lv_style_set_text_color(&style_temp_text_day, lv_color_white());       // 纯白色文字
    lv_style_set_drop_shadow_color(&style_temp_text_day, lv_color_hex(0x000000)); // 黑色阴影
    lv_style_set_drop_shadow_opa(&style_temp_text_day, 20);               // 阴影透明度
    lv_style_set_drop_shadow_offset_x(&style_temp_text_day, 1);
    lv_style_set_drop_shadow_offset_y(&style_temp_text_day, 1);

    // 夜间温度文字样式（浅白 + 36号字体 + 淡阴影）
    lv_style_init(&style_temp_text_night);
    lv_style_set_text_font(&style_temp_text_night, &lv_font_montserrat_36); // 字体不变
    lv_style_set_text_color(&style_temp_text_night, lv_color_hex(0xF5F5F5)); // 浅白（不刺眼）
    lv_style_set_drop_shadow_color(&style_temp_text_night, lv_color_hex(0x333333)); // 深灰阴影
    lv_style_set_drop_shadow_opa(&style_temp_text_night, 15);               // 阴影更淡
    lv_style_set_drop_shadow_offset_x(&style_temp_text_night, 1);
    lv_style_set_drop_shadow_offset_y(&style_temp_text_night, 1);
}



void lv_weather_ui_init(void)
{
    ui_obj.image_bg_obj = lv_image_create(lv_scr_act());
    lv_image_set_src(ui_obj.image_bg_obj, &weather_bg_day);
    lv_obj_center(ui_obj.image_bg_obj);

    ui_obj.image_weathercode_obj = lv_image_create(ui_obj.image_bg_obj);
    lv_image_set_src(ui_obj.image_weathercode_obj, &cloudy);
    lv_obj_align(ui_obj.image_weathercode_obj, LV_ALIGN_CENTER, 0, -70);

    init_wind_styles();

    ui_obj.label_temp_obj = lv_label_create(ui_obj.image_bg_obj);
    lv_obj_add_style(ui_obj.label_temp_obj, &style_temp_text_day, LV_PART_MAIN); // 绑定白天样式
    lv_obj_align(ui_obj.label_temp_obj, LV_ALIGN_CENTER, 0, 20);
    lv_label_set_text(ui_obj.label_temp_obj, " ");

    ui_obj.label_location = lv_label_create(ui_obj.image_bg_obj);
    lv_obj_align(ui_obj.label_location, LV_ALIGN_TOP_RIGHT, -20, 40);
    lv_label_set_text(ui_obj.label_location, " ");
    lv_obj_set_style_text_color(ui_obj.label_location, lv_color_white(), LV_PART_MAIN);
    if(location.status)
    {
        lv_label_set_text_fmt(ui_obj.label_location, "%s",location.city); 
    }
    

    // 2. 创建容器，绑定白天容器样式
    ui_obj.wind_container = lv_obj_create(ui_obj.image_bg_obj);
    lv_obj_add_style(ui_obj.wind_container, &style_wind_container_day, LV_PART_MAIN);
    lv_obj_align(ui_obj.wind_container, LV_ALIGN_BOTTOM_MID, 0, 0); // 容器对齐（可按需调整）

    // 3. 创建风向标签，绑定白天文字样式
    ui_obj.wind_dir_icon = lv_image_create(ui_obj.wind_container);
    lv_image_set_src(ui_obj.wind_dir_icon, &wind_dir);
    lv_obj_align(ui_obj.wind_dir_icon, LV_ALIGN_TOP_LEFT, 15, 0);
    ui_obj.label_winddirection_obj = lv_label_create(ui_obj.wind_container);
    lv_obj_add_style(ui_obj.label_winddirection_obj, &style_wind_text_day, LV_PART_MAIN);
    lv_obj_align(ui_obj.label_winddirection_obj, LV_ALIGN_BOTTOM_LEFT, 15, -5);
    lv_label_set_text(ui_obj.label_winddirection_obj, " ");

    // 4. 创建风速标签，绑定白天文字样式
    ui_obj.wind_speed_icon = lv_image_create(ui_obj.wind_container);
    lv_image_set_src(ui_obj.wind_speed_icon, &wind_speed);
    lv_obj_align(ui_obj.wind_speed_icon, LV_ALIGN_TOP_RIGHT, -40, 0);
    ui_obj.label_windspeed_obj = lv_label_create(ui_obj.wind_container);
    lv_obj_add_style(ui_obj.label_windspeed_obj, &style_wind_text_day, LV_PART_MAIN);
    lv_obj_align(ui_obj.label_windspeed_obj, LV_ALIGN_BOTTOM_RIGHT, -15, -5);
    lv_label_set_text(ui_obj.label_windspeed_obj, " ");

    vTaskResume(weather_handle);
}

void lv_weather_ui_pause(void)
{
    vTaskSuspend(weather_handle);
}

void lv_weather_ui_resume(void)
{
    vTaskResume(weather_handle);
}

void lv_weather_ui_deinit(void)
{
    vTaskSuspend(weather_handle);
}





// 解析函数
// 经纬度解析函数
static esp_err_t parse_weather_location(const char *json_str, weather_location_t *out)
{
    if (json_str == NULL || out == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    memset(out, 0, sizeof(weather_location_t));

    cJSON *root = cJSON_Parse(json_str);
    if (root == NULL)
    {
        const char *error_ptr = cJSON_GetErrorPtr();
        if (error_ptr != NULL)
        {
            ESP_LOGE(TAG, "JSON parse error before: %s", error_ptr);
        }
        return ESP_FAIL;
    }

    // status 字段：只有 "success" 才为 true
    cJSON *status = cJSON_GetObjectItemCaseSensitive(root, "status");
    if (cJSON_IsString(status) && status->valuestring != NULL)
    {
        out->status = (strcmp(status->valuestring, "success") == 0);
    }

    cJSON *country = cJSON_GetObjectItemCaseSensitive(root, "country");
    if (cJSON_IsString(country) && country->valuestring != NULL)
    {
        strncpy(out->country, country->valuestring, sizeof(out->country) - 1);
    }

    cJSON *city = cJSON_GetObjectItemCaseSensitive(root, "city");
    if (cJSON_IsString(city) && city->valuestring != NULL)
    {
        strncpy(out->city, city->valuestring, sizeof(out->city) - 1);
    }

    cJSON *lat = cJSON_GetObjectItemCaseSensitive(root, "lat");
    if (cJSON_IsNumber(lat))
    {
        snprintf(out->lat, sizeof(out->lat), "%.4f", lat->valuedouble);
    }

    cJSON *lon = cJSON_GetObjectItemCaseSensitive(root, "lon");
    if (cJSON_IsNumber(lon))
    {
        snprintf(out->lon, sizeof(out->lon), "%.4f", lon->valuedouble);
    }

    cJSON_Delete(root);  // 必须释放
    return ESP_OK;
}

static esp_err_t parse_open_meteo(const char *json_str, weather_current_t *out)
{
    if (json_str == NULL || out == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    memset(out, 0, sizeof(weather_current_t));
    out->status = false;  // 默认失败

    cJSON *root = cJSON_Parse(json_str);
    if (root == NULL)
    {
        const char *error_ptr = cJSON_GetErrorPtr();
        if (error_ptr != NULL)
        {
            ESP_LOGE(TAG, "JSON parse error before: %s", error_ptr);
        }
        return ESP_FAIL;
    }

    cJSON *cw = cJSON_GetObjectItemCaseSensitive(root, "current_weather");
    if (cw == NULL)
    {
        ESP_LOGE(TAG, "current_weather field not found");
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    cJSON *time = cJSON_GetObjectItemCaseSensitive(cw, "time");
    if (cJSON_IsString(time) && time->valuestring != NULL)
    {
        strncpy(out->time, time->valuestring, sizeof(out->time) - 1);
    }

    cJSON *temperature = cJSON_GetObjectItemCaseSensitive(cw, "temperature");
    if (cJSON_IsNumber(temperature))
    {
        out->temperature = (float)temperature->valuedouble;
    }

    cJSON *windspeed = cJSON_GetObjectItemCaseSensitive(cw, "windspeed");
    if (cJSON_IsNumber(windspeed))
    {
        out->windspeed = (float)windspeed->valuedouble;
    }

    cJSON *winddirection = cJSON_GetObjectItemCaseSensitive(cw, "winddirection");
    if (cJSON_IsNumber(winddirection))
    {
        out->winddirection = winddirection->valueint;
    }

    cJSON *is_day = cJSON_GetObjectItemCaseSensitive(cw, "is_day");
    if (cJSON_IsNumber(is_day))
    {
        out->is_day = is_day->valueint;
    }

    cJSON *weathercode = cJSON_GetObjectItemCaseSensitive(cw, "weathercode");
    if (cJSON_IsNumber(weathercode))
    {
        out->weathercode = weathercode->valueint;
    }

    // 所有字段解析完成，标记成功
    out->status = true;

    cJSON_Delete(root);  // 必须释放
    return ESP_OK;
}


static void switch_wind_theme(bool is_day)
{
    // 1. 原有：切换风速容器样式（保留）
    lv_obj_remove_style(ui_obj.wind_container, &style_wind_container_day, LV_PART_MAIN);
    lv_obj_remove_style(ui_obj.wind_container, &style_wind_container_night, LV_PART_MAIN);
    if (is_day) {
        lv_obj_add_style(ui_obj.wind_container, &style_wind_container_day, LV_PART_MAIN);
    } else {
        lv_obj_add_style(ui_obj.wind_container, &style_wind_container_night, LV_PART_MAIN);
    }

    // 2. 原有：切换风速/风向文字样式（保留）
    // 风向标签
    lv_obj_remove_style(ui_obj.label_winddirection_obj, &style_wind_text_day, LV_PART_MAIN);
    lv_obj_remove_style(ui_obj.label_winddirection_obj, &style_wind_text_night, LV_PART_MAIN);
    // 风速标签
    lv_obj_remove_style(ui_obj.label_windspeed_obj, &style_wind_text_day, LV_PART_MAIN);
    lv_obj_remove_style(ui_obj.label_windspeed_obj, &style_wind_text_night, LV_PART_MAIN);
    if (is_day) {
        lv_obj_add_style(ui_obj.label_winddirection_obj, &style_wind_text_day, LV_PART_MAIN);
        lv_obj_add_style(ui_obj.label_windspeed_obj, &style_wind_text_day, LV_PART_MAIN);
    } else {
        lv_obj_add_style(ui_obj.label_winddirection_obj, &style_wind_text_night, LV_PART_MAIN);
        lv_obj_add_style(ui_obj.label_windspeed_obj, &style_wind_text_night, LV_PART_MAIN);
    }

    // 3. 新增：切换温度标签样式
    lv_obj_remove_style(ui_obj.label_temp_obj, &style_temp_text_day, LV_PART_MAIN);
    lv_obj_remove_style(ui_obj.label_temp_obj, &style_temp_text_night, LV_PART_MAIN);
    if (is_day) {
        lv_obj_add_style(ui_obj.label_temp_obj, &style_temp_text_day, LV_PART_MAIN);
    } else {
        lv_obj_add_style(ui_obj.label_temp_obj, &style_temp_text_night, LV_PART_MAIN);
    }


    if (is_day) {
        lv_obj_set_style_text_color(ui_obj.label_location, lv_color_white(), LV_PART_MAIN);
    } else {
        lv_obj_set_style_text_color(ui_obj.label_location, lv_color_black(), LV_PART_MAIN);
    }
}