#include "network_client.h"

#if defined(ARDUINO_ARCH_ESP32)
#include <WiFi.h>
#include <atomic>
#include <cstring>
#include <lwip/dns.h>
#include <lwip/tcpip.h>

namespace {
uint32_t left(uint32_t start, uint32_t budget) {
  uint32_t elapsed = millis() - start;
  return elapsed >= budget ? 0 : budget - elapsed;
}
// Contextos estáticos: callbacks DNS podem sobreviver ao prazo e ao socket.
// Um slot só é reutilizado depois do callback E da saída do seu chamador.
// Live/gateway/Drive podem resolver em paralelo, sem lock durante a espera.
struct Lookup {
  char host[256] = {};
  uint32_t address = 0;
  std::atomic<bool> owned{false};
  std::atomic<bool> done{true};
} lookups[4];
void dnsFound(const char *, const ip_addr_t *address, void *arg) {
  auto &lookup = *static_cast<Lookup *>(arg);
  lookup.address = address && IP_IS_V4(address) ? ip4_addr_get_u32(ip_2_ip4(address)) : 0;
  lookup.done.store(true, std::memory_order_release);
}
void dnsStart(void *arg) {
  auto &lookup = *static_cast<Lookup *>(arg);
  ip_addr_t address;
  err_t result = dns_gethostbyname_addrtype(lookup.host, &address, dnsFound, arg, LWIP_DNS_ADDRTYPE_IPV4);
  if (result == ERR_OK) dnsFound(nullptr, &address, arg);
  else if (result != ERR_INPROGRESS) dnsFound(nullptr, nullptr, arg);
}
bool resolveWithin(const char *host, IPAddress &address, uint32_t timeoutMs) {
  if (!timeoutMs || strlen(host) >= sizeof(lookups[0].host)) return false;
  for (auto &lookup : lookups) {
    bool expected = false;
    if (!lookup.owned.compare_exchange_strong(expected, true, std::memory_order_acquire)) continue;
    if (!lookup.done.load(std::memory_order_acquire)) {
      lookup.owned.store(false, std::memory_order_release); continue;
    }
    memcpy(lookup.host, host, strlen(host) + 1);
    lookup.done.store(false, std::memory_order_relaxed);
    if (tcpip_try_callback(dnsStart, &lookup) != ERR_OK) {
      lookup.done.store(true, std::memory_order_release);
      lookup.owned.store(false, std::memory_order_release); return false;
    }
    uint32_t start = millis();
    while (!lookup.done.load(std::memory_order_acquire) && left(start, timeoutMs)) delay(1);
    bool done = lookup.done.load(std::memory_order_acquire);
    if (done) address = lookup.address;
    lookup.owned.store(false, std::memory_order_release);
    return done && static_cast<uint32_t>(address) != 0;
  }
  return false; // slots ocupados por callbacks antigos: falhar fechado, sem DNS bloqueante
}
}

NetworkClient::~NetworkClient() { stop(); }
int NetworkClient::connect(const char *host, uint16_t port) {
  return connect(host, port, 15000);
}
// DNS, TCP e TLS dividem o mesmo prazo; falha fechado se o Wi-Fi caiu.
int NetworkClient::connect(const char *host, uint16_t port, int32_t timeoutMs) {
  stop();
  if (!host || !*host || !port || timeoutMs <= 0 || !sslclient || WiFi.status() != WL_CONNECTED) return 0;
  const uint32_t budget = static_cast<uint32_t>(timeoutMs), start = millis();
  IPAddress address;
  if (!resolveWithin(host, address, budget / 3)) return 0;
  uint32_t remaining = left(start, budget);
  if (remaining < 300) return 0;
  // Core 2.0.17: TCP e handshake são ms distintos. Margem para setup/scheduler.
  int previousTimeout = _timeout;
  auto previousHandshake = sslclient->handshake_timeout;
  _timeout = (remaining - 250) / 2;
  sslclient->handshake_timeout = min(static_cast<unsigned long>((remaining - 250) / 2),
                                   static_cast<unsigned long>(previousHandshake));
  int result = WiFiClientSecure::connect(address, port, host, _CA_cert, _cert, _private_key);
  _timeout = previousTimeout;
  sslclient->handshake_timeout = previousHandshake;
  if (!left(start, budget)) { stop(); return 0; }
  return result;
}
void NetworkClient::flush() {}
void NetworkClient::setWriteTimeoutMs(uint32_t milliseconds) {
  if (sslclient) sslclient->socket_timeout = milliseconds;
}
#endif
