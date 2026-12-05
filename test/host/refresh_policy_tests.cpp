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
  CHECK(!timerWakeShouldFetch(cfg, 1000000 + 60, fresh, true, true, 80));        // busca recente
  CHECK(timerWakeShouldFetch(cfg, 1000000 + 120 * 60, fresh, true, true, 80));   // fetchMinutes vencido
  CHECK(timerWakeShouldFetch(cfg, 1000000 + 60, fresh, false, true, 80));        // relogio invalido: NTP
  CHECK(timerWakeShouldFetch(cfg, 1000000, Cache(), true, true, 80));            // nunca buscou
  CHECK(!timerWakeShouldFetch(cfg, 1000000, Cache(), false, false, 80));         // sem Wi-Fi/gateway
  CHECK(!timerWakeShouldFetch(cfg, 1000000 + 120 * 60, fresh, true, false, 80));
  // Bateria baixa: sem Wi-Fi no wake por timer, nem vencida, nem com relogio invalido.
  CHECK(kMinFetchBatteryPercent == 10);
  CHECK(!timerWakeShouldFetch(cfg, 1000000 + 120 * 60, fresh, true, true, 9));
  CHECK(!timerWakeShouldFetch(cfg, 1000000, Cache(), false, true, 0));
  CHECK(timerWakeShouldFetch(cfg, 1000000 + 120 * 60, fresh, true, true, 10));
}

static void testStaleLowBattery() {
  const RefreshConfig cfg = {30, 120, 7, 23};
  Cache fresh;
  fresh.status = FetchStatus::Ok;
  fresh.fetchedAt = 1000000;
  const int64_t due = 1000000 + 120 * 60;
  CHECK(staleBecauseLowBattery(cfg, due, fresh, true, true, 9));          // vencida e bateria < 10
  CHECK(staleBecauseLowBattery(cfg, due, fresh, true, true, 0));
  CHECK(!staleBecauseLowBattery(cfg, due, fresh, true, true, 10));        // bateria no limite: busca normal
  CHECK(!staleBecauseLowBattery(cfg, 1000000 + 60, fresh, true, true, 9)); // busca em dia
  CHECK(staleBecauseLowBattery(cfg, 1000000, Cache(), true, true, 9));    // nunca buscou
  CHECK(staleBecauseLowBattery(cfg, 1000000 + 60, fresh, false, true, 9)); // relogio invalido: busca devida
  CHECK(!staleBecauseLowBattery(cfg, due, fresh, true, false, 9));        // sem Wi-Fi/gateway
  CHECK(!staleBecauseLowBattery(cfg, due, fresh, true, true, -1));        // bateria desconhecida
  // Coerente com o wake: bateria baixa e busca devida e o caso em que ele pula a rede.
  CHECK(!timerWakeShouldFetch(cfg, due, fresh, true, true, 9));
}

static void testPartialsSinceFull() {
  CHECK(partialsSinceFull(3, 0, false) == 3);
  CHECK(partialsSinceFull(3, 4, false) == 7);     // moldura + sessao acordada
  CHECK(partialsSinceFull(3, 4, true) == 4);      // a sessao ja fez um completo
  CHECK(partialsSinceFull(250, 10, false) == 255); // satura
  CHECK(partialsSinceFull(0, 100000, true) == 255);
}

// Home na tela, painel acordado, moldura valida de hoje, sem parciais.
static RestInputs restBase() {
  RestInputs in = {};
  in.now = at(14, 0);
  in.timeValid = true;
  in.frameValid = true;
  in.lastFullDay = 20261204;
  in.storedPartials = 0;
  in.awakePartials = 0;
  in.awakeFull = false;
  in.lastScreenWasHome = true;
  in.panelAwake = true;
  in.panelShowsFrame = false;
  return in;
}

static void testRest() {
  // Mesmo dia, Home na tela, 7 parciais: parcial com a chave do dia.
  RestInputs in = restBase();
  in.storedPartials = 7;
  RestRefresh r = restRefresh(in);
  CHECK(!r.full && r.dayKey == 20261204u && r.partials == 7);
  in.storedPartials = 8;
  CHECK(restRefresh(in).full);                                   // 9a atualizacao
  in = restBase();
  in.lastFullDay = 20261203;
  CHECK(restRefresh(in).full);                                   // primeira do dia
  in = restBase();
  in.frameValid = false;
  CHECK(restRefresh(in).full);                                   // moldura invalida
  in = restBase();
  in.lastScreenWasHome = false;
  CHECK(restRefresh(in).full);                                   // vinha de outra tela
  // RTC invalido: dayKey 0; completo ate a moldura guardar fullDay 0, depois parcial.
  in = restBase();
  in.timeValid = false;
  r = restRefresh(in);
  CHECK(r.full && r.dayKey == 0u);
  in.lastFullDay = 0;
  in.storedPartials = 3;
  r = restRefresh(in);
  CHECK(!r.full && r.dayKey == 0u);

  // Parciais da sessao acordada (BOOT na Home, menus) entram na conta.
  in = restBase();
  in.storedPartials = 5;
  in.awakePartials = 2;
  r = restRefresh(in);
  CHECK(!r.full && r.partials == 7);
  in.awakePartials = 3;
  r = restRefresh(in);
  CHECK(r.full && r.partials == 8);                              // 5 + 3: completo
  // A sessao fez um completo (ex.: tela "Ouvindo"): os parciais antigos nao contam mais.
  in.awakeFull = true;
  r = restRefresh(in);
  CHECK(!r.full && r.partials == 3);

  // Painel: acordado -> parcial; desligado mostrando a moldura (timer) -> parcial;
  // desligado sem a moldura na tela -> completo, mesmo com tudo o mais permitindo parcial.
  in = restBase();
  in.panelAwake = false;
  in.panelShowsFrame = true;
  CHECK(!restRefresh(in).full);
  in.panelShowsFrame = false;
  CHECK(restRefresh(in).full);
  in.panelAwake = true;
  CHECK(!restRefresh(in).full);
}

int main() {
  testDayKey();
  testWake();
  testFetch();
  testFull();
  testTimerFetch();
  testStaleLowBattery();
  testPartialsSinceFull();
  testRest();
  if (failures) { std::printf("%d falha(s)\n", failures); return 1; }
  std::printf("refresh_policy_tests: OK\n");
  return 0;
}
