#include "net.h"
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <freertos/idf_additions.h>
#include <freertos/stream_buffer.h>
#include <lwip/sockets.h>
#include <mbedtls/ssl.h>
#include <psa/crypto.h>

namespace net {

static const uint16_t PORT = 4210;
static const size_t KEY = 32;
static void (*s_received)(const uint8_t*, size_t);
static void (*volatile s_found)(const char*, size_t) = nullptr;
static StreamBufferHandle_t s_out = nullptr;
static SemaphoreHandle_t s_lock = nullptr;  // s_out has several writers; also guards the new settings
static volatile bool s_session = false, s_changed = false;
static volatile State s_state = UNSET;
static volatile uint32_t s_address = 0;
static char s_ssid[33], s_pass[65];
static uint8_t s_key[KEY];
static uint32_t s_since = 0;

State state() { return s_state; }
uint32_t address() { return s_address; }
void scan(void (*found)(const char*, size_t)) { s_found = found; }

bool send(const uint8_t* data, size_t n) {
  if (!s_session) return false;
  xSemaphoreTake(s_lock, portMAX_DELAY);
  bool fits = xStreamBufferSpacesAvailable(s_out) >= n;
  if (fits) xStreamBufferSend(s_out, data, n, 0);
  xSemaphoreGive(s_lock);
  return fits;
}

void setup(const uint8_t* d, size_t n) {
  if (n < 1) return;
  size_t name = d[0];
  if (name > 32 || n < name + 2) return;
  size_t pass = d[name + 1];
  if (pass > 64 || n != name + pass + 2 + KEY) return;
  xSemaphoreTake(s_lock, portMAX_DELAY);
  memset(s_ssid, 0, sizeof(s_ssid));
  memset(s_pass, 0, sizeof(s_pass));
  memcpy(s_ssid, d + 1, name);
  memcpy(s_pass, d + name + 2, pass);
  memcpy(s_key, d + name + pass + 2, KEY);
  s_state = name ? CONNECTING : UNSET;
  s_changed = true;
  xSemaphoreGive(s_lock);
}

static void save() {
  Preferences p;
  p.begin("beb", false);
  if (s_ssid[0]) {
    p.putString("ssid", s_ssid);
    p.putString("pass", s_pass);
    p.putBytes("key", s_key, KEY);
  } else {
    p.clear();
  }
  p.end();
}

static void load() {
  Preferences p;
  if (!p.begin("beb", true)) return;
  if (p.getBytes("key", s_key, KEY) == KEY) {
    p.getString("ssid", s_ssid, sizeof(s_ssid));
    p.getString("pass", s_pass, sizeof(s_pass));
  }
  p.end();
}

static void join() {
  WiFi.disconnect();
  s_address = 0;
  s_since = millis();
  if (!s_ssid[0]) { s_state = UNSET; return; }
  s_state = CONNECTING;
  WiFi.begin(s_ssid, s_pass[0] ? s_pass : nullptr);
}

static void lookAround() {
  auto found = s_found;
  s_found = nullptr;
  if (s_state != ONLINE) WiFi.disconnect();  // it can't look around while it is trying to connect
  int count = WiFi.scanNetworks();
  static char names[1024];
  size_t n = 0;
  for (int i = 0; i < count; i++) {
    String name = WiFi.SSID(i);
    bool seen = name.isEmpty() || name.indexOf('\n') >= 0;
    for (int k = 0; k < i && !seen; k++) seen = WiFi.SSID(k) == name;
    if (seen || n + name.length() + 1 > sizeof(names)) continue;
    memcpy(names + n, name.c_str(), name.length());
    n += name.length();
    names[n++] = '\n';
  }
  WiFi.scanDelete();
  found(names, n);
  if (s_state != ONLINE) join();
}

// Everything that doesn't belong to one PC: new settings, looking around, staying on the Wi-Fi.
static bool housekeeping() {
  if (s_changed) {
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_changed = false;
    save();
    xSemaphoreGive(s_lock);
    join();
    return false;  // the key may be a new one
  }
  if (s_found) lookAround();
  if (!s_ssid[0]) return true;
  bool on = WiFi.status() == WL_CONNECTED;
  if (on && s_state != ONLINE) {
    s_address = (uint32_t)WiFi.localIP();
    s_state = ONLINE;
    MDNS.end();
    MDNS.begin("beb-board");
  } else if (!on && s_state == ONLINE) {
    join();
  } else if (!on && millis() - s_since > 20000) {
    join();
    s_state = FAILED;  // and still trying
  }
  return true;
}

static int tlsSend(void* ctx, const unsigned char* d, size_t n) {
  int r = ::send(*(int*)ctx, d, n, MSG_DONTWAIT);
  if (r >= 0) return r;
  return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_WRITE : -1;
}

static int tlsRecv(void* ctx, unsigned char* d, size_t n) {
  int r = ::recv(*(int*)ctx, d, n, MSG_DONTWAIT);
  if (r >= 0) return r;
  return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_READ : -1;
}

static bool waiting(int r) { return r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE; }

static void serve(int fd) {
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  mbedtls_ssl_init(&ssl);
  mbedtls_ssl_config_init(&conf);
  static uint8_t in[2048], out[1400];
  int r = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
  if (!r) r = mbedtls_ssl_conf_psk(&conf, s_key, KEY, (const unsigned char*)"beb", 3);
  if (!r) r = mbedtls_ssl_setup(&ssl, &conf);
  if (!r) {
    mbedtls_ssl_set_bio(&ssl, &fd, tlsSend, tlsRecv, nullptr);
    uint32_t start = millis();
    while ((r = mbedtls_ssl_handshake(&ssl)) != 0 && waiting(r) && millis() - start < 5000) vTaskDelay(pdMS_TO_TICKS(5));
  }
  if (r) {
    Serial.printf("wifi: refused a connection (-0x%x)\n", -r);
  } else {
    Serial.printf("wifi: the PC is connected, %s\n", mbedtls_ssl_get_ciphersuite(&ssl));
    xStreamBufferReset(s_out);
    s_session = true;
    uint32_t heard = millis();
    size_t have = 0, done = 0;
    while (millis() - heard < 6000 && housekeeping()) {
      bool idle = true;
      r = mbedtls_ssl_read(&ssl, in, sizeof(in));
      if (r > 0) {
        heard = millis();
        idle = false;
        s_received(in, r);
      } else if (!waiting(r)) {
        break;  // the PC hung up
      }
      if (done == have) {
        have = xStreamBufferReceive(s_out, out, sizeof(out), 0);
        done = 0;
      }
      if (done < have) {
        r = mbedtls_ssl_write(&ssl, out + done, have - done);
        if (r > 0) { done += r; idle = false; }
        else if (!waiting(r)) break;
      }
      if (idle) vTaskDelay(pdMS_TO_TICKS(5));
    }
    s_session = false;
    mbedtls_ssl_close_notify(&ssl);
    Serial.println("wifi: the PC is gone");
  }
  mbedtls_ssl_free(&ssl);
  mbedtls_ssl_config_free(&conf);
}

static void task(void*) {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("beb-board");
  psa_crypto_init();
  join();
  int listener = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in a = {};
  a.sin_family = AF_INET;
  a.sin_port = htons(PORT);
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  int one = 1;
  setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  if (bind(listener, (sockaddr*)&a, sizeof(a)) || listen(listener, 1)) Serial.println("wifi: can't listen");
  fcntl(listener, F_SETFL, fcntl(listener, F_GETFL, 0) | O_NONBLOCK);
  for (;;) {
    housekeeping();
    int fd = s_ssid[0] ? accept(listener, nullptr, nullptr) : -1;
    if (fd < 0) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    serve(fd);
    close(fd);
  }
}

void begin(void (*received)(const uint8_t*, size_t)) {
  s_received = received;
  s_lock = xSemaphoreCreateMutex();
  s_out = xStreamBufferCreateWithCaps(32768, 1, MALLOC_CAP_SPIRAM);  // a second of sound
  if (!s_out) { Serial.println("wifi: no memory"); return; }
  load();
  xTaskCreatePinnedToCore(task, "net", 12288, nullptr, 3, nullptr, 0);
}

}  // namespace net
