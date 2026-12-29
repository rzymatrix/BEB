#pragma once
#include <Arduino.h>

// The same messages as on the USB cable (link.h), over Wi-Fi. The PC connects to port 4210 of the board, and everything
// is encrypted (TLS with a key that only this PC and this board know). Name, password and key come over the cable only.
namespace net {

enum State : uint8_t { UNSET, CONNECTING, ONLINE, FAILED };

void begin(void (*received)(const uint8_t*, size_t));  // what the PC sent, decrypted
bool send(const uint8_t* data, size_t n);              // false if there is no PC or it is too slow: dropped whole
State state();
uint32_t address();                                    // IPv4, first byte lowest
void setup(const uint8_t* d, size_t n);                // name length, name, password length, password, key (32). No name: forget
void scan(void (*found)(const char* names, size_t n)); // names of the networks nearby, one per line, strongest first

}  // namespace net
