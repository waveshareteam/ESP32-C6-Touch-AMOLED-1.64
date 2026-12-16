idf_component_register(
    SRCS "esp_lcd_touch_cst820b.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_i2c espressif__esp_lcd_touch
    PRIV_REQUIRES freertos esp_driver_gpio
)
