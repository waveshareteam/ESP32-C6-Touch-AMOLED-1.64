#include "set_wifi_service.h"
#include <stdio.h>  // 用于snprintf
#include "wifi_service_drv/wifi_service_drv.h"
#include "wifi_service_drv/wifi_service_cfg.h"
#include "esp_log.h"
#include "esp_wifi.h"

#include "set_lv_style.h"

#define WIFI_SSID "C6_AMOLED_1_64"

// 全局对象声明
static lv_obj_t *return_screen = NULL;
static lv_obj_t *wifi_screen = NULL;

static lv_obj_t *list1 = NULL;
static lv_obj_t *wifi_cfg_con  = NULL; 

static lv_obj_t *back_btn = NULL;               // 返回按钮对象
static lv_obj_t *scan_btn  = NULL; 
static lv_obj_t * spinner  = NULL; 
static lv_obj_t *but_connect_obj  = NULL; 
static lv_obj_t *but_cfg_obj  = NULL; 
static lv_obj_t *stop_cfg_btn  = NULL; 
static WifiCredentials Cred = {0};
static EventGroupHandle_t s_wifi_ui_event = NULL;

static lv_obj_t *title_text0 = NULL;
static lv_obj_t *title_text1 = NULL;
static lv_obj_t *title_text2 = NULL;

#define WIFI_SCAN_NUM_MAX   10
#define WIFI_UI_EVT_SCAN_DONE   BIT0

static void create_wifi_cfg_qr_msg_ui(void);
static void wifi_scan_ui_task(void *arg);

static const char *TAG = "UI wifi service";

/* Keep long network names inside the list and let each row grow as needed. */
static void wifi_style_list_button(lv_obj_t *button)
{
    set_screen_styles_t *styles = get_set_screen_styles();
    lv_obj_add_style(button, &styles->list_btn, LV_PART_MAIN);
    lv_obj_set_width(button, lv_pct(100));
    lv_obj_set_height(button, LV_SIZE_CONTENT);
    lv_obj_set_style_min_height(button, 45, 0);
    lv_obj_set_style_pad_ver(button, 10, 0);
    for (uint32_t i = 0; i < lv_obj_get_child_count(button); i++) {
        lv_obj_t *child = lv_obj_get_child(button, i);
        if (lv_obj_check_type(child, &lv_label_class)) {
            lv_obj_set_width(child, 0);
            lv_obj_set_flex_grow(child, 1);
            lv_label_set_long_mode(child, LV_LABEL_LONG_WRAP);
        }
    }
}

/**
 * 
 * @brief 返回按钮点击事件回调
 * @param e 事件对象
 */
static void back_btn_click_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_CLICKED) {
        // 切换到返回屏幕
        if(return_screen) {
            lv_scr_load(return_screen);
        }
    }
}

/**
 * @brief 扫描按钮点击事件回调
 * @param e 事件对象
 */
static void scan_wifi_btn_click_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_CLICKED) {
        ESP_LOGE(TAG,"点击扫描");
            lv_obj_add_flag(scan_btn, LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(spinner, LV_OBJ_FLAG_HIDDEN);
 
        xEventGroupSetBits(s_wifi_ui_event, WIFI_UI_EVT_SCAN_DONE);
    }
}


void wifi_cfg_cb(wifi_cb_types_t wifi_cb_types,WifiCredentials *WifiCred_data)
{
    switch (wifi_cb_types)
    {
        //get ssid and password
        case WIFI_CB_TYPE_GET_READ_CON_SSID:
            if(WifiCred_data == NULL) {
                return ;
            }

            strncpy(Cred.ssid, WifiCred_data->ssid, sizeof(Cred.ssid) - 1);
            Cred.ssid[sizeof(Cred.ssid) - 1] = '\0';  // 确保字符串以'\0'结尾

            // 拷贝密码（最多63个字符+结束符）
            strncpy(Cred.password, WifiCred_data->password, sizeof(Cred.password) - 1);
            Cred.password[sizeof(Cred.password) - 1] = '\0';  // 确保字符串以'\0'结尾


            ESP_LOGI(TAG,"SSID: %s", Cred.ssid);
            ESP_LOGI(TAG,"Password: %s\n", Cred.password);

            deinit_wifi_cfg();
            break;
        case WIFI_CB_TYPE_HTTP_RB_DONE:
            wifi_mgr_switch_ap_to_sta(Cred.ssid,Cred.password);
            break;
        default:
            break;
    }
}

static void create_msgbox(wifi_evt_cb_types_t wifi_cb_types)
{
    lv_obj_t * mbox1 = lv_msgbox_create(NULL);
    lv_obj_set_width(mbox1, lv_pct(90));

    lv_msgbox_add_title(mbox1, "WIFI CONNECT");

    if(wifi_cb_types == WIFI_EVT_TYPE_CONNECTED)
    {
        lv_msgbox_add_text(mbox1, "wifi connect ok.");
    }
    else if(wifi_cb_types == WIFI_EVT_TYPE_CONNECT_FAIL)
    {
        lv_msgbox_add_text(mbox1, "wifi connect err.");
    }
    lv_msgbox_add_close_button(mbox1);

    return;
}

static void wifi_evt_cb(wifi_evt_cb_types_t wifi_cb_types)
{

    bsp_display_lock(-1);

    lv_obj_add_flag(stop_cfg_btn,LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(back_btn,LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(scan_btn,LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(list1,LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(wifi_cfg_con,LV_OBJ_FLAG_HIDDEN);

    create_msgbox(wifi_cb_types);

    switch (wifi_cb_types)
    {
        case WIFI_EVT_TYPE_CONNECTED:
            //配网成功
            if(strlen(Cred.ssid) != 0)
            {
                lv_list_set_button_text(list1,but_connect_obj ,Cred.ssid);
            }
            else
            {
                wifi_config_t sta_cfg = {0};
                esp_err_t err = esp_wifi_get_config(WIFI_IF_STA, &sta_cfg);
                lv_list_set_button_text(list1,but_connect_obj ,(char*)sta_cfg.sta.ssid);
            }
            lv_obj_set_style_bg_color(but_connect_obj,lv_color_hex(0x0000ff),0);
            break;
        case WIFI_EVT_TYPE_CONNECT_FAIL:
            //配网失败
            lv_list_set_button_text(list1, but_connect_obj, " no wifi connect !");
            lv_obj_set_style_bg_color(but_connect_obj,lv_color_hex(0x6C757D),0);
            break;
        default:
            break;
    }
    bsp_display_unlock();
}

/**
 * @brief 开始配网点击事件回调
 * @param e 事件对象
 */
static void wifi_config_event_handler(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t * obj = lv_event_get_target(e);
    if(code == LV_EVENT_CLICKED) {
        //更新UI
        lv_obj_add_flag(back_btn,LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(scan_btn,LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(list1,LV_OBJ_FLAG_HIDDEN);
        
        lv_obj_remove_flag(wifi_cfg_con,LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(stop_cfg_btn,LV_OBJ_FLAG_HIDDEN);

        wifi_mgr_switch_sta_to_ap(WIFI_SSID,"12345678",1,2);

        init_wifi_cfg();                           //初始化配网
        wifi_cfg_register_callback(wifi_cfg_cb);   //注册配网事件回调函数
        start_wifi_cfg();                          //开始配网
    }
}

/**
 * @brief 返回按钮点击事件回调
 * @param e 事件对象
 */
static void stop_cfg_btn_click_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_CLICKED) {

        lv_obj_add_flag(stop_cfg_btn,LV_OBJ_FLAG_HIDDEN);

        lv_obj_remove_flag(back_btn,LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(scan_btn,LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(list1,LV_OBJ_FLAG_HIDDEN);

        lv_obj_add_flag(wifi_cfg_con,LV_OBJ_FLAG_HIDDEN);

        deinit_wifi_cfg();
        wifi_mgr_switch_ap_to_sta(NULL,NULL);
    }
}




/**
 * @brief 初始化WiFi设置屏幕样式
 * @param parent 父容器对象
 * @param ret_scr 返回屏幕对象
 */
void init_wifi_service_screen(lv_obj_t *parent, lv_obj_t *ret_scr)
{
    s_wifi_ui_event = xEventGroupCreate();

    return_screen = ret_scr;

    set_screen_styles_t *styles = get_set_screen_styles();

    // ===================== 屏幕背景样式 =====================
    lv_obj_set_style_bg_color(parent, lv_color_hex(0x000000), LV_PART_MAIN);  
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_pad_all(parent, 0, 0);
    lv_obj_remove_flag(parent, LV_OBJ_FLAG_SCROLLABLE);

    // ===================== 创建主屏幕容器（核心：禁止滚动） =====================

    wifi_screen = lv_obj_create(parent);
    lv_obj_set_size(wifi_screen, lv_pct(100), lv_pct(100));
    lv_obj_set_style_max_height(wifi_screen, 400, 0);
    lv_obj_set_style_pad_all(wifi_screen, 12, 0);
    lv_obj_set_style_bg_color(wifi_screen, lv_color_hex(0xFAFAFA), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(wifi_screen, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(wifi_screen, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(wifi_screen, 16, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(wifi_screen, 4, LV_PART_MAIN);
    lv_obj_set_style_shadow_color(wifi_screen, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_shadow_opa(wifi_screen, LV_OPA_10, LV_PART_MAIN);
    lv_obj_set_style_shadow_offset_y(wifi_screen, 4, LV_PART_MAIN);
    lv_obj_center(wifi_screen);
    lv_obj_set_scrollbar_mode(wifi_screen, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(wifi_screen, LV_OBJ_FLAG_SCROLLABLE);

    // ===================== 创建返回按钮（绝对定位，脱离滚动） =====================
    // 1.先创建返回按钮
    back_btn = lv_button_create(wifi_screen);
    lv_obj_add_style(back_btn, &styles->back_btn, LV_PART_MAIN);
    lv_obj_add_style(back_btn, &styles->back_btn_pressed, LV_STATE_PRESSED);
    // 绝对定位到主容器左上角
    lv_obj_align(back_btn, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_add_event_cb(back_btn, back_btn_click_event_cb, LV_EVENT_CLICKED, NULL);

    // 添加返回图标（LVGL内置左箭头符号）
    lv_obj_t *back_icon = lv_label_create(back_btn);
    lv_label_set_text(back_icon, LV_SYMBOL_LEFT);
    lv_obj_center(back_icon);

    //2.创建标题
    lv_obj_t *title_label = lv_label_create(wifi_screen);
    lv_label_set_text(title_label, "WIFI");  
    lv_obj_set_style_text_color(title_label, lv_color_black(), 0);
    lv_obj_set_style_text_font(title_label, &lv_font_montserrat_18, 0);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 10);

    //3.创建扫描WIFI按钮
    scan_btn = lv_button_create(wifi_screen);
    lv_obj_add_style(scan_btn, &styles->back_btn, LV_PART_MAIN);
    lv_obj_add_style(scan_btn, &styles->back_btn_pressed, LV_STATE_PRESSED);
    // 绝对定位到主容器左上角
    lv_obj_align(scan_btn, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_add_event_cb(scan_btn, scan_wifi_btn_click_event_cb, LV_EVENT_CLICKED, NULL);

    // 添加返回图标（LVGL内置左箭头符号）
    lv_obj_t *scan_icon = lv_label_create(scan_btn);
    lv_label_set_text(scan_icon, LV_SYMBOL_REFRESH);
    lv_obj_center(scan_icon);

    // 4.创建加载器并隐藏
    spinner = lv_spinner_create(wifi_screen);
    lv_obj_set_size(spinner, 28, 28);
    lv_obj_align(spinner, LV_ALIGN_TOP_RIGHT, -6, 6);
    lv_spinner_set_anim_params(spinner, 1000, 200);
    lv_obj_add_flag(spinner,LV_OBJ_FLAG_HIDDEN);

    // ===================== 创建列表容器 =====================
    list1 = lv_list_create(wifi_screen);
    lv_obj_add_style(list1, &styles->list, LV_PART_MAIN);
    lv_obj_set_size(list1, lv_pct(100), lv_pct(84));
    lv_obj_align(list1, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_scroll_dir(list1, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list1, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_pad_top(list1, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(list1, 0, LV_PART_MAIN);

    // ===================== 添加分类和文本 =====================
    // WIFI连接标题
    title_text0 = lv_list_add_text(list1, "WIFI Connect");
    lv_obj_add_style(title_text0, &styles->list_text, LV_PART_MAIN);

    but_connect_obj = lv_list_add_button(list1, LV_SYMBOL_WIFI, "no wifi connect !");
    wifi_style_list_button(but_connect_obj);
    lv_obj_set_style_text_color(but_connect_obj, lv_color_white(), 0);
    lv_obj_set_style_bg_color(but_connect_obj,lv_color_hex(0x6C757D),0);

    // WIFI配网标题
    title_text1 = lv_list_add_text(list1, "WIFI Config");
    lv_obj_add_style(title_text1, &styles->list_text, LV_PART_MAIN);
    
    but_cfg_obj = lv_list_add_button(list1, LV_SYMBOL_REFRESH, "wifi config");
    wifi_style_list_button(but_cfg_obj);
    lv_obj_add_event_cb(but_cfg_obj, wifi_config_event_handler, LV_EVENT_CLICKED, NULL);
    
    // 扫描WIFI标题
    title_text2 = lv_list_add_text(list1, "Scan Wi-Fi networks");
    lv_obj_add_style(title_text2, &styles->list_text, LV_PART_MAIN);

    wifi_ap_record_t ap_info;
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) 
    {
        // 已连接到某个 AP
        ESP_LOGI("WIFI", "Connected to SSID: %s, RSSI: %d", ap_info.ssid, ap_info.rssi);
        lv_list_set_button_text(list1,but_connect_obj ,(char*)ap_info.ssid);
        lv_obj_set_style_bg_color(but_connect_obj,lv_color_hex(0x0000ff),0);
    } 
    else 
    {
        // 未连接
        ESP_LOGI("WIFI", "Not connected");
        lv_list_set_button_text(list1, but_connect_obj, " no wifi connect !");
        lv_obj_set_style_bg_color(but_connect_obj,lv_color_hex(0x6C757D),0);
    }

    if (xTaskCreate(wifi_scan_ui_task, "wifi_scan_ui_task", 4096, NULL, 3, NULL) != pdPASS) {
            vEventGroupDelete(s_wifi_ui_event);
            s_wifi_ui_event = NULL;
            return;
        }

    create_wifi_cfg_qr_msg_ui();
    wifi_evt_register_callback(wifi_evt_cb);
}

/**
 * @brief 销毁WiFi设置屏幕（资源释放）
 */
void deinit_wifi_settings_screen(void)
{
    if(wifi_screen) {
        lv_obj_del(wifi_screen);
        wifi_screen = NULL;
    }

    // 清空全局对象指针
    return_screen = NULL;
    list1 = NULL;
    back_btn = NULL;
}

    
//------------------ wifi AP config ------------//

static void create_wifi_cfg_qr_msg_ui(void)
{
    set_screen_styles_t *styles = get_set_screen_styles();

    wifi_cfg_con = lv_obj_create(wifi_screen);
    lv_obj_set_size(wifi_cfg_con, lv_pct(100), lv_pct(84));
    lv_obj_align(wifi_cfg_con, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_pad_all(wifi_cfg_con, 8, 0);
    lv_obj_set_style_pad_row(wifi_cfg_con, 12, 0);
    lv_obj_set_flex_flow(wifi_cfg_con, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(wifi_cfg_con, LV_FLEX_ALIGN_START,
                         LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(wifi_cfg_con, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(wifi_cfg_con, LV_SCROLLBAR_MODE_AUTO);

    LV_IMAGE_DECLARE(wifi_cfg_qr);
    lv_obj_t * img1 = lv_image_create(wifi_cfg_con);
    lv_image_set_src(img1, &wifi_cfg_qr);

    lv_obj_t * label1 = lv_label_create(wifi_cfg_con);
    lv_label_set_long_mode(label1, LV_LABEL_LONG_WRAP);     /*Break the long lines*/
    lv_label_set_text_fmt(label1, "Scan QR code or connect to:\n%s\nPassword: 12345678\nOpen in browser:\n192.168.4.1", WIFI_SSID);
    lv_obj_set_width(label1, lv_pct(100));
    lv_obj_set_style_text_font(label1, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_align(label1, LV_TEXT_ALIGN_CENTER, 0);

    stop_cfg_btn = lv_button_create(wifi_screen);
    lv_obj_add_style(stop_cfg_btn, &styles->back_btn, LV_PART_MAIN);
    lv_obj_add_style(stop_cfg_btn, &styles->back_btn_pressed, LV_STATE_PRESSED);
    // 绝对定位到主容器左上角
    lv_obj_align(stop_cfg_btn, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_add_event_cb(stop_cfg_btn, stop_cfg_btn_click_event_cb, LV_EVENT_CLICKED, NULL);

    // 添加返回图标（LVGL内置左箭头符号）
    lv_obj_t *back_icon = lv_label_create(stop_cfg_btn);
    lv_label_set_text(back_icon, LV_SYMBOL_LEFT);
    lv_obj_center(back_icon);

    lv_obj_add_flag(wifi_cfg_con,LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(stop_cfg_btn,LV_OBJ_FLAG_HIDDEN);
}

static void wifi_ui_clear_scan_items(void)
{
    uint32_t child_cnt = lv_obj_get_child_count(list1);

    // 从最后一个 child 开始往前删
    for (int i = (int)child_cnt - 1; i >= 0; i--) {
        lv_obj_t *child = lv_obj_get_child(list1, i);

        if (child == title_text0 ||
            child == title_text1 ||
            child == title_text2 ||
            child == but_cfg_obj ||
            child == but_connect_obj) {
            continue;
        }

        lv_obj_del(child);
    }
}

static wifi_ap_record_t ap_records[WIFI_SCAN_NUM_MAX];

static void wifi_scan_ui_task(void *arg)
{
    for (;;) 
    {
        EventBits_t bits = xEventGroupWaitBits(s_wifi_ui_event,
                                               WIFI_UI_EVT_SCAN_DONE,
                                               pdTRUE, pdFALSE,
                                               portMAX_DELAY);
        if (bits & WIFI_UI_EVT_SCAN_DONE) 
        {
            wifi_scan_config_t scan_cfg = {0};

            esp_err_t ret = esp_wifi_scan_start(&scan_cfg, true);

            if (ret == ESP_ERR_WIFI_STATE) 
            {
                // ★ 正在连接中，跳过本次扫描，不干预连接过程
                ESP_LOGW(TAG, "Wi-Fi 正在连接中，跳过扫描");
                bsp_display_lock(0xffff);
                lv_obj_remove_flag(scan_btn, LV_OBJ_FLAG_HIDDEN);
                lv_obj_add_flag(spinner, LV_OBJ_FLAG_HIDDEN);
                bsp_display_unlock();
                continue;
            }
            else if (ret != ESP_OK)
            {
                ESP_LOGE(TAG, "扫描失败: %s", esp_err_to_name(ret));
                bsp_display_lock(0xffff);
                lv_obj_remove_flag(scan_btn, LV_OBJ_FLAG_HIDDEN);
                lv_obj_add_flag(spinner, LV_OBJ_FLAG_HIDDEN);
                bsp_display_unlock();
                continue;
            }

            // 扫描成功，获取结果
            uint16_t ap_num = 0;
            esp_wifi_scan_get_ap_num(&ap_num);
            if (ap_num == 0) {
                bsp_display_lock(0xffff);
                wifi_ui_clear_scan_items();
                lv_obj_remove_flag(scan_btn, LV_OBJ_FLAG_HIDDEN);
                lv_obj_add_flag(spinner, LV_OBJ_FLAG_HIDDEN);
                bsp_display_unlock();
                continue;
            }

            ESP_LOGI(TAG, "扫描到 %d 个 Wi-Fi", ap_num);
            uint16_t number = WIFI_SCAN_NUM_MAX;
            ret = esp_wifi_scan_get_ap_records(&number, ap_records);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "Failed to get scan results: %s", esp_err_to_name(ret));
                bsp_display_lock(0xffff);
                lv_obj_remove_flag(scan_btn, LV_OBJ_FLAG_HIDDEN);
                lv_obj_add_flag(spinner, LV_OBJ_FLAG_HIDDEN);
                bsp_display_unlock();
                continue;
            }

            bsp_display_lock(0xffff);
            wifi_ui_clear_scan_items();

            for (int i = 0; i < number; i++)
            {
                char label[64];
                snprintf(label, sizeof(label), "%s\n%d dBm",
                         (char *)ap_records[i].ssid, ap_records[i].rssi);
                lv_obj_t *button = lv_list_add_button(list1, LV_SYMBOL_WIFI, label);
                wifi_style_list_button(button);
            }

            lv_obj_remove_flag(scan_btn, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(spinner, LV_OBJ_FLAG_HIDDEN);
            bsp_display_unlock();

            wifi_reconnect();
        }
    }
}
