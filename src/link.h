#pragma once
#include <Arduino.h>

// The USB cable to BEB on the PC (buddy/voice/board.py). It carries sound both ways, the KEY button and BEB's state.
// Frame: A5 5A type length(2, little endian) payload checksum (type + payload bytes, low 8 bits).
//   PC -> board: 'H' I'm here (every second)   'S' state letter   'M' 0/1 microphone off   'V' volume 0..100
//                'P' sound to play (16 kHz mono 16 bit)   'E' that was all of it
//   board -> PC: 'h' hello: version, muted      'm' KEY was pressed: muted 0/1
//                'a' microphone sound (same format)        'd' everything was played
// Anything outside a frame is the plain text of the old serial commands and messages.
namespace beb {

void begin();                          // before Serial.begin()
void poll(void (*command)(char));      // read what came in; plain characters go to command()
bool send(char type, const void* data, size_t n);  // false if the PC is too slow: the frame is dropped whole

bool connected();                      // BEB said something in the last 3 seconds
bool muted();                          // the microphone is switched off
void toggleMuted();                    // KEY
inline bool hearing() { return connected() && !muted(); }  // sound is going to BEB
char state();                          // r ready, l listening, t thinking, s speaking, x looking at the screen, w waking up

}  // namespace beb
