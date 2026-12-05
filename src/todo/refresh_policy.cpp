#include "todo/refresh_policy.h"

namespace Todo {

namespace {
constexpr uint32_t kDay = 86400;
} // namespace

uint32_t dayKey(const RtcDateTime &dt) {
  return static_cast<uint32_t>(dt.year) * 10000u + static_cast<uint32_t>(dt.month) * 100u + dt.day;
}

uint32_t secondsUntilNextWake(const RefreshConfig &cfg, const RtcDateTime &now, bool timeValid) {
  const uint32_t refresh = static_cast<uint32_t>(cfg.refreshMinutes) * 60u;
  if (!timeValid) return refresh;

  const uint32_t start = static_cast<uint32_t>(cfg.activeStartHour) * 3600u;
  const uint32_t end = static_cast<uint32_t>(cfg.activeEndHour) * 3600u;
  const uint32_t sod = static_cast<uint32_t>(now.hour) * 3600u + static_cast<uint32_t>(now.minute) * 60u + now.second;

  auto inWindow = [&](uint32_t t) { return t >= start && t < end; };
  auto untilStart = [&]() { return (start + kDay - sod) % kDay; }; // primeiro start:00 estritamente depois de agora

  uint32_t wait;
  if (!inWindow(sod) || !inWindow((sod + refresh) % kDay)) {
    wait = untilStart();
  } else {
    wait = refresh;
  }
  return wait == 0 ? (refresh == 0 ? 1u : refresh) : wait;
}

bool shouldFetch(const RefreshConfig &cfg, int64_t nowEpoch, const Cache &cache) {
  if (cache.status == FetchStatus::Never) return true;
  if (nowEpoch < cache.fetchedAt) return true;
  return nowEpoch - cache.fetchedAt >= static_cast<int64_t>(cfg.fetchMinutes) * 60;
}

bool needFullRefresh(bool frameValid, uint32_t today, uint32_t lastFullDay, uint8_t partials) {
  return !frameValid || today != lastFullDay || partials >= 8;
}

bool timerWakeShouldFetch(const RefreshConfig &cfg, int64_t nowEpoch, const Cache &cache, bool timeValid,
                          bool configured) {
  return configured && (!timeValid || shouldFetch(cfg, nowEpoch, cache));
}

RestRefresh restRefresh(const RtcDateTime &now, bool timeValid, bool frameValid, uint32_t lastFullDay,
                        uint8_t partials, bool lastScreenWasHome) {
  RestRefresh plan;
  plan.dayKey = timeValid ? dayKey(now) : 0;
  plan.full = !lastScreenWasHome || needFullRefresh(frameValid, plan.dayKey, lastFullDay, partials);
  return plan;
}

} // namespace Todo
