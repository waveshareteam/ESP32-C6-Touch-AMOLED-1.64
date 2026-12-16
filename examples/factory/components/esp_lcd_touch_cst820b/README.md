# CST820B / CST821B-compatible touch driver

Adapted from the local reference project:
`E:/esp-brookesia/esp-brookesia-xiaozhi/ESP32-S3-Touch-AMOLED-1.64-C/components/esp_lcd_touch_cst820b`.

Uses the shared ESP-IDF I2C master bus at address `0x15`, 100 kHz. The driver
owns only its device handle, not the bus. Initialization reads chip ID and
firmware version, disables automatic sleep (0xFE=0x01), and requests coordinate
mode (0xFA=0x60). Each sample reads the complete seven-byte report at 0x00.
Invalid reports and failed reads clear cached points. Bus operations retry
without resetting the shared I2C bus.

The factory C6 BSP probes both `0x15` and `0x38` before choosing this driver or
the original panel-IO FT3168 driver. Both responding is treated as ambiguous;
no response is retried up to five times. The I2C address selects a compatible
protocol, not a unique chip model.

The C6 bus enables internal pull-ups and a seven-cycle glitch filter. Touch
INT is configured as an input before scanning, as in the original driver. A NACK
at either known address is verified using a register-0 read. If detection
still finds neither device, the BSP logs a diagnostic scan of 0x08..0x77 and
tries the original FT3168 initialization path. This fallback is explicitly
logged as unverified: a created driver does not prove touch communication.
Ambiguous addresses or bus errors still stop startup without a reboot loop.

This project uses C6 SDA GPIO18, SCL GPIO8, INT GPIO1 and no dedicated touch
reset GPIO. CST coordinate limits are inclusive: 279/455 for the 280x456
screen. The FT3168 path retains its original 280/456 configuration.
Axis swap/mirroring comes from the C6 display configuration, not the S3 BSP.
The existing LVGL adapter polls while pressed to detect release without IRQ.

This is runtime compatibility only; no touch-controller firmware is flashed.
Verify cold boot on both panel variants, screen corners/center, double taps,
continuous dragging, release and touch after idle on the actual hardware.
