#include "st7305.h"

ST7305::ST7305(int8_t sclk, int8_t mosi, int8_t cs, int8_t dc, int8_t rst)
    : Adafruit_GFX(W, H), sclk_(sclk), mosi_(mosi), cs_(cs), dc_(dc), rst_(rst), spi_(FSPI) {
  memset(buf_, 0xFF, sizeof(buf_));
}

void ST7305::cmd(uint8_t c, const uint8_t* data, size_t n) {
  spi_.beginTransaction(SPISettings(10000000, MSBFIRST, SPI_MODE0));
  digitalWrite(cs_, LOW);
  digitalWrite(dc_, LOW);
  spi_.write(c);
  if (n) {
    digitalWrite(dc_, HIGH);
    spi_.writeBytes(data, n);
  }
  digitalWrite(cs_, HIGH);
  spi_.endTransaction();
}

#define CMD(c, ...)                                  \
  do {                                               \
    static const uint8_t d_[] = {__VA_ARGS__};       \
    cmd(c, d_, sizeof(d_));                          \
  } while (0)

void ST7305::begin() {
  pinMode(cs_, OUTPUT);
  pinMode(dc_, OUTPUT);
  pinMode(rst_, OUTPUT);
  digitalWrite(cs_, HIGH);
  spi_.begin(sclk_, -1, mosi_, cs_);

  // Hardware reset
  digitalWrite(rst_, HIGH); delay(50);
  digitalWrite(rst_, LOW);  delay(20);
  digitalWrite(rst_, HIGH); delay(50);

  // Init sequence from Waveshare's display_bsp.cpp (RLCD_Init)
  CMD(0xD6, 0x17, 0x02);
  CMD(0xD1, 0x01);
  CMD(0xC0, 0x11, 0x04);
  CMD(0xC1, 0x69, 0x69, 0x69, 0x69);
  CMD(0xC2, 0x19, 0x19, 0x19, 0x19);
  CMD(0xC4, 0x4B, 0x4B, 0x4B, 0x4B);
  CMD(0xC5, 0x19, 0x19, 0x19, 0x19);
  CMD(0xD8, 0x80, 0xE9);
  CMD(0xB2, 0x02);
  CMD(0xB3, 0xE5, 0xF6, 0x05, 0x46, 0x77, 0x77, 0x77, 0x77, 0x76, 0x45);
  CMD(0xB4, 0x05, 0x46, 0x77, 0x77, 0x77, 0x77, 0x76, 0x45);
  CMD(0x62, 0x32, 0x03, 0x1F);
  CMD(0xB7, 0x13);
  CMD(0xB0, 0x64);
  cmd(0x11); delay(200);  // sleep out
  CMD(0xC9, 0x00);
  CMD(0x36, 0x48);
  CMD(0x3A, 0x11);
  CMD(0xB9, 0x20);
  CMD(0xB8, 0x29);
  cmd(0x21);              // inversion on
  CMD(0x2A, 0x12, 0x2A);
  CMD(0x2B, 0x00, 0xC7);
  CMD(0x35, 0x00);
  CMD(0xD0, 0xFF);
  cmd(0x38);
  cmd(0x29);              // display on

  clear();
  display();
}

// Landscape packing: each byte holds a 2-wide x 4-tall block; rows counted from the bottom;
// bytes run down a column pair (75 per pair) then across (200 pairs).
void ST7305::drawPixel(int16_t x, int16_t y, uint16_t color) {
  if (x < 0 || y < 0 || x >= W || y >= H) return;
  int16_t iy = H - 1 - y;
  uint32_t idx = (uint32_t)(x >> 1) * (H / 4) + (iy >> 2);
  uint8_t bit = 7 - (((iy & 3) << 1) | (x & 1));
  if (color) buf_[idx] |= (1 << bit);
  else       buf_[idx] &= ~(1 << bit);
}

uint8_t ST7305::getPixel(int16_t x, int16_t y) const {
  if (x < 0 || y < 0 || x >= W || y >= H) return PAPER;
  int16_t iy = H - 1 - y;
  uint32_t idx = (uint32_t)(x >> 1) * (H / 4) + (iy >> 2);
  uint8_t bit = 7 - (((iy & 3) << 1) | (x & 1));
  return (buf_[idx] >> bit) & 1;
}

void ST7305::display() {
  CMD(0x2A, 0x12, 0x2A);
  CMD(0x2B, 0x00, 0xC7);
  cmd(0x2C, buf_, sizeof(buf_));
}
