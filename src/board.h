#pragma once
// Waveshare ESP32-S3-RLCD-4.2 pin map.
// LCD pins from Waveshare's demo (examples/arduino/09_LVGL_V9_Test); the rest from the
// factory ESPHome firmware's boot log.

// ST7305 reflective LCD, 400x300, SPI
#define PIN_LCD_SCLK 11
#define PIN_LCD_MOSI 12
#define PIN_LCD_DC    5
#define PIN_LCD_CS   40
#define PIN_LCD_RST  41

// I2C bus: ES8311 codec 0x18, ES7210 mic ADC 0x40, PCF85063 RTC 0x51, SHTC3 0x70
#define PIN_I2C_SDA 13
#define PIN_I2C_SCL 14
#define ADDR_SHTC3  0x70

#define PIN_KEY      18   // user button, active low
#define PIN_BATT_ADC  1   // battery voltage via divider

// ---- Audio (reserved: do not use these pins for anything else) ----
// From Waveshare 07_Audio_Test, codec_board/board_cfg.h, board "S3_RLCD_4_2".
// ES8311 (speaker DAC, I2C 0x18) and ES7210 (mic ADC, I2C 0x40) share one I2S bus.
#define ADDR_ES8311     0x18
#define ADDR_ES7210     0x40
#define PIN_I2S_MCLK    16
#define PIN_I2S_BCLK     9
#define PIN_I2S_WS      45   // LRCK; strapping pin, leave it to I2S
#define PIN_I2S_DIN     10   // ES7210 -> ESP32 (microphones)
#define PIN_I2S_DOUT     8   // ESP32 -> ES8311 (speaker)
#define PIN_PA_EN       46   // speaker amplifier enable (high = on); strapping pin
#define PA_GAIN_DB       6   // amp gain used by Waveshare's codec_board config
