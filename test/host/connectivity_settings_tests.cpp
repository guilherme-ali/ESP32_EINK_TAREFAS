#include "../../src/net/settings.h"
#include <Preferences.h>
#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>

int main() {
  unsigned passed = 0;
  Host::resetNvs();
  SettingsStore first;
  assert(first.begin());
  assert(!first.get().assistantEnabled);
  assert(!strcmp(first.get().assistantModel, "gemini-4-live"));
  assert(first.get().refreshMinutes == 30 && first.get().fetchMinutes == 120);
  assert(first.get().activeStartHour == 7 && first.get().activeEndHour == 23);
  ++passed;
  Host::rebootNvs();
  SettingsStore restarted;
  assert(restarted.begin());
  const char *url = "https://script.google.com/macros/s/deployment_123/exec";
  const std::string token(64, 's');
  assert(restarted.saveAssistant(true, "gemini-4-live", url, token.c_str(), "America/Sao_Paulo"));
  Host::rebootNvs();
  SettingsStore stored;
  assert(stored.begin() && stored.get().assistantEnabled);
  assert(!strcmp(stored.get().assistantGatewayToken, token.c_str()));
  assert(!strcmp(stored.get().assistantTimeZone, "America/Sao_Paulo"));
  ++passed;
  for (const char *bad : {"gemini-2.5-pro", "gemini-3.8-live\r\nHost:evil", ""})
    assert(!stored.saveAssistant(true, bad, url, token.c_str(), "America/Sao_Paulo"));
  for (const char *bad : {"http://script.google.com/macros/s/d/exec", "https://evil.example/exec",
                         "https://script.google.com/macros/s/d/exec?token=x"})
    assert(!stored.saveAssistant(true, "gemini-4-live", bad, token.c_str(), "America/Sao_Paulo"));
  assert(!stored.saveAssistant(true, "gemini-4-live", url, "short", "America/Sao_Paulo"));
  assert(!stored.saveAssistant(true, "gemini-4-live", url, token.c_str(), "America/Sao Paulo"));
  ++passed;
  Host::failPuts.insert("cfg/assistZone");
  assert(!stored.saveAssistant(false, "gemini-3.8-live", "", "", "UTC"));
  assert(stored.get().assistantEnabled && !strcmp(stored.get().assistantGatewayUrl, url));
  assert(std::get<std::string>(Host::nvs["cfg"]["assistModel"]) == "gemini-4-live");
  assert(std::get<std::string>(Host::nvs["cfg"]["assistToken"]) == token);
  Host::failPuts.clear();
  ++passed;
  assert(stored.saveAssistant(false, "", "", "", "America/Sao_Paulo"));
  assert(!stored.get().assistantEnabled && !stored.get().assistantGatewayToken[0]);
  ++passed;

  Host::resetNvs();
  SettingsStore defaults;
  assert(defaults.get().speakerVolumePercent == 20.0f);
  assert(defaults.begin());
  assert(defaults.get().speakerVolumePercent == 20.0f);
  assert(Host::nvs["cfg"].count("volume") == 0);
  ++passed;

  for (float percent : {20.0f, 40.0f, 100.0f, 0.0f}) {
    assert(defaults.saveVolume(percent));
    assert(defaults.get().speakerVolumePercent == percent);
    assert(std::get<float>(Host::nvs["cfg"]["volume"]) == percent);
    Host::rebootNvs();
    SettingsStore rebooted;
    assert(rebooted.begin());
    assert(rebooted.get().speakerVolumePercent == percent);
  }
  ++passed;

  Host::resetNvs();
  Host::seedNvs("volume", 40.0f);
  SettingsStore legacy;
  assert(legacy.begin());
  assert(legacy.get().speakerVolumePercent == 40.0f);
  assert(std::get<float>(Host::nvs["cfg"]["volume"]) == 40.0f);
  ++passed;

  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float infinity = std::numeric_limits<float>::infinity();
  const auto persisted = Host::nvs;
  for (float invalid : {-1.0f, 100.01f, nan, infinity, -infinity}) {
    assert(!legacy.saveVolume(invalid));
    assert(legacy.get().speakerVolumePercent == 40.0f);
    assert(Host::nvs == persisted);
  }
  Host::rebootNvs();
  SettingsStore afterInvalid;
  assert(afterInvalid.begin());
  assert(afterInvalid.get().speakerVolumePercent == 40.0f);
  ++passed;

  Host::failPuts.insert("cfg/volume");
  assert(!afterInvalid.saveVolume(20.0f));
  assert(afterInvalid.get().speakerVolumePercent == 40.0f);
  assert(Host::nvs == persisted);
  Host::failPuts.clear();
  Host::rebootNvs();
  SettingsStore afterFailure;
  assert(afterFailure.begin());
  assert(afterFailure.get().speakerVolumePercent == 40.0f);
  assert(afterFailure.saveVolume(20.0f));
  assert(afterFailure.get().speakerVolumePercent == 20.0f);
  assert(std::get<float>(Host::nvs["cfg"]["volume"]) == 20.0f);
  ++passed;

  const struct { float raw; float expected; } corrupt[] = {
    {nan, 20.0f}, {infinity, 20.0f}, {-infinity, 20.0f},
    {101.0f, 100.0f}, {-1.0f, 0.0f}
  };
  for (const auto &test : corrupt) {
    Host::resetNvs();
    Host::seedNvs("volume", test.raw);
    SettingsStore sanitized;
    assert(sanitized.begin());
    assert(std::isfinite(sanitized.get().speakerVolumePercent));
    assert(sanitized.get().speakerVolumePercent == test.expected);
    const float raw = std::get<float>(Host::nvs["cfg"]["volume"]);
    assert(std::isnan(test.raw) ? std::isnan(raw) : raw == test.raw);
  }
  ++passed;
  {
    Host::resetNvs();
    SettingsStore m;
    assert(m.begin());
    assert(m.saveAssistant(true, "gemini-4-live", url, token.c_str(), "America/Sao_Paulo"));
    assert(m.saveAssistant(true, "models/gemini-3.8-live", url, token.c_str(), "America/Sao_Paulo"));
    assert(!m.saveAssistant(true, "gemini-3.1-flash-live-preview", url, token.c_str(), "America/Sao_Paulo"));
    assert(m.saveRefresh(30, 120, 7, 23) && m.get().fetchMinutes == 120);
    assert(m.saveRefresh(10, 10, 0, 24) && m.saveRefresh(240, 1440, 0, 1));
    assert(!m.saveRefresh(5, 120, 7, 23) && !m.saveRefresh(241, 1440, 7, 23));
    assert(!m.saveRefresh(60, 30, 7, 23) && !m.saveRefresh(30, 1441, 7, 23));
    assert(!m.saveRefresh(30, 120, 23, 7) && !m.saveRefresh(30, 120, 7, 25) && !m.saveRefresh(30, 120, 7, 7));
    assert(m.get().refreshMinutes == 240 && m.get().activeEndHour == 1);
    assert(m.saveRefresh(45, 90, 6, 22));
    assert(std::get<uint16_t>(Host::nvs["cfg"]["refreshMin"]) == 45);
    assert(std::get<uint16_t>(Host::nvs["cfg"]["fetchMin"]) == 90);
    assert(std::get<uint8_t>(Host::nvs["cfg"]["activeStart"]) == 6);
    assert(std::get<uint8_t>(Host::nvs["cfg"]["activeEnd"]) == 22);
    Host::rebootNvs();
    SettingsStore r;
    assert(r.begin() && r.get().refreshMinutes == 45 && r.get().activeEndHour == 22);
    assert(m.saveFreeConfirmed(true) && m.get().geminiFreeConfirmed);
    assert(std::get<uint8_t>(Host::nvs["cfg"]["freeConfirmed"]) == 1);
    assert(m.saveGeminiKey("outra") && !m.get().geminiFreeConfirmed);
    assert(!strcmp(m.get().sttApiKey, "outra"));
    assert(std::get<std::string>(Host::nvs["cfg"]["sttApiKey"]) == "outra");
    assert(std::get<uint8_t>(Host::nvs["cfg"]["freeConfirmed"]) == 0);
    assert(m.saveMicGain(12.0f) && m.get().micGainDb == 12.0f);
    assert(std::get<float>(Host::nvs["cfg"]["micGain"]) == 12.0f);
    ++passed;
  }
  {
    const struct { const char *stored; const char *expected; } models[] = {
      {"gemini-3.1-flash-live-preview", "gemini-4-live"}, {"gemini-3.8-live", "gemini-3.8-live"},
      {"", "gemini-4-live"}, {"gemini-4-live", "gemini-4-live"}, {"outro-modelo", "gemini-4-live"}};
    for (const auto &c : models) {
      Host::resetNvs();
      Host::seedNvs("assistModel", std::string(c.stored));
      SettingsStore loaded;
      assert(loaded.begin());
      assert(!strcmp(loaded.get().assistantModel, c.expected));
      assert(std::get<std::string>(Host::nvs["cfg"]["assistModel"]) == c.stored);
    }
    Host::resetNvs();
    SettingsStore b;
    assert(b.begin());
    assert(!b.saveRefresh(9, 120, 7, 23) && !b.saveRefresh(241, 1440, 7, 23));
    assert(b.saveRefresh(10, 120, 7, 23) && b.saveRefresh(240, 240, 7, 23));
    assert(!b.saveRefresh(60, 59, 7, 23) && !b.saveRefresh(30, 1441, 7, 23));
    assert(!b.saveRefresh(30, 120, 8, 8) && !b.saveRefresh(30, 120, 9, 8) && !b.saveRefresh(30, 120, 7, 25));
    assert(b.get().refreshMinutes == 240);
    ++passed;
  }
  {
    const char *zone = "America/Sao_Paulo";
    assert(SettingsStore::validateAssistant(true, "gemini-4-live", url, token.c_str(), zone));
    assert(SettingsStore::validateAssistant(false, "", "", "", zone));
    assert(!SettingsStore::validateAssistant(true, "gemini-3.1-flash-live-preview", url, token.c_str(), zone));
    assert(!SettingsStore::validateAssistant(true, "", url, token.c_str(), zone));
    assert(!SettingsStore::validateAssistant(true, "gemini-4-live", "http://x/exec", token.c_str(), zone));
    assert(!SettingsStore::validateAssistant(true, "gemini-4-live", url, "short", zone));
    assert(!SettingsStore::validateAssistant(true, "gemini-4-live", "", token.c_str(), zone));
    assert(!SettingsStore::validateAssistant(true, "gemini-4-live", url, token.c_str(), "America/Sao Paulo"));
    assert(!SettingsStore::validateAssistant(true, "gemini-4-live", url, token.c_str(), ""));
    const struct { uint16_t r, f; uint8_t s, e; } corrupt[] = {
      {0, 120, 7, 23}, {30, 20, 7, 23}, {30, 120, 23, 7}, {30, 120, 7, 25}, {300, 400, 7, 23}, {30, 2000, 7, 23}};
    for (const auto &c : corrupt) {
      Host::resetNvs();
      Host::seedNvs("refreshMin", c.r); Host::seedNvs("fetchMin", c.f);
      Host::seedNvs("activeStart", c.s); Host::seedNvs("activeEnd", c.e);
      SettingsStore l;
      assert(l.begin());
      assert(l.get().refreshMinutes == 30 && l.get().fetchMinutes == 120);
      assert(l.get().activeStartHour == 7 && l.get().activeEndHour == 23);
      assert(std::get<uint16_t>(Host::nvs["cfg"]["refreshMin"]) == c.r);
    }
    Host::resetNvs();
    Host::seedNvs("refreshMin", uint16_t(60)); Host::seedNvs("fetchMin", uint16_t(180));
    Host::seedNvs("activeStart", uint8_t(6)); Host::seedNvs("activeEnd", uint8_t(22));
    SettingsStore ok;
    assert(ok.begin() && ok.get().refreshMinutes == 60 && ok.get().activeEndHour == 22);
    ++passed;
  }
  std::cout << "Connectivity settings: " << passed << "/14 grupos OK\n";
}
