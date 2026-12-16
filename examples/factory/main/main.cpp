#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_sntp.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h" 
#include "bsp/esp-bsp.h"

#include "esp_brookesia.hpp"
#include "boost/thread.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "Main"
#include "esp_lib_utils.h"

#include "./dark/stylesheet.hpp"

#include "Photos.hpp"
#include "Settings.hpp"
#include "compass.hpp"
#include "weather.hpp"
#include "Drawpanel.hpp"
#include "display_color_test.hpp"

static const char *TAG = "app_main";
constexpr bool EXAMPLE_SHOW_MEM_INFO = true;
static SemaphoreHandle_t xSemaphore = NULL;
#define TEST_FILE_PATH BSP_SD_MOUNT_POINT "/test.txt"
#define TEST_CONTENT   "Hello from ESP32!\n"

using namespace esp_brookesia;
using namespace esp_brookesia::gui;
using namespace esp_brookesia::systems::phone;
using namespace esp_brookesia::apps;


static esp_err_t s_example_write_file(const char *path, const char *content)
{
    ESP_LOGI(TAG, "Writing to file: %s", path);
    FILE *f = fopen(path, "w");
    if (f == NULL) {
        ESP_LOGE(TAG, "Failed to open file for writing");
        return ESP_FAIL;
    }
    fprintf(f, "%s", content);
    fclose(f);
    ESP_LOGI(TAG, "File written successfully");
    return ESP_OK;
}

static esp_err_t s_example_read_file(const char *path)
{
    ESP_LOGI(TAG, "Reading from file: %s", path);
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        ESP_LOGE(TAG, "Failed to open file for reading");
        return ESP_FAIL;
    }
    char line[128];
    while (fgets(line, sizeof(line), f) != NULL) {
        ESP_LOGI(TAG, "Read: %s", line);
    }
    fclose(f);
    return ESP_OK;
}

void sd_card_rw_test(void)
{
    // 写文件
    ESP_ERROR_CHECK(s_example_write_file(TEST_FILE_PATH, TEST_CONTENT));

    // 读文件
    ESP_ERROR_CHECK(s_example_read_file(TEST_FILE_PATH));

    ESP_LOGI(TAG, "SD card read/write test passed!");
}



static void initialize_sntp_and_sync(void)
{
    if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000)) != ESP_OK) {
        printf("Failed to update system time within 10s timeout\n");
    } else {
        setenv("TZ", "CST-8", 1);
        tzset(); 
        printf("Timezone set to China Standard Time.\n");
    }
}

static void wifi_evt_cb(wifi_evt_cb_types_t wifi_cb_types)
{

    switch (wifi_cb_types)
    {
        case WIFI_EVT_TYPE_CONNECTED:
            xSemaphoreGive(xSemaphore);
            break;
        case WIFI_EVT_TYPE_CONNECT_FAIL:

            break;
        default:
            break;
    }
}


#if 0

static generic_file_list_t jpg_files;
static char file_str[20];

extern "C" void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }

    lv_display_t *disp = bsp_display_start();
    lv_indev_t *tp = bsp_display_get_input_dev();
    ESP_UTILS_CHECK_ERROR_EXIT(bsp_display_backlight_on(), "Turn on display backlight failed");
    bsp_sdcard_mount();

    bsp_display_lock(-1);

    lv_obj_t *img = lv_image_create(lv_screen_active());
    lv_obj_set_align(img, LV_ALIGN_CENTER);
    lv_image_set_src(img, "A:/sdcard/photo/image1.sjpg.sjpg");

    bsp_display_unlock();


}

#else


extern "C" void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }

    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&config); 

    xSemaphore = xSemaphoreCreateBinary();

    ESP_UTILS_LOGI("Display ESP-Brookesia phone demo");
    lv_display_t *disp = bsp_display_start();
    if (disp == nullptr) {
        ESP_LOGE(TAG, "Display/touch initialization failed; startup stopped. Check the I2C scan above and reset after correcting the fault.");
        return;
    }
    lv_indev_t *tp = bsp_display_get_input_dev();
    ESP_UTILS_CHECK_ERROR_EXIT(bsp_display_backlight_on(), "Turn on display backlight failed");
    run_display_color_test(disp, tp);
    bsp_sdcard_mount();

    /* Configure GUI lock */
    LvLock::registerCallbacks([](int timeout_ms) {
        esp_err_t ret = bsp_display_lock(timeout_ms);
        ESP_UTILS_CHECK_FALSE_RETURN(ret == ESP_OK, false, "Lock failed (timeout_ms: %d)", timeout_ms);

        return true;
    }, []() {
        bsp_display_unlock();
        return true;
    });

    /* Create a phone object */
    ESP_LOGI(TAG, "Create phone object");
    systems::phone::Phone *phone = new systems::phone::Phone(disp);
    phone->setTouchDevice(tp);
    
    Stylesheet *stylesheet = new systems::phone::Stylesheet(STYLESHEET_280_456_DARK);
    ESP_UTILS_CHECK_NULL_EXIT(stylesheet, "Create stylesheet failed");

    ESP_UTILS_LOGI("Using stylesheet (%s)", stylesheet->core.name);
    ESP_UTILS_CHECK_FALSE_EXIT(phone->addStylesheet(stylesheet), "Add stylesheet failed");
    ESP_UTILS_CHECK_FALSE_EXIT(phone->activateStylesheet(stylesheet), "Activate stylesheet failed");
    delete stylesheet;

    {
        // When operating on non-GUI tasks, should acquire a lock before operating on LVGL
        LvLockGuard gui_guard;

        /* Begin the phone */
        ESP_UTILS_CHECK_FALSE_EXIT(phone->begin(), "Begin failed");
        // assert(phone->getDisplay().showContainerBorder() && "Show container border failed");

        /* Init and install apps from registry */
        // std::vector<systems::base::Manager::RegistryAppInfo> inited_apps;
        // ESP_UTILS_CHECK_FALSE_EXIT(phone->initAppFromRegistry(inited_apps), "Init app registry failed");
        // ESP_UTILS_CHECK_FALSE_EXIT(phone->installAppFromRegistry(inited_apps), "Install app registry failed");

        // Desktop order: DrawPanel, Compass, Weather, Settings, Gallery.
        auto draw_app = esp_brookesia::apps::Drawpanel::requestInstance();
        ESP_UTILS_CHECK_FALSE_EXIT(phone->installApp(draw_app), "Install DrawPanel failed");

        auto app2 = esp_brookesia::apps::Compass::requestInstance();
        ESP_UTILS_CHECK_FALSE_EXIT(phone->installApp(app2),"start Compass failed");

        auto app1 = esp_brookesia::apps::Weather::requestInstance();
        ESP_UTILS_CHECK_FALSE_EXIT(phone->installApp(app1), "Install Weather failed");

        auto app6 = esp_brookesia::apps::Settings::requestInstance();
        ESP_UTILS_CHECK_FALSE_EXIT(phone->installApp(app6), "Install Settings failed");
        app6->register_wifi_evt_callback(wifi_evt_cb);

        auto app4 = esp_brookesia::apps::Photos::requestInstance();
        ESP_UTILS_CHECK_FALSE_EXIT(phone->installApp(app4), "Install Gallery failed");

        /* Create a timer to update the clock */
        lv_timer_create([](lv_timer_t *t) {
            time_t now;
            struct tm timeinfo;
            Phone *phone = (Phone *)t->user_data;


            ESP_UTILS_CHECK_NULL_EXIT(phone, "Invalid phone");

            time(&now);
            localtime_r(&now, &timeinfo);

            ESP_UTILS_CHECK_FALSE_EXIT(
                phone->getDisplay().getStatusBar()->setClock(timeinfo.tm_hour, timeinfo.tm_min),
                "Refresh status bar failed"
            );
            
            wifi_ap_record_t ap_info;
            if(esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK)
            {
                phone->getDisplay().getStatusBar()->setWifiIconState(2);
            }
            else
            {
                phone->getDisplay().getStatusBar()->setWifiIconState(0);
            }
        }, 1000, phone);
    }

    wifi_mgr_start_sta("WSTEST","waveshare0755");

    if constexpr (EXAMPLE_SHOW_MEM_INFO) {
        esp_utils::thread_config_guard thread_config({
            .name = "mem_info",
            .stack_size = 4096,
        });
        boost::thread([ = ]() {
            char buffer[128];    /* Make sure buffer is enough for `sprintf` */
            size_t internal_free = 0;
            size_t internal_total = 0;
            size_t external_free = 0;
            size_t external_total = 0;

            while (1) 
            {
                if (xSemaphoreTake(xSemaphore, 0) == pdTRUE) {
                    printf("Receiver: Semaphore obtained!\n");
                    initialize_sntp_and_sync();
                }

                internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
                internal_total = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
                external_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
                external_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
                sprintf(buffer,
                        "\t           Biggest /     Free /    Total\n"
                        "\t  SRAM : [%8d / %8d / %8d]\n"
                        "\t PSRAM : [%8d / %8d / %8d]",
                        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), internal_free, internal_total,
                        heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM), external_free, external_total);
                //ESP_UTILS_LOGI("\n%s", buffer);
                
                {
                    LvLockGuard gui_guard;
                    ESP_UTILS_CHECK_FALSE_EXIT(
                        phone->getDisplay().getRecentsScreen()->setMemoryLabel(
                            internal_free / 1024, internal_total / 1024, external_free / 1024, external_total / 1024
                        ), "Set memory label failed"
                    );
                }

                boost::this_thread::sleep_for(boost::chrono::seconds(2));
            }
        }).detach();
    }

}

#endif



    // esp_err_t err = get_file_list_by_ext("/sdcard/photo",".sjpg",&jpg_files);

    // if (err == ESP_OK) {
    //     for (int i = 0; i < jpg_files.count; i++) {
    //         printf("JPG[%d]: %s\n", i, jpg_files.list[i]);
    //     }
    // }
