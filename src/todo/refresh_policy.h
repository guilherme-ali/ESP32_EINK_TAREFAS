#pragma once
#include "board/rtc.h"
#include "todo/todo_store.h"
#include <stdint.h>

namespace Todo {

struct RefreshConfig {
  uint16_t refreshMinutes;
  uint16_t fetchMinutes;
  uint8_t activeStartHour;
  uint8_t activeEndHour; // exclusivo; 24 = ate a meia-noite
};

// AAAAMMDD, ex: 2026-12-04 -> 20261204.
uint32_t dayKey(const RtcDateTime &dt);

// Segundos ate o proximo wake (nunca 0). RTC invalido: refreshMinutes * 60.
// Fora da janela [start:00, end:00) o wake e o proximo start:00.
uint32_t secondsUntilNextWake(const RefreshConfig &cfg, const RtcDateTime &now, bool timeValid);

bool shouldFetch(const RefreshConfig &cfg, int64_t nowEpoch, const Cache &cache);

bool needFullRefresh(bool frameValid, uint32_t today, uint32_t lastFullDay, uint8_t partials);

// Wake por timer: busca com Wi-Fi e gateway configurados quando a ultima busca esta velha
// (shouldFetch) ou o relogio e invalido (a busca tambem acerta a hora pelo NTP).
bool timerWakeShouldFetch(const RefreshConfig &cfg, int64_t nowEpoch, const Cache &cache, bool timeValid,
                          bool configured);

// Refresh do repouso (sono e wake por timer). dayKey = 0 com RTC invalido; full quando
// needFullRefresh pede ou quando a ultima tela nao era a Home.
struct RestRefresh {
  bool full;
  uint32_t dayKey;
};
RestRefresh restRefresh(const RtcDateTime &now, bool timeValid, bool frameValid, uint32_t lastFullDay,
                        uint8_t partials, bool lastScreenWasHome);

} // namespace Todo
