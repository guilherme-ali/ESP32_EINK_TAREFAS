// Executavel separado; liga src/net/model_probe.cpp e src/net/http_client.cpp
// reais. Somente o transporte TLS (WiFiClientSecure) e simulado.
#include "model_probe.h"
#include <WiFiClientSecure.h>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Test { const char *name; std::function<void()> run; };
std::vector<Test> &tests() { static std::vector<Test> all; return all; }
struct Register {
  Register(const char *name, std::function<void()> run) { tests().push_back({name, run}); }
};
#define TEST(name) void name(); Register register_##name(#name, name); void name()
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error( \
  std::string("linha ") + std::to_string(__LINE__) + ": " + #condition); } while (false)

std::string http(const std::string &body, int status = 200) {
  return "HTTP/1.1 " + std::to_string(status) + " Test\r\nContent-Length: " +
         std::to_string(body.size()) + "\r\n\r\n" + body;
}

TEST(model_with_bidi_generate_content_is_available) {
  Host::enqueue(http(R"({"name":"models/gemini-4-live","supportedGenerationMethods":["bidiGenerateContent"]})"));
  CHECK(ModelProbe::liveModelAvailable("k", "gemini-4-live", 5000));
  CHECK(Host::connectionHosts.size() == 1);
  CHECK(Host::connectionHosts[0] == "generativelanguage.googleapis.com");
  CHECK(Host::requests.size() == 1);
  CHECK(Host::requests[0].find("GET /v1beta/models/gemini-4-live ") == 0);
  CHECK(Host::requests[0].find("x-goog-api-key: k\r\n") != std::string::npos);
}
TEST(model_without_bidi_generate_content_is_unavailable) {
  Host::enqueue(http(R"({"supportedGenerationMethods":["generateContent"]})"));
  CHECK(!ModelProbe::liveModelAvailable("k", "gemini-4-live", 5000));
}
TEST(model_without_methods_is_unavailable) {
  Host::enqueue(http(R"({"name":"models/gemini-4-live"})"));
  CHECK(!ModelProbe::liveModelAvailable("k", "gemini-4-live", 5000));
}
TEST(invalid_json_is_unavailable) {
  Host::enqueue(http("nao e json"));
  CHECK(!ModelProbe::liveModelAvailable("k", "gemini-4-live", 5000));
}
TEST(http_404_is_unavailable_even_with_methods) {
  Host::enqueue(http(R"({"supportedGenerationMethods":["bidiGenerateContent"]})", 404));
  CHECK(!ModelProbe::liveModelAvailable("k", "gemini-4-live", 5000));
}
TEST(connection_failure_is_unavailable) {
  CHECK(!ModelProbe::liveModelAvailable("k", "gemini-4-live", 5000));
}
TEST(model_with_slash_or_space_never_connects) {
  Host::enqueue(http(R"({"supportedGenerationMethods":["bidiGenerateContent"]})"));
  for (const char *model : {"a/b", "a b", "../x", "a?b", "", "a\r\nb"})
    CHECK(!ModelProbe::liveModelAvailable("k", model, 5000));
  CHECK(!ModelProbe::liveModelAvailable("k", nullptr, 5000));
  CHECK(Host::connectionHosts.empty());
}
TEST(missing_or_malformed_key_never_connects) {
  Host::enqueue(http(R"({"supportedGenerationMethods":["bidiGenerateContent"]})"));
  for (const char *key : {"", "a\r\nb"})
    CHECK(!ModelProbe::liveModelAvailable(key, "gemini-4-live", 5000));
  CHECK(!ModelProbe::liveModelAvailable(nullptr, "gemini-4-live", 5000));
  CHECK(Host::connectionHosts.empty());
}
} // namespace

int main() {
  size_t failed = 0;
  for (const Test &test : tests()) {
    Host::resetClock(); Host::resetNetwork();
    try { test.run(); }
    catch (const std::exception &error) {
      ++failed; std::cout << "FAIL " << test.name << ": " << error.what() << '\n';
    }
  }
  std::cout << "ModelProbe host: " << tests().size() - failed << '/' << tests().size()
            << " OK" << (failed ? " (FALHOU)" : "") << '\n';
  return failed ? 1 : 0;
}
