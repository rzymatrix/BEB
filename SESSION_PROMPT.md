I'm building a "desk buddy" on a **Waveshare ESP32-S3-RLCD-4.2** board connected to this PC by USB
(COM3, native USB-Serial/JTAG, VID 303A). Project folder: `C:\deskbuddy` (read `README.md` first).
Please get the first firmware built, flashed and working, then keep improving it with me.

## The board (already verified)
- ESP32-S3R8: dual core 240 MHz, Wi-Fi + BLE 5, 8 MB octal PSRAM, 16 MB quad flash
- 400x300 **ST7305 reflective LCD**, monochrome, no backlight
- SHTC3 temp/humidity (I2C 0x70), PCF85063 RTC (0x51), **ES8311 audio codec (0x18)**,
  **ES7210 microphone ADC (0x40)**, TF card slot, KEY button, battery ADC
- Pins in `src/board.h`: LCD SCLK 11, MOSI 12, DC 5, CS 40, RST 41; I2C SDA 13, SCL 14;
  KEY 18 (active low); battery ADC GPIO1
- The board shipped with Waveshare's ESPHome demo. A full 16 MB backup is in
  `C:\deskbuddy\backup\factory_esphome_16MB.bin` (restore command in README).
- Waveshare's demo code (pins, drivers, audio examples):
  https://github.com/waveshareteam/ESP32-S3-RLCD-4.2 (`examples/arduino/...`, `examples/esp-idf/...`).
  Schematic and pinout: https://docs.waveshare.com/ESP32-S3-RLCD-4.2

## Already done
- Tools: Python 3.15 is installed but `python` on PATH is the Store alias, so use `py`.
  `esptool` and PlatformIO 6.2 are installed (`py -m esptool`, `py -m platformio`).
- `platformio.ini`: Arduino framework, esp32-s3-devkitc-1, 16 MB flash, qio_opi PSRAM, USB CDC on boot,
  Adafruit GFX.
- `src/st7305.*`: display driver as an Adafruit_GFX subclass, using Waveshare's init sequence and
  landscape 2x4 pixel packing. Written but **never compiled or run on the panel**.
- `src/main.cpp`: v0 buddy with blinking, glancing eyes, three moods cycled by the KEY button, and a
  temperature/humidity strip. Also never compiled.
- The PlatformIO package download was interrupted. The espressif32 platform is there, but the
  toolchain and framework packages probably aren't. Run `py -m platformio pkg install -d C:\deskbuddy`
  (in the background; it's large).

## First steps
1. Finish installing the packages, build, and fix any compile errors.
2. Flash to COM3 and watch the serial log.
3. Check the display with me. Not confirmed yet: whether bit 1 means a dark pixel (`INK`) and whether
   the orientation and pixel packing are right. Draw a test pattern (border, corner markers, text) and
   ask me what I see before tuning the face.
4. Then get the face animation looking good.

## Future updates: plan for audio now
Later the buddy will need to **listen through the board's microphones** (ES7210 mic array ADC) and
**talk/play sounds through a speaker connected to the board** (ES8311 codec, with its amplifier and
speaker connector). Please keep the design ready for that:
- Look up the I2S pins (MCLK/BCLK/LRCK/DIN/DOUT) and the amplifier-enable pin from Waveshare's
  `07_Audio_Test` example or the schematic, add them to `board.h`, and don't use those pins for
  anything else.
- Don't block the main loop with long display work; audio will need a steady I2S task. Consider moving
  rendering into its own FreeRTOS task.
- Keep PSRAM free for audio buffers. Choose the framework with ES8311/ES7210 support in mind (Arduino
  with Waveshare's codec_bsp, or ESP-IDF with esp_codec_dev). Tell me if that should change the setup
  before we go far.
- Ideas for later, which need the mics and speaker: wake word or clap detection, reacting to sound
  levels, voice replies, timers and alerts with sounds.

Ask me before flashing anything other than this project, and never erase the backup file.
