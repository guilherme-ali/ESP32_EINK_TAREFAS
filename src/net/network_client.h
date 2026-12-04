#pragma once

#include <WiFiClientSecure.h>

#if defined(ARDUINO_ARCH_ESP32)
// Cliente TLS direto por Wi-Fi: DNS, TCP e handshake dividem um único prazo.
// Não compartilhar uma instância entre threads.
class NetworkClient : public WiFiClientSecure {
public:
  NetworkClient() = default;
  ~NetworkClient() override;
  NetworkClient(const NetworkClient &) = delete;
  NetworkClient &operator=(const NetworkClient &) = delete;
  NetworkClient(NetworkClient &&) = delete;
  NetworkClient &operator=(NetworkClient &&) = delete;

  int connect(const char *host, uint16_t port) override;
  int connect(const char *host, uint16_t port, int32_t timeoutMs) override;
  void flush() override; // como o core TLS: não descarta nem espera RX/TX

  // Prazo de write em ms (o core só expõe segundos em setTimeout).
  void setWriteTimeoutMs(uint32_t milliseconds);
};
#else
// Mantém os mocks/assinaturas dos testes host existentes.
using NetworkClient = WiFiClientSecure;
#endif
