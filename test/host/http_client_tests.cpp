// Executavel separado; liga src/net/http_client.cpp real. Somente o transporte
// TLS (WiFiClientSecure) e o relogio Arduino sao simulados.
#include "http_client.h"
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

namespace Fixtures {
inline std::string http(const std::string &body, int status = 200,
                        const std::string &headers = "") {
  return "HTTP/1.1 " + std::to_string(status) + " Test\r\nContent-Length: " +
         std::to_string(body.size()) + "\r\n" + headers + "\r\n" + body;
}
} // namespace Fixtures

WiFiClientSecure stream(const std::string &bytes, size_t fragment = SIZE_MAX,
                        uint32_t gapMs = 0, bool keepOpen = false) {
  WiFiClientSecure client;
  client.feed({bytes, fragment, gapMs, keepOpen, SIZE_MAX});
  return client;
}

TEST(http_fragmented_content_length) {
  for (size_t fragment : {size_t(1), size_t(2), size_t(7), size_t(64), SIZE_MAX}) {
    Host::resetClock();
    auto client = stream(Fixtures::http("Olá mundo"), fragment, 1, true);
    HttpResponse r;
    CHECK(HttpClient::readResponse(client, r, 100, 1000));
    CHECK(r.statusCode == 200 && r.headersComplete && r.bodyComplete);
    CHECK(!r.bodyTruncated && !r.chunked && r.hasContentLength);
    CHECK(r.body == "Olá mundo");
    CHECK(client.consumed() == Fixtures::http("Olá mundo").size());
  }
}
TEST(http_chunked_extensions_and_trailers) {
  for (size_t fragment : {size_t(1), size_t(3), SIZE_MAX}) {
    auto client = stream("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                         "3;extension=yes\r\nabc\r\n2\r\nde\r\n0\r\nX-Trailer: yes\r\n\r\n", fragment, 1, true);
    HttpResponse r;
    CHECK(HttpClient::readResponse(client, r, 100, 1000));
    CHECK(r.headersComplete && r.bodyComplete && r.chunked && r.body == "abcde");
  }
}
TEST(http_truncated_header) {
  for (const std::string wire : {"HTTP/1.1 200", "HTTP/1.1 200 OK\r\nContent-Length: 4",
                                "HTTP/1.1 200 OK\r\nContent-Length: 4\r\n"}) {
    auto client = stream(wire, 1, 1);
    HttpResponse r;
    CHECK(!HttpClient::readResponse(client, r, 100, 1000));
    CHECK(!r.headersComplete && !r.bodyComplete && client.stopped());
  }
}
TEST(http_truncated_content_length_body) {
  auto client = stream("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nabc", 1, 1);
  HttpResponse r;
  CHECK(!HttpClient::readResponse(client, r, 100, 1000));
  CHECK(r.headersComplete && !r.bodyComplete && r.body == "abc" && client.stopped());
}
TEST(http_maxbody_content_length_consumes_remainder) {
  auto client = stream(Fixtures::http("abcdef"), 2, 1, true);
  HttpResponse r;
  CHECK(HttpClient::readResponse(client, r, 3, 1000));
  CHECK(r.bodyComplete && r.bodyTruncated && r.body == "abc");
  CHECK(client.consumed() == Fixtures::http("abcdef").size());
}
TEST(http_maxbody_chunked_consumes_trailers) {
  const std::string wire = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                           "3\r\nabc\r\n3\r\ndef\r\n0\r\n\r\n";
  auto client = stream(wire, 2, 1, true);
  HttpResponse r;
  CHECK(HttpClient::readResponse(client, r, 3, 1000));
  CHECK(r.bodyComplete && r.bodyTruncated && r.body == "abc");
  CHECK(client.consumed() == wire.size());
}
TEST(http_zero_maxbody) {
  auto client = stream(Fixtures::http("abc"));
  HttpResponse r;
  CHECK(HttpClient::readResponse(client, r, 0, 100));
  CHECK(r.bodyComplete && r.bodyTruncated && r.body.isEmpty());
}
TEST(http_308_without_range) {
  auto client = stream(Fixtures::http("", 308), 1, 1, true);
  HttpResponse r;
  CHECK(HttpClient::readResponse(client, r, 100, 1000));
  CHECK(r.statusCode == 308 && r.range.isEmpty() && r.headersComplete && r.bodyComplete);
}
TEST(http_308_preserves_range) {
  auto client = stream(Fixtures::http("", 308, "Range: bytes=0-255\r\n"));
  HttpResponse r;
  CHECK(HttpClient::readResponse(client, r, 100, 1000));
  CHECK(r.statusCode == 308 && r.range == "bytes=0-255");
}
TEST(http_unterminated_chunk_size_body_and_trailer) {
  for (const std::string suffix : {"3", "3\r\nab", "3\r\nabc", "3\r\nabc\r\n0\r\n",
                                  "0\r\nX-Trailer: unfinished"}) {
    auto client = stream("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n" + suffix, 1, 1);
    HttpResponse r;
    CHECK(!HttpClient::readResponse(client, r, 100, 1000));
    CHECK(r.headersComplete && !r.bodyComplete && client.stopped());
  }
}
TEST(http_chunk_data_requires_empty_crlf_separator) {
  // Malformed stream: the line after chunk data is not the required empty CRLF.
  auto client = stream("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                       "1\r\naINVALID\r\n0\r\n\r\n", 1, 1);
  HttpResponse r;
  CHECK(!HttpClient::readResponse(client, r, 100, 1000));
  CHECK(!r.bodyComplete);
}
TEST(http_204_and_retry_after_over_60) {
  auto client = stream("HTTP/1.1 204 No Content\r\nRetry-After: 120\r\n\r\n", 1, 1, true);
  HttpResponse r;
  CHECK(HttpClient::readResponse(client, r, 100, 1000));
  CHECK(r.statusCode == 204 && r.bodyComplete && r.body.isEmpty() && r.retryAfterSec == 120);
  CHECK(HttpClient::retryDelayMs(0, r.retryAfterSec) == UINT32_MAX);
}
TEST(http_retry_delay_bounds) {
  CHECK(HttpClient::retryDelayMs(5, 60) == 60000);
  CHECK(HttpClient::retryDelayMs(0, 61) == UINT32_MAX);
  CHECK(HttpClient::retryDelayMs(0, UINT32_MAX) == UINT32_MAX);
  for (int attempt : {-9, 0, 1, 5, 90}) {
    uint32_t base = 1000U << constrain(attempt, 0, 5);
    uint32_t got = HttpClient::retryDelayMs(attempt, 0);
    CHECK(got >= base && got <= base + 250);
  }
}
TEST(http_timeout_and_millis_wrap) {
  Host::resetClock(UINT32_MAX - 5);
  auto client = stream("", 1, 1, true);
  HttpResponse r;
  CHECK(!HttpClient::readResponse(client, r, 100, 20));
  CHECK(client.stopped() && millis() == 14);
}
TEST(http_close_delimited_body) {
  auto client = stream("HTTP/1.0 200 OK\r\n\r\nabcde", 1, 1);
  HttpResponse r;
  CHECK(HttpClient::readResponse(client, r, 3, 1000));
  CHECK(r.bodyComplete && r.bodyTruncated && r.body == "abc");
}
TEST(http_write_short_and_file_offset) {
  WiFiClientSecure client;
  client.feed({"", SIZE_MAX, 0, true, 2});
  CHECK(HttpClient::writeAll(client, String("abcdef"), 100));
  CHECK(client.sent == "abcdef");
  File file("0123456789", 2);
  CHECK(HttpClient::writeFileChunk(client, file, 3, 4, 100));
  CHECK(client.sent == "abcdef3456");
  CHECK(!HttpClient::writeFileChunk(client, file, 9, 4, 100));
}
TEST(http_write_no_progress_timeout) {
  WiFiClientSecure client;
  client.feed({"", SIZE_MAX, 0, true, 0});
  CHECK(!HttpClient::writeAll(client, String("abc"), 15));
  CHECK(millis() == 15);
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
  std::cout << "HttpClient host: " << tests().size() - failed << '/' << tests().size()
            << " OK" << (failed ? " (FALHOU)" : "") << '\n';
  return failed ? 1 : 0;
}
