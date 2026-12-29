#pragma once
#include <Arduino.h>

// The link to BEB on the PC (buddy/voice/board.py), over the USB cable or Wi-Fi (net.h). It carries sound both ways, the KEY button and BEB's state.
// Frame: A5 5A type length(2, little endian) payload checksum (type + payload bytes, low 8 bits).
//   PC -> board: 'H' I'm here (every second), with a number that comes back in 'h'
//                 'S' state letter   'M' 0/1 microphone off   'V' volume 0..100
//                'N' which Wi-Fi networks are there?   'W' use this one (net.h; only accepted from the cable)
//                'P' sound to play (16 kHz mono 16 bit)   'E' that was all of it
//   board -> PC: 'h' hello: version, muted, Wi-Fi state, IPv4 address (4), the number
//                'n' names of the Wi-Fi networks, one per line
//                  'm' KEY was pressed: muted 0/1
//                'a' microphone sound (same format)        'd' everything was played
// Anything outside a frame is the plain text of the old serial commands and messages.
namespace beb {

void begin();                          // before Serial.begin()
void start(void (*command)(char));     // plain characters go to command(); also starts the Wi-Fi
void poll();                           // read what came in over the cable
bool sendUsb(char type, const void* data, size_t n);
bool send(char type, const void* data, size_t n);  // to where BEB is; false if the PC is too slow: the frame is dropped whole

bool connected();                      // BEB said something in the last 3 seconds
bool muted();                          // the microphone is switched off
void toggleMuted();                    // KEY
inline bool hearing() { return connected() && !muted(); }  // sound is going to BEB
char state();                          // r ready, l listening, t thinking, s speaking, x looking at the screen, w waking up

}  // namespace beb
