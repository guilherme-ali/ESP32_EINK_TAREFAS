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

} // namespace Todo
