#include "lcd_bsp.h"
void setup()
{
  Serial.begin(115200);
  Serial.println("[Touch] 06_LVGL_Test: CST820B + FT3168");
  lcd_lvgl_Init();
}
void loop()
{
  //delay(1000);
  //set_amoled_backlight(0xff);
  //delay(1000);
  //set_amoled_backlight(200);
  //delay(1000);
  //set_amoled_backlight(150);
  //delay(1000);
  //set_amoled_backlight(100);
  //delay(1000);
  //set_amoled_backlight(50);
  //delay(1000);
  //set_amoled_backlight(0);
}
