#pragma once
#include <Adafruit_GFX.h>
#include <SPI.h>

// Monochrome driver for the ST7305 reflective LCD on the Waveshare ESP32-S3-RLCD-4.2.
// Draw with any Adafruit_GFX call, then call display() to push the frame (15000 bytes).
class ST7305 : public Adafruit_GFX {
 public:
  static const int16_t W = 400, H = 300;
  ST7305(int8_t sclk, int8_t mosi, int8_t cs, int8_t dc, int8_t rst);
  void begin();
  void display();
  void clear() { memset(buf_, 0xFF, sizeof(buf_)); }  // all white
  void drawPixel(int16_t x, int16_t y, uint16_t color) override;
  uint8_t getPixel(int16_t x, int16_t y) const;  // INK or PAPER
  void fillScreen(uint16_t color) override { memset(buf_, color ? 0xFF : 0x00, sizeof(buf_)); }

 private:
  void cmd(uint8_t c, const uint8_t* data = nullptr, size_t n = 0);
  int8_t sclk_, mosi_, cs_, dc_, rst_;
  SPIClass spi_;
  uint8_t buf_[W * H / 8];
};

// Bit 1 = white, bit 0 = black: Waveshare's display_bsp.h has ColorWhite = 0xFF, ColorBlack = 0.
#define INK   0
#define PAPER 1
