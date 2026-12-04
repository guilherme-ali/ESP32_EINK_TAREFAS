#include "settings.h"
#include <Preferences.h>
#include <cmath>
#if defined(ARDUINO_ARCH_ESP32)
#include <esp_system.h>
#endif

namespace {
Preferences prefs;
constexpr const char *kNamespace = "cfg";

bool persistString(const char *key, const String &value) {
  prefs.putString(key, value);
  return prefs.isKey(key) && prefs.getString(key, "") == value;
}
bool persistBool(const char *key, bool value) {
  return prefs.putBool(key, value) == 1 && prefs.getBool(key, !value) == value;
}
} // namespace

bool SettingsStore::begin() {
  if (!prefs.begin(kNamespace, false)) return false;
  load();
  return true;
}

void SettingsStore::load() {
  settings_.wifiNetworkCount = prefs.getUChar("wifiCount", 0);
  for (int i = 0; i < Settings::kMaxWifiNetworks; i++) {
    char key[12];
    snprintf(key, sizeof(key), "wifiSsid%d", i);
    prefs.getString(key, settings_.wifiSsid[i], sizeof(settings_.wifiSsid[i]));
    snprintf(key, sizeof(key), "wifiPass%d", i);
    prefs.getString(key, settings_.wifiPass[i], sizeof(settings_.wifiPass[i]));
  }
  if (settings_.wifiNetworkCount == 0) {
    // Migracao unica de versoes anteriores (Fases A-C), que so
    // guardavam uma rede sob as chaves antigas "wifiSsid"/"wifiPass".
    char oldSsid[33] = "";
    char oldPass[65] = "";
    prefs.getString("wifiSsid", oldSsid, sizeof(oldSsid));
    prefs.getString("wifiPass", oldPass, sizeof(oldPass));
    if (oldSsid[0] != '\0') {
      strncpy(settings_.wifiSsid[0], oldSsid, sizeof(settings_.wifiSsid[0]) - 1);
      strncpy(settings_.wifiPass[0], oldPass, sizeof(settings_.wifiPass[0]) - 1);
      settings_.wifiNetworkCount = 1;
      prefs.putString("wifiSsid0", settings_.wifiSsid[0]);
      prefs.putString("wifiPass0", settings_.wifiPass[0]);
      prefs.putUChar("wifiCount", 1);
    }
  }

  prefs.getString("wifiFav", settings_.favoriteWifiSsid, sizeof(settings_.favoriteWifiSsid));

  prefs.getString("sttApiKey", settings_.sttApiKey, sizeof(settings_.sttApiKey));
  String trimmedKey(settings_.sttApiKey);
  trimmedKey.trim();
  strlcpy(settings_.sttApiKey, trimmedKey.c_str(), sizeof(settings_.sttApiKey));
  settings_.geminiFreeConfirmed = prefs.getBool("freeConfirmed", false);
  settings_.screensaverTimeoutSec = prefs.getUShort("ssTimeout", 120);
  settings_.micGainDb = prefs.getFloat("micGain", 24.0f);
  // A interface ja persistia percentuais nesta chave, sem conversao de dB.
  const float volume = prefs.getFloat("volume", 20.0f);
  settings_.speakerVolumePercent = !std::isfinite(volume) ? 20.0f :
                                  volume < 0.0f ? 0.0f : volume > 100.0f ? 100.0f : volume;
  settings_.showTempHumidity = prefs.getBool("showTempHum", true);
  settings_.assistantEnabled = prefs.getBool("assistOn", false);
  char model[sizeof(settings_.assistantModel)] = "";
  prefs.getString("assistModel", model, sizeof(model));
  // Valor vazio ou fora da allowlist (ex.: modelo legado) carrega o padrao,
  // sem reescrever a NVS; o portal grava o que o usuario enviar.
  const char *normalizedModel = !strncmp(model, "models/", 7) ? model + 7 : model;
  if (!strcmp(normalizedModel, "gemini-4-live") || !strcmp(normalizedModel, "gemini-3.8-live"))
    strlcpy(settings_.assistantModel, model, sizeof(settings_.assistantModel));
  prefs.getString("assistUrl", settings_.assistantGatewayUrl, sizeof(settings_.assistantGatewayUrl));
  prefs.getString("assistToken", settings_.assistantGatewayToken, sizeof(settings_.assistantGatewayToken));
  String zone = prefs.getString("assistZone", settings_.assistantTimeZone);
  strlcpy(settings_.assistantTimeZone, zone.c_str(), sizeof(settings_.assistantTimeZone));
  settings_.refreshMinutes = prefs.getUShort("refreshMin", 30);
  settings_.fetchMinutes = prefs.getUShort("fetchMin", 120);
  settings_.activeStartHour = prefs.getUChar("activeStart", 7);
  settings_.activeEndHour = prefs.getUChar("activeEnd", 23);
  // Conjunto corrompido na NVS (0 min, inicio >= fim...) causaria laco de
  // despertar: volta aos padroes sem reescrever a NVS.
  if (!validateRefresh(settings_.refreshMinutes, settings_.fetchMinutes,
                       settings_.activeStartHour, settings_.activeEndHour)) {
    settings_.refreshMinutes = 30; settings_.fetchMinutes = 120;
    settings_.activeStartHour = 7; settings_.activeEndHour = 23;
  }
}

bool SettingsStore::saveWifiNetwork(const char *ssid, const char *pass) {
  int idx = -1;
  for (int i = 0; i < settings_.wifiNetworkCount; i++) {
    if (strcmp(settings_.wifiSsid[i], ssid) == 0) { idx = i; break; }
  }
  if (idx < 0) {
    if (settings_.wifiNetworkCount >= Settings::kMaxWifiNetworks) return false;
    idx = settings_.wifiNetworkCount++;
    prefs.putUChar("wifiCount", settings_.wifiNetworkCount);
  }

  strncpy(settings_.wifiSsid[idx], ssid, sizeof(settings_.wifiSsid[idx]) - 1);
  settings_.wifiSsid[idx][sizeof(settings_.wifiSsid[idx]) - 1] = '\0';
  strncpy(settings_.wifiPass[idx], pass, sizeof(settings_.wifiPass[idx]) - 1);
  settings_.wifiPass[idx][sizeof(settings_.wifiPass[idx]) - 1] = '\0';

  char key[12];
  snprintf(key, sizeof(key), "wifiSsid%d", idx);
  prefs.putString(key, settings_.wifiSsid[idx]);
  snprintf(key, sizeof(key), "wifiPass%d", idx);
  prefs.putString(key, settings_.wifiPass[idx]);
  return true;
}

bool SettingsStore::removeWifiNetwork(int index) {
  if (index < 0 || index >= settings_.wifiNetworkCount) return false;

  if (strcmp(settings_.wifiSsid[index], settings_.favoriteWifiSsid) == 0) {
    saveFavoriteWifi("");
  }

  for (int i = index; i < settings_.wifiNetworkCount - 1; i++) {
    strncpy(settings_.wifiSsid[i], settings_.wifiSsid[i + 1], sizeof(settings_.wifiSsid[i]));
    strncpy(settings_.wifiPass[i], settings_.wifiPass[i + 1], sizeof(settings_.wifiPass[i]));
  }
  settings_.wifiNetworkCount--;
  settings_.wifiSsid[settings_.wifiNetworkCount][0] = '\0';
  settings_.wifiPass[settings_.wifiNetworkCount][0] = '\0';

  for (int i = index; i <= settings_.wifiNetworkCount; i++) {
    char key[12];
    snprintf(key, sizeof(key), "wifiSsid%d", i);
    prefs.putString(key, settings_.wifiSsid[i]);
    snprintf(key, sizeof(key), "wifiPass%d", i);
    prefs.putString(key, settings_.wifiPass[i]);
  }
  prefs.putUChar("wifiCount", settings_.wifiNetworkCount);
  return true;
}

bool SettingsStore::saveFavoriteWifi(const char *ssid) {
  strncpy(settings_.favoriteWifiSsid, ssid, sizeof(settings_.favoriteWifiSsid) - 1);
  settings_.favoriteWifiSsid[sizeof(settings_.favoriteWifiSsid) - 1] = '\0';
  prefs.putString("wifiFav", settings_.favoriteWifiSsid);
  return true;
}

bool SettingsStore::saveGeminiKey(const char *apiKey) {
  if (!apiKey || strlen(apiKey) >= sizeof(settings_.sttApiKey)) return false;
  const String oldKey(settings_.sttApiKey);
  const bool oldConfirmed = settings_.geminiFreeConfirmed;
  const bool changed = strcmp(apiKey, settings_.sttApiKey) != 0;
  if (changed && !persistBool("freeConfirmed", false)) return false;
  const String savedKey(apiKey);
  if (!persistString("sttApiKey", savedKey)) {
    persistString("sttApiKey", oldKey);
    if (changed) persistBool("freeConfirmed", oldConfirmed);
    return false;
  }
  if (changed) settings_.geminiFreeConfirmed = false;
  strlcpy(settings_.sttApiKey, savedKey.c_str(), sizeof(settings_.sttApiKey));
  return true;
}

bool SettingsStore::saveFreeConfirmed(bool confirmed) {
  if (!persistBool("freeConfirmed", confirmed)) return false;
  settings_.geminiFreeConfirmed = confirmed;
  return true;
}

bool SettingsStore::saveMicGain(float db) {
  if (!std::isfinite(db)) return false;
  if (prefs.putFloat("micGain", db) != sizeof(float)) return false;
  settings_.micGainDb = db;
  return true;
}

bool SettingsStore::validateRefresh(uint16_t refreshMinutes, uint16_t fetchMinutes,
                                    uint8_t startHour, uint8_t endHour) {
  return refreshMinutes >= 10 && refreshMinutes <= 240 && fetchMinutes >= refreshMinutes &&
         fetchMinutes <= 1440 && startHour < endHour && endHour <= 24;
}

bool SettingsStore::saveRefresh(uint16_t refreshMinutes, uint16_t fetchMinutes,
                                uint8_t startHour, uint8_t endHour) {
  if (!validateRefresh(refreshMinutes, fetchMinutes, startHour, endHour)) return false;
  const Settings old = settings_;
  if (prefs.putUShort("refreshMin", refreshMinutes) != sizeof(uint16_t) ||
      prefs.putUShort("fetchMin", fetchMinutes) != sizeof(uint16_t) ||
      prefs.putUChar("activeStart", startHour) != sizeof(uint8_t) ||
      prefs.putUChar("activeEnd", endHour) != sizeof(uint8_t)) {
    prefs.putUShort("refreshMin", old.refreshMinutes);
    prefs.putUShort("fetchMin", old.fetchMinutes);
    prefs.putUChar("activeStart", old.activeStartHour);
    prefs.putUChar("activeEnd", old.activeEndHour);
    return false;
  }
  settings_.refreshMinutes = refreshMinutes;
  settings_.fetchMinutes = fetchMinutes;
  settings_.activeStartHour = startHour;
  settings_.activeEndHour = endHour;
  return true;
}

bool SettingsStore::saveVolume(float percent) {
  if (!std::isfinite(percent) || percent < 0.0f || percent > 100.0f) return false;
  if (prefs.putFloat("volume", percent) != sizeof(float)) return false;
  settings_.speakerVolumePercent = percent;
  return true;
}

bool SettingsStore::saveScreensaverTimeout(uint16_t seconds) {
  settings_.screensaverTimeoutSec = seconds;
  prefs.putUShort("ssTimeout", seconds);
  return true;
}

bool SettingsStore::saveShowTempHumidity(bool enabled) {
  settings_.showTempHumidity = enabled;
  prefs.putBool("showTempHum", enabled);
  return true;
}

bool SettingsStore::validateAssistant(bool enabled, const char *model, const char *url,
                                      const char *token, const char *zone) {
  if (!model || !url || !token || !zone ||
      strlen(model) >= sizeof(Settings::assistantModel) ||
      strlen(url) >= sizeof(Settings::assistantGatewayUrl) ||
      strlen(token) >= sizeof(Settings::assistantGatewayToken) ||
      !zone[0] || strlen(zone) >= sizeof(Settings::assistantTimeZone)) return false;
  const char *normalized = !strncmp(model, "models/", 7) ? model + 7 : model;
  if (model[0] && strcmp(normalized, "gemini-4-live") &&
      strcmp(normalized, "gemini-3.8-live")) return false;
  if (enabled && !model[0]) return false;
  for (const char *p = zone; *p; ++p)
    if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
          (*p >= '0' && *p <= '9') || strchr("/_+-", *p))) return false;
  if (url[0]) {
    const String endpoint(url);
    if (!endpoint.startsWith("https://script.google.com/macros/s/") ||
        !endpoint.endsWith("/exec") || endpoint.indexOf('?') >= 0 ||
        endpoint.indexOf('#') >= 0 || endpoint.indexOf('\r') >= 0 || endpoint.indexOf('\n') >= 0 ||
        strlen(token) < 32) return false;
  } else if (token[0]) return false;
  return true;
}

bool SettingsStore::saveAssistant(bool enabled, const char *model, const char *url,
                                  const char *token, const char *zone) {
  if (!validateAssistant(enabled, model, url, token, zone)) return false;
  const Settings old = settings_;
  if (!persistBool("assistOn", enabled) || !persistString("assistModel", model) ||
      !persistString("assistUrl", url) || !persistString("assistToken", token) ||
      !persistString("assistZone", zone)) {
    persistBool("assistOn", old.assistantEnabled);
    persistString("assistModel", old.assistantModel);
    persistString("assistUrl", old.assistantGatewayUrl);
    persistString("assistToken", old.assistantGatewayToken);
    persistString("assistZone", old.assistantTimeZone);
    return false;
  }
  settings_.assistantEnabled = enabled;
  strlcpy(settings_.assistantModel, model, sizeof(settings_.assistantModel));
  strlcpy(settings_.assistantGatewayUrl, url, sizeof(settings_.assistantGatewayUrl));
  strlcpy(settings_.assistantGatewayToken, token, sizeof(settings_.assistantGatewayToken));
  strlcpy(settings_.assistantTimeZone, zone, sizeof(settings_.assistantTimeZone));
  return true;
}
