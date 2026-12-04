#include "model_probe.h"
#include "http_client.h"
#include "network_client.h"
#include <cJSON.h>
#include <cstring>

namespace {
constexpr char kHost[] = "generativelanguage.googleapis.com";
constexpr size_t kMaxResponse = 4096;

bool validModel(const char *model) {
  if (!model || !*model || strlen(model) > 64) return false;
  for (const char *p = model; *p; ++p) {
    const char c = *p;
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
    if (!ok) return false;
  }
  return true;
}

bool validKey(const char *key) {
  if (!key || !*key || strlen(key) > 256) return false;
  for (const char *p = key; *p; ++p)
    if (static_cast<unsigned char>(*p) <= 0x20 || static_cast<unsigned char>(*p) >= 0x7f) return false;
  return true;
}
} // namespace

bool ModelProbe::liveModelAvailable(const char *apiKey, const char *model, uint32_t timeoutMs) {
  if (!validKey(apiKey) || !validModel(model) || timeoutMs < 1000) return false;
  NetworkClient client;
  client.setInsecure();
  client.setTimeout(timeoutMs / 1000 ? timeoutMs / 1000 : 1);
  client.setHandshakeTimeout(timeoutMs / 1000 ? timeoutMs / 1000 : 1);
  if (!client.connect(kHost, 443, static_cast<int32_t>(timeoutMs))) {
    client.stop();
    return false;
  }
  String request = String("GET /v1beta/models/") + model + " HTTP/1.1\r\nHost: " + kHost +
                   "\r\nx-goog-api-key: " + apiKey +
                   "\r\nAccept: application/json\r\nConnection: close\r\n\r\n";
  HttpResponse response;
  const bool done = HttpClient::writeAll(client, request, timeoutMs) &&
                    HttpClient::readResponse(client, response, kMaxResponse, timeoutMs);
  client.stop();
  if (!done || response.statusCode != 200 || !response.headersComplete ||
      !response.bodyComplete || response.bodyTruncated) return false;

  cJSON *root = cJSON_ParseWithLength(response.body.c_str(), response.body.length());
  bool live = false;
  const cJSON *methods = root ? cJSON_GetObjectItemCaseSensitive(root, "supportedGenerationMethods") : nullptr;
  if (cJSON_IsArray(methods)) {
    for (const cJSON *method = methods->child; method; method = method->next)
      if (cJSON_IsString(method) && method->valuestring &&
          strcmp(method->valuestring, "bidiGenerateContent") == 0) live = true;
  }
  cJSON_Delete(root);
  return live;
}
