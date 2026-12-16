#include <Arduino.h>
#include "driver/i2c.h"
#include "FT3168.h"
#include "lcd_config.h"

static constexpr i2c_port_t kBus = I2C_NUM_0;
static constexpr TickType_t kTimeout = pdMS_TO_TICKS(20);
static bool busReady;
static uint8_t activeAddr;
static uint32_t lastProbe;

static esp_err_t readRegs(uint8_t addr, uint8_t reg, uint8_t *buf, size_t len)
{
  return i2c_master_write_read_device(kBus, addr, &reg, 1, buf, len, kTimeout);
}

static esp_err_t writeReg(uint8_t addr, uint8_t reg, uint8_t value)
{
  const uint8_t data[] = {reg, value};
  return i2c_master_write_to_device(kBus, addr, data, sizeof(data), kTimeout);
}

struct TouchPoint {
  uint16_t x;
  uint16_t y;
  bool pressed;
};

static esp_err_t readPoint(uint8_t addr, TouchPoint &point)
{
  // CST requires the full 0x00..0x06 report. FT starts at the contact count.
  const bool cst = addr == I2C_ADDR_CST820B;
  const uint8_t start = cst ? 0x00 : 0x02;
  uint8_t frame[7] = {};
  esp_err_t err = readRegs(addr, start, frame + start, sizeof(frame) - start);
  if (err != ESP_OK) return err;
  if (frame[2] > (cst ? 1 : 2)) return ESP_ERR_INVALID_RESPONSE;
  point.pressed = frame[2] != 0;
  if (!point.pressed) return ESP_OK;

  uint16_t x = ((frame[3] & 0x0F) << 8) | frame[4];
  uint16_t y = ((frame[5] & 0x0F) << 8) | frame[6];
  if (x > EXAMPLE_LCD_H_RES || y > EXAMPLE_LCD_V_RES) return ESP_ERR_INVALID_RESPONSE;
  point.x = x == EXAMPLE_LCD_H_RES ? x - 1 : x;
  point.y = y == EXAMPLE_LCD_V_RES ? y - 1 : y;
  return ESP_OK;
}

static bool initCst()
{
  uint8_t id = 0, fw = 0;
  if (readRegs(I2C_ADDR_CST820B, 0xA7, &id, 1) == ESP_OK)
    Serial.printf("[Touch] CST ID=0x%02X\n", id);
  if (readRegs(I2C_ADDR_CST820B, 0xA9, &fw, 1) == ESP_OK)
    Serial.printf("[Touch] CST firmware=0x%02X\n", fw);

  // Disable auto-sleep and select point mode, as in the C6 IDF BSP.
  esp_err_t err = ESP_FAIL;
  for (int i = 0; i < 4; ++i) {
    if (i) delay(3);
    err = writeReg(I2C_ADDR_CST820B, 0xFE, 0x01);
    if (err == ESP_OK) err = writeReg(I2C_ADDR_CST820B, 0xFA, 0x60);
    if (err == ESP_OK || err == ESP_ERR_TIMEOUT) break;
  }
  if (err != ESP_OK) {
    Serial.printf("[Touch] CST config failed: %s\n", esp_err_to_name(err));
    if (id == 0xB7 || err == ESP_ERR_TIMEOUT) return false;
  } else {
    delay(10);
    uint8_t sleepOff, mode;
    if (readRegs(I2C_ADDR_CST820B, 0xFE, &sleepOff, 1) == ESP_OK &&
        readRegs(I2C_ADDR_CST820B, 0xFA, &mode, 1) == ESP_OK) {
      Serial.printf("[Touch] CST FE=0x%02X FA=0x%02X (expected 0x01, 0x60)\n", sleepOff, mode);
    } else {
      Serial.println("[Touch] CST mode readback unavailable");
    }
  }
  // A compatible variant can have a different ID. Require a valid report.
  TouchPoint point;
  err = readPoint(I2C_ADDR_CST820B, point);
  if (err != ESP_OK) Serial.printf("[Touch] CST report failed: %s\n", esp_err_to_name(err));
  return err == ESP_OK;
}

static void detectTouch()
{
  lastProbe = millis();
  // Probe with register reads so a delayed startup can recover on a later poll.
  uint8_t value;
  esp_err_t cst = readRegs(I2C_ADDR_CST820B, 0xA7, &value, 1);
  if (cst == ESP_FAIL) cst = readRegs(I2C_ADDR_CST820B, 0x00, &value, 1);
  const esp_err_t ft = readRegs(I2C_ADDR_FT3168, 0x00, &value, 1);
  Serial.printf("[Touch] 0x15=%s 0x38=%s INT=%d\n", esp_err_to_name(cst),
                esp_err_to_name(ft), digitalRead(EXAMPLE_PIN_NUM_TOUCH_INT));
  if (cst == ESP_OK && ft == ESP_OK) {
    Serial.println("[Touch] Both addresses responded; not selecting a controller");
  } else if (cst == ESP_OK && ft == ESP_FAIL) {
    if (initCst()) activeAddr = I2C_ADDR_CST820B;
  } else if (ft == ESP_OK && cst == ESP_FAIL) {
    TouchPoint point;
    writeReg(I2C_ADDR_FT3168, 0x00, 0x00);
    if (readPoint(I2C_ADDR_FT3168, point) == ESP_OK) activeAddr = I2C_ADDR_FT3168;
  }
  if (activeAddr) {
    Serial.printf("[Touch] Selected %s at 0x%02X\n",
                  activeAddr == I2C_ADDR_CST820B ? "CST820B/CST821B" : "FT3168", activeAddr);
  }
}

void Touch_Init(void)
{
  if (busReady) return;
  pinMode(EXAMPLE_PIN_NUM_TOUCH_INT, INPUT_PULLUP);
  i2c_config_t conf = {};
  conf.mode = I2C_MODE_MASTER;
  conf.sda_io_num = EXAMPLE_PIN_NUM_TOUCH_SDA;
  conf.scl_io_num = EXAMPLE_PIN_NUM_TOUCH_SCL;
  conf.sda_pullup_en = GPIO_PULLUP_ENABLE;
  conf.scl_pullup_en = GPIO_PULLUP_ENABLE;
  conf.master.clk_speed = 100000;
  esp_err_t err = i2c_param_config(kBus, &conf);
  if (err == ESP_OK) err = i2c_driver_install(kBus, conf.mode, 0, 0, 0);
  if (err != ESP_OK) {
    Serial.printf("[Touch] I2C init failed: %s\n", esp_err_to_name(err));
    return;
  }
  busReady = true;
  delay(250);
  detectTouch();
}

uint8_t getTouch(uint16_t *x, uint16_t *y)
{
  static uint8_t errors = 0;
  static bool pressed = false;
  if (!busReady) return 0;
  if (!activeAddr) {
    if (millis() - lastProbe >= 1000) detectTouch();
    if (!activeAddr) return 0;
  }

  TouchPoint point;
  const esp_err_t err = readPoint(activeAddr, point);
  if (err != ESP_OK) {
    pressed = false;
    if (++errors >= 3) {
      Serial.printf("[Touch] 0x%02X report error: %s; retrying detection\n",
                    activeAddr, esp_err_to_name(err));
      activeAddr = 0;
      lastProbe = millis();
      errors = 0;
    }
    return 0;
  }
  errors = 0;
  if (point.pressed != pressed) {
    if (point.pressed) Serial.printf("[Touch] DOWN x=%u y=%u\n", point.x, point.y);
    else Serial.println("[Touch] UP");
    pressed = point.pressed;
  }
  if (!pressed) return 0;
  *x = point.x;
  *y = point.y;
  return 1;
}
