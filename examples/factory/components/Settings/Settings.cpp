/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "Settings.hpp"
#include "lvgl.h"
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "BS:Settings"
#include "esp_lib_utils.h"

#include "ui/set_lv_style.h"
#include "ui/set_about.h"
#include "ui/set_wifi_service.h"


#define APP_NAME "Settings"

static lv_obj_t *list1;
static lv_obj_t *main_settings_screen;    // 主设置页面
static lv_obj_t *wifi_settings_screen;    // WiFi设置页面
static lv_obj_t *about_settings_screen;   // about页面
static lv_obj_t *bat_adc_obj;   //电池电压

// 声明所有需要的图像
LV_IMG_DECLARE(WIFI);
LV_IMG_DECLARE(sound);
LV_IMG_DECLARE(info);
LV_IMG_DECLARE(BLE);
LV_IMG_DECLARE(backlights);
LV_IMG_DECLARE(arrow);
LV_IMG_DECLARE(battery);
LV_IMG_DECLARE(img_app_settings);


namespace esp_brookesia::apps
{

    Settings *Settings::_instance = nullptr;

    Settings *Settings::requestInstance(bool use_status_bar, bool use_navigation_bar)
    {
        if (_instance == nullptr)
        {
            _instance = new Settings(use_status_bar, use_navigation_bar);
        }
        return _instance;
    }

    Settings::Settings(bool use_status_bar, bool use_navigation_bar) : App(APP_NAME, &img_app_settings, true, use_status_bar, use_navigation_bar)
    {

    }

    Settings::~Settings()
    {
    }




// WiFi按钮回调
static void wifi_btn_click_cb(lv_event_t *e)
{
    lv_screen_load(wifi_settings_screen); 
}

// about按钮回调
static void about_btn_click_cb(lv_event_t *e)
{
    lv_screen_load(about_settings_screen); 
}



/**
 * 带箭头的按钮创建函数（扩展版）
 * @param icon      按钮左侧图标
 * @param text      按钮文本
 * @param cb        按钮点击专属回调函数（NULL则无回调）
 * @param user_data 传递给回调的用户数据（比如目标屏幕对象）
 */
static void add_button_with_arrow(const void *icon, const char *text, lv_event_cb_t cb, void *user_data)
{

    set_screen_styles_t *styles = get_set_screen_styles();

    lv_obj_t *btn = lv_list_add_button(list1, icon, text);
    // 绑定默认样式、按下样式、悬浮样式
    lv_obj_add_style(btn, &styles->list_btn, 0);
    lv_obj_add_style(btn, &styles->list_btn_pressed, LV_STATE_PRESSED);
    lv_obj_add_style(btn, &styles->list_btn_hover, LV_STATE_HOVERED);
    
    // 绑定专属回调（核心：不再用全局event_handler_cb）
    if (cb != NULL) {
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user_data);
    }

    // 创建右侧箭头图标（保留原有样式优化）
    lv_obj_t *arrow_img = lv_img_create(btn);
    lv_img_set_src(arrow_img, &arrow);
    lv_obj_set_style_img_recolor(arrow_img, lv_color_hex(0x0D6EFD), 0);
    lv_obj_set_style_img_recolor_opa(arrow_img, LV_OPA_COVER, 0);
    lv_obj_align(arrow_img, LV_ALIGN_RIGHT_MID, -12, 0);
    lv_obj_set_size(arrow_img, 16, 16);
}

// 定义用户回调函数类型（仅接收滑动条值，返回void）
typedef void (*slider_value_cb_t)(uint32_t value);

/**
 * 滑动条数值变化通用回调（内部函数）
 * 执行逻辑：1. 更新滑块数值显示 → 2. 执行用户回调（传入当前值）
 */
static void slider_value_change_cb(lv_event_t *e)
{
    // 1. 获取滑动条对象和当前值（1-100）
    lv_obj_t *slider = (lv_obj_t *)lv_event_get_target(e);
    uint32_t cur_val = lv_slider_get_value(slider);

    // 2. 实时更新滑块中间的数值标签
    lv_obj_t *label = lv_obj_get_child(slider, 0);
    lv_label_set_text_fmt(label, "%ld", cur_val);
    lv_obj_center(label); // 确保数值始终居中

    // 3. 执行用户回调（如果不为NULL）
    slider_value_cb_t user_cb = (slider_value_cb_t)lv_obj_get_user_data(slider);
    if (user_cb != NULL)
    {
        user_cb(cur_val); // 直接传入滑动条值，调用用户回调
    }
}

/**
 * 带滑动条的按钮创建函数（纯滑动条交互）
 * @param icon          按钮左侧图标
 * @param text          按钮文本
 * @param user_cb       用户回调函数（参数：滑动条值(1-100)，返回void；NULL则无回调）
 */
static void add_button_with_slider(const void *icon, const char *text, slider_value_cb_t user_cb)
{
    set_screen_styles_t *styles = get_set_screen_styles();

    // 1. 创建列表按钮（保留基础样式，禁用点击）
    lv_obj_t *btn = lv_list_add_button(list1, icon, text);
    lv_obj_add_style(btn, &styles->list_btn, 0);
    lv_obj_add_style(btn, &styles->list_btn_pressed, LV_STATE_PRESSED);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE); // 禁用按钮点击

    // 2. 创建滑动条容器（适配按钮布局）
    lv_obj_t *slider_cont = lv_obj_create(btn);
    lv_obj_set_size(slider_cont, 100, 30);
    lv_obj_align(slider_cont, LV_ALIGN_RIGHT_MID, -20, 0);
    lv_obj_set_style_bg_opa(slider_cont, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(slider_cont, 0, 0);
    lv_obj_set_style_pad_all(slider_cont, 0, 0);

    // 3. 创建滑动条（范围1-100）
    lv_obj_t *slider = lv_slider_create(slider_cont);
    lv_obj_set_size(slider, 100, 25);
    lv_obj_align(slider, LV_ALIGN_CENTER, 0, 0);
    lv_slider_set_range(slider, 1, 100);       // 强制范围1-100
    lv_slider_set_value(slider, 100, LV_ANIM_OFF); // 默认值50

    // 滑动条样式优化（可替换为项目主题色）
    // lv_obj_set_style_bg_color(slider, lv_color_hex(0xE9EEF5), LV_PART_MAIN);        // 滑道背景
    // lv_obj_set_style_bg_color(slider, lv_color_hex(0xFF8C00), LV_PART_INDICATOR);   // 已滑动区域（橙色）
    // lv_obj_set_style_bg_color(slider, lv_color_hex(0xFF8C00), LV_PART_KNOB);        // 滑块（橙色）
    lv_obj_set_style_radius(slider, 10, LV_PART_MAIN);                              // 滑道圆角
    lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_KNOB);                // 滑块圆形
    lv_obj_set_style_shadow_width(slider, 2, LV_PART_KNOB);
    lv_obj_set_style_shadow_color(slider, lv_color_hex(0xCC8800), LV_PART_KNOB);
    lv_obj_set_style_shadow_opa(slider, LV_OPA_30, LV_PART_KNOB);

    // 4. 创建滑动条数值标签（显示在滑块中间）
    lv_obj_t *slider_label = lv_label_create(slider);
    lv_label_set_text_fmt(slider_label, "%ld", lv_slider_get_value(slider));
    lv_obj_set_style_text_color(slider_label, lv_color_black(), 0); 
    lv_obj_set_style_text_font(slider_label, &lv_font_montserrat_18, 0);
    lv_obj_center(slider_label);

    // 5. 保存用户回调到滑动条对象，绑定通用回调
    lv_obj_set_user_data(slider, (void*)user_cb);
    lv_obj_add_event_cb(slider, slider_value_change_cb, LV_EVENT_VALUE_CHANGED, NULL);
}

/**
 * 带右侧字符标签的按钮创建函数
 * @param icon          按钮左侧图标
 * @param text          按钮文本
 * @return              返回右侧的字符标签对象（便于后续修改字符内容）
 */
static lv_obj_t *add_button_with_label(const void *icon, const char *text)
{
    set_screen_styles_t *styles = get_set_screen_styles();
    
    // 1. 创建列表按钮（保留基础样式，启用点击）
    lv_obj_t *btn = lv_list_add_button(list1, icon, text);
    lv_obj_add_style(btn, &styles->list_btn, 0);
    lv_obj_add_style(btn, &styles->list_btn_pressed, LV_STATE_PRESSED);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE); 

    // // 2. 创建字符标签容器（适配原滑动条容器的布局位置）
    // lv_obj_t *label_cont = lv_obj_create(btn);
    // lv_obj_set_size(label_cont, 100, 30);          // 复用原滑动条容器尺寸，保证布局一致
    // lv_obj_align(label_cont, LV_ALIGN_RIGHT_MID, -20, 10); // 原滑动条的对齐位置
    // lv_obj_set_style_bg_opa(label_cont, LV_OPA_TRANSP, 0);
    // lv_obj_set_style_border_width(label_cont, 0, 0);
    // lv_obj_set_style_pad_all(label_cont, 0, 0);

    // 3. 创建右侧字符标签（核心：单个字符显示，默认显示"-"，可后续修改）
    lv_obj_t *char_label = lv_label_create(btn);
    lv_label_set_text(char_label, " ");  
    lv_obj_set_style_text_color(char_label, lv_color_black(), 0);
    lv_obj_set_style_text_font(char_label, &lv_font_montserrat_18, 0);
    lv_obj_align(char_label, LV_ALIGN_RIGHT_MID, -10, 0);

    // 4. 返回右侧的字符标签对象（核心需求）
    return char_label;
}




/**
 * 亮度滑动条数值变化回调
 * @param e 事件对象（lv_event_get_param(e)可获取当前值，lv_event_get_user_data(e)可获取用户数据）
 */
static void brightness_cb(uint32_t value)
{
    ESP_LOGI("SLIDER", "亮度值更新为：%d", value);
    bsp_display_brightness_set(value); // 示例：设置屏幕亮度
}



static void timer_cb(lv_timer_t * t)
{
    float adc_valua = bat_adc_read();
    char buf[100]; 
    snprintf(buf, sizeof(buf), "%.3f V\r\n", adc_valua);
    lv_label_set_text_fmt(bat_adc_obj, "%s V",buf); 
}

/* 主设置界面 - 浅色风格版 */
static void init_main_settings_screen(lv_obj_t *main_screen)
{
    set_screen_styles_t *styles = get_set_screen_styles();

    // 清空当前屏幕
    lv_obj_clean(main_screen);

    // ===================== 屏幕背景（全局浅色） =====================
    lv_obj_set_style_bg_color(main_screen, lv_color_hex(0x0), LV_PART_MAIN);  // 全局浅灰
    lv_obj_set_style_bg_opa(main_screen, LV_OPA_COVER, LV_PART_MAIN);

    // ===================== 创建列表容器 =====================
    list1 = lv_list_create(main_screen);
    lv_obj_add_style(list1, &styles->list, 0);
    lv_obj_set_size(list1, 280, 400);  // 适度放大容器更美观
    lv_obj_align(list1,LV_ALIGN_BOTTOM_MID,0,0);
    lv_obj_set_scrollbar_mode(list1, LV_SCROLLBAR_MODE_OFF);
    // 列表内边距优化
    lv_obj_set_style_pad_top(list1, 8, 0);
    lv_obj_set_style_pad_bottom(list1, 8, 0);

    // ===================== 添加分类和按钮 =====================
    // Wireless分类
    lv_obj_t *text_obj = lv_list_add_text(list1, "Wireless");
    lv_obj_add_style(text_obj, &styles->list_text, 0);
    add_button_with_arrow(&WIFI, "WLAN",wifi_btn_click_cb,NULL);
    // add_button_with_arrow(&BLE, "Bluetooth");  // 蓝牙按钮（按需启用）
    
    // Media分类
    text_obj = lv_list_add_text(list1, "Media");
    lv_obj_add_style(text_obj, &styles->list_text, 0);
    add_button_with_slider(&backlights, "Display",brightness_cb);

    // More分类
    text_obj = lv_list_add_text(list1, "More");
    lv_obj_add_style(text_obj, &styles->list_text, 0);

    bat_adc_obj = add_button_with_label(&battery, "Battery");
    lv_label_set_text(bat_adc_obj, " "); 

    lv_obj_t * label_cap =  add_button_with_label(&battery, "TF card capacity");
    sdmmc_card_t *sdcard = bsp_sdcard_get_handle();
    if (sdcard != NULL)
    {
        // 总容量（字节）= 扇区数 × 扇区大小
        uint64_t total_bytes = (uint64_t)sdcard->csd.capacity * sdcard->csd.sector_size;
        uint32_t total_mb = (uint32_t)(total_bytes / (1024 * 1024));
        lv_label_set_text_fmt(label_cap, "%lu MB",total_mb); 
    }


    add_button_with_arrow(&info, "About",about_btn_click_cb,NULL);

    lv_timer_create(timer_cb, 1000, NULL);
}

    bool Settings::run(void)
    {
        ESP_UTILS_LOGD("Run");

        main_settings_screen = lv_obj_create(NULL);  
        wifi_settings_screen = lv_obj_create(NULL);
        about_settings_screen = lv_obj_create(NULL);

        init_main_settings_screen(main_settings_screen);
        init_wifi_service_screen(wifi_settings_screen,main_settings_screen);
        init_about_settings_screen(about_settings_screen,main_settings_screen);

        // 3. 默认加载主设置屏幕
        lv_scr_load(main_settings_screen);
        return true;
    }

    bool Settings::back(void)
    {
        ESP_UTILS_LOGD("Back");
        return notifyCoreClosed();
    }

    bool Settings::close(void)
    {
        ESP_UTILS_LOGD("Close");
        // auto wlan = WlanPage::requestInstance(true, false);
        // auto sound = SoundPage::requestInstance(true, false);
        // auto display = DisplayPage::requestInstance(true, false);
        // auto about = AboutPage::requestInstance(true, false);
        // auto battery = BatteryPage::requestInstance();
        // if (wlan)
        // {
        //     wlan->close();
        // }
        // if (sound)
        // {
        //     sound->close();
        // }
        // if (display)
        // {
        //     display->close();
        // }
        // if (about)
        // {
        //     about->close();
        // }
        // if (battery)
        // {
        //     battery->close();
        // }
        // if (list1)
        // {
        //     lv_obj_del(list1);
        //     list1 = nullptr;
        //     lv_style_reset(&style_list);
        //     lv_style_reset(&style_list_btn);
        //     lv_style_reset(&style_list_text);
        //     lv_style_reset(&style_list_btn_pressed);
        // }
        return true;
    }


    bool Settings::init()
    {
        ESP_UTILS_LOGD("Init");
        
        init_set_lv_style();

        i2c_master_bus_handle_t i2c_bus;
        i2c_master_get_bus_handle(BSP_I2C_NUM,&i2c_bus);

        wifi_mgr_init();
        
        bat_adc_init();
        return true;
    }

    bool Settings::deinit()
    {
        ESP_UTILS_LOGD("Deinit");
        return true;
    }

    bool Settings::pause()
    {
        ESP_UTILS_LOGD("Pause");
        return true;
    }

    bool Settings::resume()
    {
        ESP_UTILS_LOGD("Resume");
        return true;
    }

    void Settings::register_wifi_evt_callback(wifi_evt_callback_func_t callback)
    {
        wifi_evt_register_callback(callback);
    }

} // namespace esp_brookesia::apps