// Only in the "tunnel" build: carries a TCP connection to the board's own port 4210 through the USB cable, so that
// tools/tunnel.py can test the encrypted link without any Wi-Fi.  T data in, t data out, an empty T starts a new one.
#ifdef TUNNEL_TEST
#include "link.h"
#include <lwip/sockets.h>

static int fd = -1;

void tunnelIn(const uint8_t* d, size_t n) {
  if (n) { if (fd >= 0) send(fd, d, n, 0); return; }
  if (fd >= 0) close(fd);
  fd = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in a = {};
  a.sin_family = AF_INET;
  a.sin_port = htons(4210);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int r = connect(fd, (sockaddr*)&a, sizeof(a));
  Serial.printf("tunnel: connect %d\n", r);
}

void tunnelOut() {
  static uint8_t b[1000];
  int n;
  while (fd >= 0 && Serial.availableForWrite() > 1100 && (n = recv(fd, b, sizeof(b), MSG_DONTWAIT)) >= 0) {
    beb::sendUsb('t', b, n);
    if (!n) { close(fd); fd = -1; }
  }
}
#endif
