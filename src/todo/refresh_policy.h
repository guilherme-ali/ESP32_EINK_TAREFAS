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

// Abaixo disso o wake por timer nao liga o Wi-Fi: o pico de TX com a LiPo quase vazia
// pode derrubar a tensao (brownout) e reiniciar o aparelho em laco.
constexpr int kMinFetchBatteryPercent = 10;

// Wake por timer: busca com Wi-Fi e gateway configurados e bateria >= kMinFetchBatteryPercent
// quando a ultima busca esta velha (shouldFetch) ou o relogio e invalido (a busca tambem
// acerta a hora pelo NTP).
bool timerWakeShouldFetch(const RefreshConfig &cfg, int64_t nowEpoch, const Cache &cache, bool timeValid,
                          bool configured, int batteryPercent);

// A busca esta devida (mesmo criterio do wake por timer, sem o corte de bateria) mas a bateria
// abaixo de kMinFetchBatteryPercent a impede: a lista mostrada e velha. A tela avisa com
// "bat. baixa"; o estado vive so em memoria, nunca no cache. Bateria < 0 = desconhecida.
bool staleBecauseLowBattery(const RefreshConfig &cfg, int64_t nowEpoch, const Cache &cache, bool timeValid,
                            bool configured, int batteryPercent);

// Parciais desde o ultimo refresh completo (satura em 255): os guardados na moldura mais
// os da sessao acordada ainda nao guardados; so os da sessao se ela ja fez um completo.
uint8_t partialsSinceFull(uint8_t storedPartials, uint32_t awakePartials, bool awakeFull);

// Entradas do refresh do repouso (sono e wake por timer).
struct RestInputs {
  RtcDateTime now;
  bool timeValid;
  bool frameValid;          // moldura RTC valida (magic + CRC)
  uint32_t lastFullDay;     // fullDay da moldura
  uint8_t storedPartials;   // partials da moldura
  uint32_t awakePartials;   // parciais da sessao acordada desde a moldura ou o ultimo completo
  bool awakeFull;           // a sessao acordada fez um refresh completo depois da moldura
  bool lastScreenWasHome;   // a tela de tarefas e a ultima coisa desenhada
  bool panelAwake;          // controlador ligado e inicializado
  bool panelShowsFrame;     // painel desligado ainda mostrando a moldura (wake por timer)
};
// dayKey = 0 com RTC invalido. full quando needFullRefresh pede (com os parciais reais),
// quando a ultima tela nao era a Home ou quando o painel esta desligado sem mostrar a
// moldura (sem base parcial confiavel). partials: parciais antes deste refresh, a gravar
// na moldura antes de retainedStore.
struct RestRefresh {
  bool full;
  uint32_t dayKey;
  uint8_t partials;
};
RestRefresh restRefresh(const RestInputs &in);

} // namespace Todo
