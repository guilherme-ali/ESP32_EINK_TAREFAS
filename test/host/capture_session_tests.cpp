// Executavel separado; liga src/audio/capture_session.cpp real. Somente o
// transporte AudioCodec::read, o FreeRTOS e o heap PSRAM sao simulados.
// Compilar com -std=c++17 -pthread -ffunction-sections -fdata-sections,
// -Itest/host/capture_session_stubs, -Itest/host/stubs e -Wl,--gc-sections.
#include "../../src/audio/capture_session.h"
#include "../../src/audio/codec.h"
#include "../../src/audio/pcm_rate_converter.h"
#include <freertos/stream_buffer.h>
#include <esp_heap_caps.h>
#include <atomic>
#include <chrono>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
struct Test { const char *name; std::function<void()> run; };
std::vector<Test> &tests() { static std::vector<Test> all; return all; }
struct Register { Register(const char *name, std::function<void()> run) { tests().push_back({name, run}); } };
#define TEST(name) void name(); Register register_##name(#name, name); void name()
#define CHECK(c) do { if (!(c)) throw std::runtime_error(std::string("linha ") + std::to_string(__LINE__) + ": " + #c); } while (false)
using Clock = std::chrono::steady_clock;
constexpr uint32_t rate = 16000;

// Sinal pseudo-aleatorio por indice absoluto. Dois canais diferentes revelam
// troca de canal, perdas, repeticoes, reordenacao e residuos entre gravacoes.
uint16_t sample(size_t frame, uint32_t seed, bool right = false) {
  uint32_t x = static_cast<uint32_t>(frame) ^ seed ^ (right ? 0xd01f713bU : 0x9e3779b9U);
  x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
  return static_cast<uint16_t>(x);
}
std::string expectedPcm(size_t frames, uint32_t seed) {
  std::string result(frames * 2, '\0');
  for (size_t i = 0; i < frames; ++i) {
    uint16_t value = sample(i, seed);
    result[2 * i] = static_cast<char>(value); result[2 * i + 1] = static_cast<char>(value >> 8);
  }
  return result;
}
struct Source {
  size_t totalFrames = 0, nextFrame = 0; // escrito somente pela captura.
  uint32_t seed = 1;
  size_t chunkFrames = 512;
  bool paced = true;
  bool failPrepare = false, malformed = false;
  size_t failAtFrame = SIZE_MAX;
  size_t failedReadBytes = 0, invalidAtFrame = SIZE_MAX, invalidReadBytes = 0;
  std::atomic<size_t> pauseAtFrame{SIZE_MAX};
  std::atomic<size_t> prepareCalls{0}, endCalls{0}, readers{0}, maxReaders{0};
  std::atomic<bool> allowRead{false}, eof{false};
  std::atomic<size_t> calls{0}, emittedFrames{0};
  std::atomic<size_t> emptyReads{0};
  void configure(size_t frames, uint32_t newSeed = 1, bool pacing = true, size_t chunk = 512) {
    totalFrames = frames; nextFrame = 0; seed = newSeed; paced = pacing; chunkFrames = chunk;
    allowRead = false; eof = false; calls = emittedFrames = 0;
    failPrepare = malformed = false; failAtFrame = invalidAtFrame = SIZE_MAX;
    failedReadBytes = invalidReadBytes = 0; emptyReads = 0;
    pauseAtFrame = SIZE_MAX; prepareCalls = endCalls = readers = maxReaders = 0;
  }
} source;

template <typename Predicate>
void waitFor(Predicate predicate, const char *description, std::chrono::milliseconds timeout = std::chrono::seconds(8)) {
  const auto deadline = Clock::now() + timeout;
  while (!predicate()) {
    if (Clock::now() >= deadline) throw std::runtime_error(std::string("timeout: ") + description);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

// Dono da captura antecipada do assistente: a sessao e o unico consumidor.
struct EarlyCapture {
  AudioCodec codec;
  CaptureSession session;
  ~EarlyCapture() {
    source.allowRead = true;
    HostRTOS::allowTask("session_cap");
    session.end();
    HostRTOS::joinAll();
  }
  void start(size_t frames, uint32_t seed = 1, uint32_t input = rate, bool paced = true) {
    source.configure(frames, seed, paced);
    HostRTOS::allowTask("session_cap", false);
    CHECK(session.start(codec, input, 24));
  }
  void releaseCapture() { source.allowRead = true; HostRTOS::allowTask("session_cap"); }
  void stopCapture() {
    session.requestStop();
    HostRTOS::allowTask("session_cap");
    waitFor([this] { return session.finished(); }, "producer da sessao terminou");
  }
  // Consome o que o produtor aceitou ate a sessao ficar drenada, como o assistente.
  std::string drain(size_t capacity = 733) {
    std::string result;
    std::vector<int16_t> buffer(capacity);
    for (size_t guard = 0; !session.drained() && guard < 100000; ++guard) {
      size_t count = SIZE_MAX;
      const bool ok = session.read(buffer.data(), capacity, &count, 0);
      CHECK(count <= capacity);
      result.append(reinterpret_cast<const char *>(buffer.data()), count * 2);
      if (!ok && !count) break;
    }
    return result;
  }
};

std::string convertedPcm(size_t frames, uint32_t seed, uint32_t input, uint32_t output) {
  PcmRateConverter converter;
  CHECK(converter.configure(input, output));
  std::string result;
  auto append = [&result](int16_t value) {
    result.push_back(static_cast<char>(value));
    result.push_back(static_cast<char>(static_cast<uint16_t>(value) >> 8));
  };
  int16_t value = 0;
  for (size_t i = 0; i < frames; ++i)
    if (converter.push(static_cast<int16_t>(sample(i, seed)), value)) append(value);
  while (converter.finish(value)) append(value);
  return result;
}

TEST(session_exclusive_owner_immediate_stop_end_idempotent_and_reuse) {
  EarlyCapture r; r.start(1000);
  CaptureSession other; AudioCodec otherCodec;
  CHECK(!other.start(otherCodec, rate, 24) && source.prepareCalls == 1);
  CHECK(!r.session.start(r.codec, rate, 24));
  CHECK(r.session.active() && !r.session.finished() && !r.session.drained());
  r.session.requestStop(); r.releaseCapture();
  waitFor([&] { return r.session.finished(); }, "stop antes primeiro read I2S");
  CHECK(source.calls == 0 && source.endCalls == 0 && !r.session.failed());
  int16_t mono; size_t count = 99;
  CHECK(r.session.read(&mono, 1, &count, 0) && count == 0 && r.session.drained());
  CHECK(!r.session.setOutputRate(8000));
  r.session.end(); r.session.end(); CHECK(source.endCalls == 1);
  CHECK(other.start(otherCodec, rate, 24)); other.requestStop(); other.end();
  HostRTOS::joinAll(); CHECK(source.endCalls == 2);
}

TEST(session_early_prefix_is_read_once_in_order_without_second_capture_or_ring) {
  EarlyCapture r; r.start(3 * rate + 37, 0x411);
  source.pauseAtFrame = 777; r.releaseCapture();
  waitFor([] { return source.emittedFrames == 777; }, "prefixo anterior ao consumidor");
  // emittedFrames sobe dentro do read; o envio ao ring ocorre logo depois.
  waitFor([] { return HostRTOS::sentBytes == 777 * 2; }, "prefixo no ring");
  CHECK(HostRTOS::sentBytes == 777 * 2 && HostRTOS::receivedBytes == 0);
  CHECK(source.endCalls == 0 && source.prepareCalls == 1);
  CHECK(HostRTOS::createCalls == 1 && HostRTOS::streamCreates == 1);
  CHECK(HostCaptureHeap::calls == 1 && HostCaptureHeap::bytes == 8 * rate * 2 + 1);
  source.pauseAtFrame = SIZE_MAX;
  waitFor([] { return source.eof.load(); }, "fluxo posterior ao prefixo");
  r.stopCapture();
  const std::string pcm = r.drain();
  CHECK(source.maxReaders == 1 && !r.session.failed() && !r.session.overflowCount());
  CHECK(HostCaptureHeap::calls == 1); // Sem alocacao PSRAM por bloco/amostra.
  CHECK(HostRTOS::sentBytes == (3 * rate + 37) * 2 && HostRTOS::sentBytes == HostRTOS::receivedBytes);
  CHECK(pcm == expectedPcm(3 * rate + 37, 0x411));
  CHECK(source.prepareCalls == 1 && source.endCalls == 0);
}

TEST(session_overflow_terminal_preserves_eight_second_mono_prefix_and_drains_failure) {
  EarlyCapture r; r.start(SIZE_MAX, 72, rate, false); r.releaseCapture();
  waitFor([&] { return r.session.finished(); }, "overflow terminal da sessao");
  CHECK(r.session.failed() && r.session.overflowCount() == 1 && !r.session.drained());
  CHECK(HostRTOS::streamHighWater == 8 * rate * 2 && source.endCalls == 0);
  size_t calls = source.calls; std::this_thread::sleep_for(std::chrono::milliseconds(5));
  CHECK(source.calls == calls);
  CHECK(r.drain() == expectedPcm(8 * rate, 72));
  CHECK(r.session.drained() && r.session.failed());
}

TEST(session_codec_read_failure_drains_accepted_prefix_without_false_success) {
  EarlyCapture r; r.start(10000, 99); source.failAtFrame = 1024; r.releaseCapture();
  waitFor([&] { return r.session.finished(); }, "erro explicito do codec");
  CHECK(r.session.failed() && !r.session.overflowCount() && source.endCalls == 0);
  CHECK(r.drain() == expectedPcm(1024, 99));
  int16_t mono; size_t count = 1;
  CHECK(!r.session.read(&mono, 1, &count, 0) && !count);
}

TEST(session_task_prepare_stream_failures_cleanup_and_allow_retry) {
  for (unsigned fault = 0; fault < 4; ++fault) {
    EarlyCapture r;
    source.configure(1000);
    if (fault == 0) HostRTOS::failTaskName = "session_cap";
    if (fault == 1) source.failPrepare = true;
    if (fault == 2) HostRTOS::failStreamCreate = true;
    if (fault == 3) HostCaptureHeap::fail = true;
    CHECK(!r.session.start(r.codec, rate, 24));
    CHECK(r.session.failed() && !r.session.active() && r.session.finished());
    CHECK(source.endCalls == (fault >= 2 ? 0 : 1));
    HostRTOS::failTaskName.clear(); HostRTOS::failStreamCreate = false;
    HostCaptureHeap::fail = false;
    source.failPrepare = false;
    CHECK(r.session.start(r.codec, rate, 24)); r.stopCapture(); r.session.end();
    HostRTOS::joinAll();
  }
}

TEST(session_converter_counts_tail_order_and_output_rate_lock_across_read_boundaries) {
  for (uint32_t input : {16000U, 32000U, 44100U, 48000U}) {
    for (size_t capacity : {size_t(1), size_t(13), size_t(733)}) {
      EarlyCapture r; r.start(1001, 133, input);
      const uint32_t output = input == 16000 ? 8000 : 16000;
      CHECK(r.session.setOutputRate(output));
      CHECK(!r.session.setOutputRate(input + 1));
      r.releaseCapture(); waitFor([] { return source.eof.load(); }, "dados para conversor"); r.stopCapture();
      CHECK(!r.session.drained() && !r.session.failed());
      std::vector<int16_t> buffer(capacity); std::string actual;
      size_t reads = 0;
      while (!r.session.drained()) {
        size_t count = SIZE_MAX;
        CHECK(r.session.read(buffer.data(), capacity, &count, 0));
        CHECK(count <= capacity && ++reads < 2000);
        actual.append(reinterpret_cast<const char *>(buffer.data()), count * 2);
        CHECK(!r.session.setOutputRate(input));
      }
      CHECK(actual == convertedPcm(1001, 133, input, output));
      CHECK(actual.size() == ((uint64_t(1001) * output + input - 1) / input) * 2);
      CHECK(source.endCalls == 0); r.session.end(); HostRTOS::joinAll();
    }
  }
}

TEST(session_timeout_is_bounded_and_malformed_input_is_terminal) {
  EarlyCapture r; r.start(1000);
  CHECK(!r.session.setOutputRate(12000));
  CHECK(r.session.setOutputRate(rate)); // Rejeicao anterior nao impede nova selecao.
  int16_t buffer[128]; size_t count = 3;
  const auto begin = Clock::now();
  CHECK(r.session.read(buffer, 128, &count, 20) && count == 0);
  CHECK(Clock::now() - begin < std::chrono::milliseconds(100));
  CHECK(!r.session.setOutputRate(8000));
  source.malformed = true; r.releaseCapture();
  waitFor([&] { return r.session.finished(); }, "bloco estereo invalido");
  CHECK(r.session.failed() && !r.session.read(buffer, 128, &count, 0));
  CHECK(!count && r.session.drained());
}

TEST(session_end_waits_inflight_codec_read_and_destructor_releases_exclusive_owner) {
  source.configure(1000);
  AudioCodec codec;
  {
    CaptureSession session; CHECK(session.start(codec, rate, 24));
    waitFor([] { return source.calls.load() != 0; }, "read em voo");
    CHECK(source.endCalls == 0); session.end();
    CHECK(!session.active() && session.finished() && !source.readers && source.endCalls == 1);
  }
  {
    CaptureSession session; CHECK(session.start(codec, rate, 24));
    // Destrutor precisa parar produtor, liberar ring e devolver ownership.
  }
  HostRTOS::joinAll(); CHECK(source.endCalls == 2);
}

TEST(session_converts_native_16k_to_8k_and_drains_filter_tail) {
  EarlyCapture r; r.start(1001, 23, 8000);
  CHECK(r.session.inputRate() == 16000);
  CHECK(r.session.setOutputRate(8000));
  r.releaseCapture(); waitFor([] { return source.eof.load(); }, "captura 16 para 8 kHz");
  r.stopCapture();
  const std::string pcm = r.drain();
  CHECK(!r.session.failed() && pcm.size() == 1002);
  CHECK(pcm == convertedPcm(1001, 23, 16000, 8000));
}

TEST(session_invalid_lengths_never_trim_or_enqueue_corrupted_frames) {
  for (size_t invalid : {size_t(1), size_t(2), size_t(3), size_t(5), size_t(2047),
                         size_t(2049), size_t(2052), SIZE_MAX}) {
    EarlyCapture r; r.start(10000, 48);
    source.invalidAtFrame = 1024; source.invalidReadBytes = invalid;
    r.releaseCapture();
    waitFor([&] { return r.session.finished(); }, "tamanho session invalido terminal");
    CHECK(r.session.failed() && !r.session.overflowCount() && source.calls == 3);
    CHECK(r.drain() == expectedPcm(1024, 48));
  }
}

TEST(session_empty_reads_timeout_after_two_real_seconds_and_drain_prefix) {
  EarlyCapture r; r.start(1024, 19); r.releaseCapture();
  waitFor([] { return source.eof.load(); }, "ultimo bloco session");
  const auto begin = Clock::now();
  std::this_thread::sleep_for(std::chrono::milliseconds(1000));
  CHECK(!r.session.failed() && !r.session.finished());
  waitFor([&] { return r.session.finished(); }, "session sem amostras por 2s",
          std::chrono::seconds(4));
  CHECK(Clock::now() - begin >= std::chrono::milliseconds(1900));
  CHECK(Clock::now() - begin < std::chrono::milliseconds(3500));
  CHECK(r.session.failed() && !r.session.drained() && !r.session.overflowCount());
  CHECK(HostRTOS::delays("session_cap") > 100 && source.endCalls == 0);
  CHECK(r.drain() == expectedPcm(1024, 19));
}

TEST(session_no_samples_timeout_resets_on_valid_partial_block_and_normal_stop_does_not_fail) {
  EarlyCapture r; r.start(1024, 20); source.chunkFrames = 37;
  source.pauseAtFrame = 512; r.releaseCapture();
  waitFor([] { return source.emittedFrames == 512; }, "primeiro bloco antes pausa");
  std::this_thread::sleep_for(std::chrono::milliseconds(1200));
  CHECK(!r.session.failed() && !r.session.finished());
  source.pauseAtFrame = SIZE_MAX;
  waitFor([] { return source.eof.load(); }, "segundo bloco reinicia timeout");
  std::this_thread::sleep_for(std::chrono::milliseconds(1200));
  CHECK(!r.session.failed() && !r.session.finished());
  r.stopCapture();
  CHECK(!r.session.failed());
  CHECK(r.drain() == expectedPcm(1024, 20));
}

TEST(session_initial_empty_read_timeout_is_terminal_without_silent_success_or_heap_churn) {
  EarlyCapture r; r.start(0); r.releaseCapture();
  waitFor([] { return source.eof.load(); }, "I2S vazio desde inicio");
  const auto begin = Clock::now();
  waitFor([&] { return r.session.finished(); }, "limite inicial de2s", std::chrono::seconds(4));
  CHECK(Clock::now() - begin >= std::chrono::milliseconds(1900));
  CHECK(Clock::now() - begin < std::chrono::milliseconds(3500));
  CHECK(r.session.failed() && !r.session.overflowCount() && source.endCalls == 0);
  CHECK(HostRTOS::sentBytes == 0 && HostCaptureHeap::calls == 1);
  int16_t mono; size_t count = 1;
  CHECK(!r.session.read(&mono, 1, &count, 0) && !count && r.session.drained());
  r.session.end(); HostRTOS::joinAll();
  CHECK(source.endCalls == 1 && !r.session.active() && r.session.failed());
}
} // namespace

bool AudioCodec::prepareCapture(uint32_t, float) {
  ++source.prepareCalls;
  return !source.failPrepare;
}

void AudioCodec::end() {
  if (source.readers.load()) std::terminate();
  ++source.endCalls;
}

bool AudioCodec::read(void *buffer, size_t length, size_t *bytesRead, uint32_t timeoutMs) {
  if (!timeoutMs || timeoutMs > 200) std::terminate();
  struct ReadGuard {
    ReadGuard() {
      size_t readers = ++source.readers;
      size_t max = source.maxReaders.load();
      while (max < readers && !source.maxReaders.compare_exchange_weak(max, readers)) {}
    }
    ~ReadGuard() { --source.readers; }
  } guard;
  ++source.calls; *bytesRead = 0;
  if (!source.allowRead.load() || source.nextFrame >= source.pauseAtFrame) {
    ++source.emptyReads;
    return true;
  }
  if (source.nextFrame >= source.failAtFrame) { *bytesRead = source.failedReadBytes; return false; }
  if (source.nextFrame >= source.invalidAtFrame) { *bytesRead = source.invalidReadBytes; return true; }
  if (source.nextFrame >= source.totalFrames) {
    source.eof = true; ++source.emptyReads; return true;
  }
  size_t frames = std::min({length / 4, source.chunkFrames, source.totalFrames - source.nextFrame,
                             source.pauseAtFrame.load() - source.nextFrame, source.failAtFrame - source.nextFrame,
                             source.invalidAtFrame - source.nextFrame});
  auto *out = static_cast<uint8_t *>(buffer);
  for (size_t i = 0; i < frames; ++i) {
    uint16_t left = sample(source.nextFrame + i, source.seed);
    uint16_t right = sample(source.nextFrame + i, source.seed, true);
    out[4 * i] = static_cast<uint8_t>(left); out[4 * i + 1] = static_cast<uint8_t>(left >> 8);
    out[4 * i + 2] = static_cast<uint8_t>(right); out[4 * i + 3] = static_cast<uint8_t>(right >> 8);
  }
  source.nextFrame += frames; source.emittedFrames += frames; *bytesRead = frames * 4;
  if (source.malformed) --*bytesRead;
  if (source.paced) std::this_thread::sleep_for(std::chrono::microseconds(100));
  return frames > 0;
}

int main(int argc, char **argv) {
  if (argc == 2 && std::string(argv[1]) == "--list") {
    for (const auto &test : tests()) std::cout << test.name << '\n';
    return 0;
  }
  size_t passed = 0, failed = 0, selected = 0;
  for (const auto &test : tests()) {
    if (argc == 2 && std::string(test.name).find(argv[1]) == std::string::npos) continue;
    ++selected;
    HostRTOS::resetTasks(); HostRTOS::resetStreams(); HostCaptureHeap::reset();
    Host::resetClock(0x31415926U); // jamais tocado concorrentemente pelos stubs.
    try {
      test.run(); HostRTOS::joinAll();
      CHECK(HostRTOS::activeTasks == 0 && HostRTOS::streamCreates == HostRTOS::streamDeletes);
      CHECK(Host::now == 0x31415926U);
      ++passed; std::cout << "PASS " << test.name << '\n';
    } catch (const std::exception &e) {
      ++failed; std::cout << "FAIL " << test.name << ": " << e.what() << '\n';
    }
  }
  std::cout << "CaptureSession host (sem hardware): " << passed << '/' << selected << " OK"
            << (failed ? " (FALHOU)" : "") << '\n';
  return failed || !selected ? 1 : 0;
}
