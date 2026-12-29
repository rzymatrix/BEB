# Desk buddy

Custom firmware for the **Waveshare ESP32-S3-RLCD-4.2**: ESP32-S3R8 (8 MB PSRAM), 16 MB flash,
400x300 ST7305 reflective LCD, SHTC3 temp/humidity, PCF85063 RTC, ES8311/ES7210 audio, KEY button.

## Build and flash

```powershell
py -m platformio run -d C:\deskbuddy -t upload
```

Serial monitor: `py -m platformio device monitor -d C:\deskbuddy`

## Screen layout

This board's panel only shows its top ~130 rows, so `platformio.ini` sets `-DSCREEN_TOP_ONLY`: the whole UI
fits in the top 400x130. The screen shows only the face. Remove that flag on a healthy panel to get the full-screen face.

## With BEB

When BEB runs on the PC (`buddy/voice/board.py` there), this board is his microphones, speaker and face, over the USB cable or Wi-Fi:

- **Face**: asleep = nothing to do, awake = listening, thinking, curious = looking at the PC's screen, happy with a moving mouth = speaking.
- **KEY**: switches his microphone off and on. While it is off, no sound leaves the board.
- **Microphone logo**, left of the face: plain = he hears you, crossed out = switched off, or BEB isn't running.

Wi-Fi is set up from the menu of BEB's icon on the PC, over the cable. The PC connects to port 4210 of the board (TLS 1.2 with a pre-shared key;
a new random key is made at each setup). The board keeps the Wi-Fi name, password and key in its flash memory, unencrypted: forget the Wi-Fi before giving the board away.
`tools/tunnel.py` tests that link through the cable, with the `tunnel` build.

The messages are described in `src/link.h`. Quit BEB before flashing or using the tools: only one program can use the port.

## Using it without BEB

- **KEY**: next mood: neutral, happy, excited, love, curious, thinking, surprised, sad, angry, sleepy.
  Left alone in neutral, it sometimes turns curious, thoughtful or happy for a few seconds. After 10 minutes alone the buddy dozes off;
  a press startles it awake and it returns to its earlier mood. **Hold KEY 1 s**: speaker test.
- **Sound**: a sudden loud sound (clap, bang) startles it (no sound) and wakes it if dozing.
  Ongoing sound (talking, music) makes it listen: eyes open wider and pulse with the sound.
  It plays a chime at boot. The mics ignore its own sounds while they play.
- **Hold KEY while it boots**: display test pattern (press again to leave).
- **Serial commands** (115200): `0`-`9` set mood, `n` next mood, `b` blink, `t` test pattern, `p` dump the frame,
  `s` speaker test, `c` chime, `h` happy trill, `+`/`-` volume, `l` sound levels on/off,
  `r`/`R` sound reactions off/on.
  `py tools\monitor.py 10 l` watches the serial output for 10 s with levels on.

## Previews without looking at the panel

`py tools\snap.py moods` asks the running board for its frame buffer over serial and writes
`preview\<mood>.png` plus a contact sheet `preview\moods.png`. `py tools\snap.py` grabs the current frame.
Close any serial monitor first (the port can only be opened once).

## Files

- `src/board.h`: pin map
- `src/st7305.*`: display driver (Adafruit_GFX subclass; draw, then `display()`)
- `src/face.*`: the face: moods as shape parameters, eased transitions, blinks, gaze, breathing
- `src/main.cpp`: tasks (render task owns the LCD; `loop()` handles KEY, serial and the SHTC3 sensor,
  which is still read but no longer shown)
- `src/link.*`: the USB link to BEB: sound both ways, KEY, his state
- `src/net.*`: the same link over Wi-Fi
- `src/audio.*`: ES8311 speaker + ES7210 mics on one I2S bus (TDM, 16 kHz); mic task (level, noise floor,
  loud/ongoing-sound events) and play task (tone synthesiser), both on core 0
- `lib/esp_codec_dev`: Espressif's codec driver (Apache-2.0), vendored from Waveshare's audio example
- `tools/snap.py`: frame grabber for PNG previews; `tools/monitor.py`: serial watcher

## Restore the factory firmware

The board shipped with Waveshare's ESPHome demo. A full 16 MB dump of it is in `backup/`:

```powershell
py -m esptool --port COM3 write-flash 0 C:\deskbuddy\backup\factory_esphome_16MB.bin
```
