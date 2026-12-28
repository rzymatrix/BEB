# Desk buddy

Custom firmware for the **Waveshare ESP32-S3-RLCD-4.2**: ESP32-S3R8 (8 MB PSRAM), 16 MB flash,
400x300 ST7305 reflective LCD, SHTC3 temp/humidity, PCF85063 RTC, ES8311/ES7210 audio, KEY button.

## Build and flash

```powershell
py -m platformio run -d C:\deskbuddy -t upload
```

Serial monitor: `py -m platformio device monitor -d C:\deskbuddy`

## Using it

- **KEY**: next mood (neutral, happy, sleepy, surprised, sad). After 10 minutes alone the buddy dozes off;
  a press startles it awake and it returns to its earlier mood.
- **Hold KEY while it boots**: display test pattern (press again to leave).
- **Serial commands** (115200): `0`-`4` set mood, `n` next mood, `b` blink, `t` test pattern, `p` dump the frame.

## Previews without looking at the panel

`py tools\snap.py moods` asks the running board for its frame buffer over serial and writes
`preview\<mood>.png` plus a contact sheet `preview\moods.png`. `py tools\snap.py` grabs the current frame.
Close any serial monitor first (the port can only be opened once).

## Files

- `src/board.h`: pin map
- `src/st7305.*`: display driver (Adafruit_GFX subclass; draw, then `display()`)
- `src/face.*`: the face: moods as shape parameters, eased transitions, blinks, gaze, breathing
- `src/main.cpp`: tasks (render task owns the LCD; `loop()` handles KEY, serial and the SHTC3 sensor)
- `tools/snap.py`: frame grabber for PNG previews

## Restore the factory firmware

The board shipped with Waveshare's ESPHome demo. A full 16 MB dump of it is in `backup/`:

```powershell
py -m esptool --port COM3 write-flash 0 C:\deskbuddy\backup\factory_esphome_16MB.bin
```
