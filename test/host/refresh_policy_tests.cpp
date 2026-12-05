#include "todo/refresh_policy.h"
#include <cstdio>

static int failures = 0;
#define CHECK(cond)                                                              \
  do {                                                                           \
    if (!(cond)) {                                                               \
      std::printf("FALHOU %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
      ++failures;                                                                \
    }                                                                            \
  } while (0)

using namespace Todo;

static RtcDateTime at(int h, int m, int s = 0) {
  RtcDateTime d{2026, 12, 4, static_cast<uint8_t>(h), static_cast<uint8_t>(m), static_cast<uint8_t>(s)};
  return d;
}

static void testDayKey() { CHECK(dayKey(at(1, 2)) == 20261204u); }

static void testWake() {
  const RefreshConfig cfg = {30, 120, 7, 23};
  CHECK(secondsUntilNextWake(cfg, at(14, 0), true) == 1800u);
  CHECK(secondsUntilNextWake(cfg, at(22, 20), true) == 1800u);
  CHECK(secondsUntilNextWake(cfg, at(22, 30), true) == 30600u);
  CHECK(secondsUntilNextWake(cfg, at(22, 45), true) == 29700u);
  CHECK(secondsUntilNextWake(cfg, at(23, 30), true) == 27000u);
  CHECK(secondsUntilNextWake(cfg, at(6, 10), true) == 3000u);
  CHECK(secondsUntilNextWake(cfg, at(6, 10, 30), true) == 2970u);
  CHECK(secondsUntilNextWake(cfg, at(3, 0), false) == 1800u);
  CHECK(secondsUntilNextWake(cfg, at(7, 0), true) == 1800u);
  const RefreshConfig all = {30, 120, 0, 24};
  CHECK(secondsUntilNextWake(all, at(23, 50), true) == 1800u);
  const RefreshConfig big = {240, 240, 7, 23};
  CHECK(secondsUntilNextWake(big, at(5, 0), true) == 7200u); // agora fora da janela
  // Janela invertida: sem crash e nunca 0.
  const RefreshConfig inv = {30, 120, 23, 7};
  CHECK(secondsUntilNextWake(inv, at(23, 0), true) > 0u);
  CHECK(secondsUntilNextWake(inv, at(12, 0), true) > 0u);
}

static void testFetch() {
  const RefreshConfig cfg = {30, 120, 7, 23};
  Cache c;
  CHECK(shouldFetch(cfg, 1000000, c)); // Never
  c.status = FetchStatus::Ok;
  c.fetchedAt = 1000000;
  CHECK(!shouldFetch(cfg, 1000000 + 119 * 60, c));
  CHECK(shouldFetch(cfg, 1000000 + 120 * 60, c));
  CHECK(shouldFetch(cfg, 999000, c)); // fetchedAt no futuro
}

static void testFull() {
  CHECK(needFullRefresh(false, 20261204, 20261204, 0));
  CHECK(needFullRefresh(true, 20261205, 20261204, 0));
  CHECK(!needFullRefresh(true, 20261204, 20261204, 7));
  CHECK(needFullRefresh(true, 20261204, 20261204, 8));
}

static void testTimerFetch() {
  const RefreshConfig cfg = {30, 120, 7, 23};
  Cache fresh;
  fresh.status = FetchStatus::Ok;
  fresh.fetchedAt = 1000000;
  CHECK(!timerWakeShouldFetch(cfg, 1000000 + 60, fresh, true, true));        // busca recente
  CHECK(timerWakeShouldFetch(cfg, 1000000 + 120 * 60, fresh, true, true));   // fetchMinutes vencido
  CHECK(timerWakeShouldFetch(cfg, 1000000 + 60, fresh, false, true));        // relogio invalido: NTP
  CHECK(timerWakeShouldFetch(cfg, 1000000, Cache(), true, true));            // nunca buscou
  CHECK(!timerWakeShouldFetch(cfg, 1000000, Cache(), false, false));         // sem Wi-Fi/gateway
  CHECK(!timerWakeShouldFetch(cfg, 1000000 + 120 * 60, fresh, true, false));
}

static void testRest() {
  // Mesmo dia, Home na tela, 7 parciais: parcial com a chave do dia.
  RestRefresh r = restRefresh(at(14, 0), true, true, 20261204, 7, true);
  CHECK(!r.full && r.dayKey == 20261204u);
  CHECK(restRefresh(at(14, 0), true, true, 20261204, 8, true).full);   // 9a atualizacao
  CHECK(restRefresh(at(14, 0), true, true, 20261203, 0, true).full);   // primeira do dia
  CHECK(restRefresh(at(14, 0), true, false, 20261204, 0, true).full);  // moldura invalida
  CHECK(restRefresh(at(14, 0), true, true, 20261204, 0, false).full);  // vinha de outra tela
  // RTC invalido: dayKey 0; completo ate a moldura guardar fullDay 0, depois parcial.
  r = restRefresh(at(14, 0), false, true, 20261204, 0, true);
  CHECK(r.full && r.dayKey == 0u);
  r = restRefresh(at(14, 0), false, true, 0, 3, true);
  CHECK(!r.full && r.dayKey == 0u);
}

int main() {
  testDayKey();
  testWake();
  testFetch();
  testFull();
  testTimerFetch();
  testRest();
  if (failures) { std::printf("%d falha(s)\n", failures); return 1; }
  std::printf("refresh_policy_tests: OK\n");
  return 0;
}
