#include "wifi_mgr.h"
#include <Preferences.h>
#include "board/power.h"

namespace {
String htmlValue(const char *text) {
  String value(text);
  value.replace("&", "&amp;"); value.replace("'", "&#39;");
  value.replace("\"", "&quot;"); value.replace("<", "&lt;"); value.replace(">", "&gt;");
  return value;
}
void rememberLink(const char *ssid) {
  const uint8_t *bssid = WiFi.BSSID();
  if (!bssid) return;
  char hex[13];
  snprintf(hex, sizeof(hex), "%02x%02x%02x%02x%02x%02x", bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
  Preferences prefs;
  if (!prefs.begin("wifiPerf", false)) return;
  if (prefs.getString("ssid", "") != ssid) prefs.putString("ssid", ssid);
  if (prefs.getString("bssid", "") != hex) prefs.putString("bssid", hex);
  if (prefs.getUInt("channel", 0) != static_cast<unsigned>(WiFi.channel())) prefs.putUInt("channel", WiFi.channel());
  prefs.end();
}
}

bool WifiManager::connect(SettingsStore &settings, uint32_t timeoutMs) {
  settings_ = &settings;
  const Settings &cfg = settings.get();
  if (WiFi.status() == WL_CONNECTED) {
    mode_ = Mode::Station; startServerOnce(); return true;
  }
  if (cfg.wifiNetworkCount == 0 || !timeoutMs) return false;
  // Um orçamento TOTAL, incluindo cache, scan e todas as redes candidatas.
  // scanNetworks é síncrono no SDK: max_ms_per_chan reduz seu custo, mas não
  // garante retorno no deadline. Não iniciar novas tentativas se ele expirou.
  const uint32_t connectionStarted = millis();
  auto remaining = [&]() -> uint32_t {
    uint32_t elapsed = millis() - connectionStarted;
    return elapsed >= timeoutMs ? 0 : timeoutMs - elapsed;
  };

  WiFi.mode(WIFI_STA);
  // Tenta favorita/ultima rede diretamente. O scan completo e o fallback,
  // nao um custo obrigatorio cada vez que o usuario sincroniza uma nota.
  String lastSsid, lastBssid;
  unsigned lastChannel = 0;
  Preferences prefs;
  if (prefs.begin("wifiPerf", true)) {
    lastSsid = prefs.getString("ssid", ""); lastBssid = prefs.getString("bssid", "");
    lastChannel = prefs.getUInt("channel", 0); prefs.end();
  }
  const char *preferred = cfg.favoriteWifiSsid[0] ? cfg.favoriteWifiSsid : lastSsid.c_str();
  for (int i = 0; preferred[0] && i < cfg.wifiNetworkCount && remaining(); ++i) {
    if (strcmp(cfg.wifiSsid[i], preferred)) continue;
    uint8_t bssid[6]; bool pinned = lastSsid == preferred && lastBssid.length() == 12 && lastChannel >= 1 && lastChannel <= 14;
    if (pinned) {
      for (unsigned byte = 0; byte < 6; ++byte) {
        char pair[3] = {lastBssid[byte * 2], lastBssid[byte * 2 + 1], 0};
        if (!isxdigit(static_cast<unsigned char>(pair[0])) || !isxdigit(static_cast<unsigned char>(pair[1]))) { pinned = false; break; }
        bssid[byte] = static_cast<uint8_t>(strtoul(pair, nullptr, 16));
      }
    }
    Serial.printf("[Wi-Fi] Tentativa direta: '%s'%s\n", preferred, pinned ? " (canal/BSSID em cache)" : "");
    WiFi.begin(cfg.wifiSsid[i], cfg.wifiPass[i], pinned ? lastChannel : 0, pinned ? bssid : nullptr);
    // Reserva orçamento para scan e as outras redes, inclusive com favorita.
    uint32_t started = millis();
    uint32_t directTimeout = min(remaining() / (cfg.wifiNetworkCount + 1), uint32_t(6000));
    while (WiFi.status() != WL_CONNECTED && millis() - started < directTimeout && remaining())
      delay(min(uint32_t(50), min(remaining(), uint32_t(directTimeout - (millis() - started)))));
    if (WiFi.status() == WL_CONNECTED) {
      mode_ = Mode::Station; rememberLink(cfg.wifiSsid[i]); startServerOnce();
      Serial.printf("[Wi-Fi] Conexao direta pronta: %s\n", WiFi.localIP().toString().c_str());
      return true;
    }
    WiFi.disconnect(false); break;
  }
  if (!remaining()) return false;
  int found = WiFi.scanNetworks(false, false, false, 100);

  // Encontra todas as redes salvas visiveis e seus melhores sinais.
  struct VisibleSaved {
    int configIdx;
    int rssi;
    bool isFavorite;
  };
  VisibleSaved candidates[Settings::kMaxWifiNetworks];
  int candidateCount = 0;

  for (int i = 0; i < cfg.wifiNetworkCount; i++) {
    int bestRssi = -1000;
    bool visible = false;
    for (int j = 0; j < found; j++) {
      if (WiFi.SSID(j) == cfg.wifiSsid[i]) {
        visible = true;
        if (WiFi.RSSI(j) > bestRssi) bestRssi = WiFi.RSSI(j);
      }
    }
    if (visible) {
      bool isFav = (cfg.favoriteWifiSsid[0] != '\0' &&
                    strcmp(cfg.wifiSsid[i], cfg.favoriteWifiSsid) == 0);
      candidates[candidateCount++] = {i, bestRssi, isFav};
    }
  }
  WiFi.scanDelete();

  if (candidateCount == 0) {
    Serial.println("[Wi-Fi] Nenhuma rede salva por perto.");
    // Não desligar a interface global: pode haver sockets de outro cliente.
    mode_ = Mode::Off;
    return false;
  }

  // Ordena: favorita primeiro; depois por sinal (RSSI) decrescente.
  for (int i = 0; i < candidateCount - 1; i++) {
    for (int j = i + 1; j < candidateCount; j++) {
      bool swap = false;
      if (!candidates[i].isFavorite && candidates[j].isFavorite) {
        swap = true;
      } else if (candidates[i].isFavorite == candidates[j].isFavorite &&
                 candidates[j].rssi > candidates[i].rssi) {
        swap = true;
      }
      if (swap) {
        VisibleSaved tmp = candidates[i];
        candidates[i] = candidates[j];
        candidates[j] = tmp;
      }
    }
  }

  // Tenta cada rede visivel em ordem de preferencia.
  for (int c = 0; c < candidateCount && remaining(); c++) {
    int idx = candidates[c].configIdx;
    Serial.printf("[Wi-Fi] Conectando a '%s'%s (RSSI %d)...\n",
                  cfg.wifiSsid[idx], candidates[c].isFavorite ? " (favorita)" : "",
                  candidates[c].rssi);

    WiFi.disconnect(false);
    WiFi.begin(cfg.wifiSsid[idx], cfg.wifiPass[idx]);

    uint32_t start = millis();
    uint32_t attemptBudget = remaining() / static_cast<uint32_t>(candidateCount - c);
    while (WiFi.status() != WL_CONNECTED && millis() - start < attemptBudget && remaining()) {
      delay(min(uint32_t(50), min(remaining(), uint32_t(attemptBudget - (millis() - start)))));
    }

    if (WiFi.status() == WL_CONNECTED) {
      mode_ = Mode::Station;
      rememberLink(cfg.wifiSsid[idx]);
      Serial.printf("[Wi-Fi] Conectado a '%s': %s\n", cfg.wifiSsid[idx],
                    WiFi.localIP().toString().c_str());
      startServerOnce();
      return true;
    }
    Serial.printf("[Wi-Fi] Falha ao conectar em '%s'.\n", cfg.wifiSsid[idx]);
  }

  Serial.println("[Wi-Fi] Nenhuma rede conectou.");
  WiFi.disconnect(false); // STA permanece ligada; nenhuma mudança global de rádio
  mode_ = Mode::Off;
  return false;
}

void WifiManager::disconnect() {
  if (serverStarted_) { server_.stop(); serverStarted_ = false; }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  mode_ = Mode::Off;
  Serial.println("Wi-Fi desligado.");
}

void WifiManager::startApPortal(SettingsStore &settings) {
  settings_ = &settings;

  uint8_t mac[6];
  WiFi.macAddress(mac);
  char name[24];
  snprintf(name, sizeof(name), "Tarefas-%02X%02X", mac[4], mac[5]);
  apName_ = name;

  WiFi.mode(WIFI_AP);
  WiFi.softAP(apName_.c_str());

  mode_ = Mode::ApPortal;
  Serial.printf("Portal AP '%s' em %s\n", apName_.c_str(), WiFi.softAPIP().toString().c_str());
  startServerOnce();
}

void WifiManager::startServerOnce() {
  if (serverStarted_) return;
  if (!routesRegistered_) {
  server_.on("/", HTTP_GET, [this]() { handleRoot(); });
  server_.on("/save", HTTP_POST, [this]() { handleSave(); });
  routesRegistered_ = true;
  }
  server_.begin();
  serverStarted_ = true;
}

int WifiManager::scan() {
  if (mode_ == Mode::Off) WiFi.mode(WIFI_STA);
  return WiFi.scanNetworks();
}

String WifiManager::scanSsid(int i) const { return WiFi.SSID(i); }
int WifiManager::scanRssi(int i) const { return WiFi.RSSI(i); }

void WifiManager::handleRoot() {
  const Settings &cfg = settings_->get();

  String html;
  html.reserve(4096);
  html += F("<!DOCTYPE html><html><head><meta charset='utf-8'>"
             "<meta name='viewport' content='width=device-width,initial-scale=1'>"
             "<title>Painel de Tarefas - Config</title><style>"
             "body{font-family:sans-serif;max-width:380px;margin:24px auto;padding:0 12px}"
             "input{width:100%;padding:8px;margin:6px 0 14px;box-sizing:border-box}"
             "button{width:100%;padding:10px;background:#222;color:#fff;border:0;border-radius:4px}"
             "h3{margin-top:28px;border-top:1px solid #ccc;padding-top:12px}"
             "ul{padding-left:18px;margin:4px 0}"
             "</style></head><body><form action='/save' method='POST'>");

  html += F("<h2>Configurar dispositivo</h2><h3>Wi-Fi</h3>");
  if (cfg.wifiNetworkCount > 0) {
    html += F("<p>Redes salvas:</p><ul>");
    for (int i = 0; i < cfg.wifiNetworkCount; i++) {
      html += "<li>" + String(cfg.wifiSsid[i]) + "</li>";
    }
    html += F("</ul>");
  } else {
    html += F("<p>Nenhuma rede salva ainda.</p>");
  }
  html += F("<label>Adicionar/atualizar rede (SSID)</label><input name='ssid'>"
             "<label>Senha (deixe em branco p/ manter, se ja existir)</label>"
             "<input name='pass' type='password'>");

  html += F("<input type='hidden' name='connectivity_form' value='1'>"
            "<h3>Gemini</h3>"
            "<label>Chave Gemini (deixe em branco p/ manter)</label>"
            "<input name='gemini_key' type='password'>"
            "<label><input style='width:auto' type='checkbox' name='free_confirmed' value='1'");
  if (cfg.geminiFreeConfirmed) html += F(" checked");
  html += F("> Confirmo que esta chave pertence a projeto gratuito, sem faturamento pago. "
            "Na camada gratuita, o Google pode usar o conteúdo para melhorar os produtos.</label>");

  html += F("<h3>Assistente por voz</h3><label><input style='width:auto' type='checkbox' name='assistant_on' value='1'");
  if (cfg.assistantEnabled) html += F(" checked");
  html += F("> Habilitar BOOT segurado para falar</label><label>Modelo Live gratuito</label>"
            "<input name='assistant_model' placeholder='gemini-4-live' value='");
  html += htmlValue(cfg.assistantModel);
  html += F("'><p>Permitidos: gemini-4-live (padrão) e gemini-3.8-live. Sem fallback pago.</p>"
            "<label>Gateway Apps Script (/exec, opcional)</label><input name='assistant_gateway' value='");
  html += htmlValue(cfg.assistantGatewayUrl);
  html += F("'><label>Token do gateway (32-128 caracteres; vazio mantem)</label>"
            "<input name='assistant_token' type='password'><label>Fuso IANA</label>"
            "<input name='assistant_zone' value='");
  html += htmlValue(cfg.assistantTimeZone);
  html += F("'>");

  html += F("<h3>Atualização da tela</h3>"
            "<label>Atualizar a tela a cada (minutos, 10-240)</label>"
            "<input name='refresh_min' type='number' min='10' max='240' value='");
  html += String(cfg.refreshMinutes);
  html += F("'><label>Buscar dados a cada (minutos, até 1440)</label>"
            "<input name='fetch_min' type='number' min='10' max='1440' value='");
  html += String(cfg.fetchMinutes);
  html += F("'><label>Início do horário ativo (hora, 0-23)</label>"
            "<input name='active_start' type='number' min='0' max='23' value='");
  html += String(cfg.activeStartHour);
  html += F("'><label>Fim do horário ativo (hora, 1-24)</label>"
            "<input name='active_end' type='number' min='1' max='24' value='");
  html += String(cfg.activeEndHour);
  html += F("'><button type='submit'>Salvar</button></form></body></html>");

  server_.send(200, "text/html", html);
}

// Le um inteiro decimal puro; campo ausente ou vazio devolve o padrao.
static bool parseUintArg(const String &text, long fallback, long &out) {
  if (!text.length()) { out = fallback; return true; }
  if (text.length() > 5) return false;
  for (size_t i = 0; i < text.length(); i++)
    if (text[i] < '0' || text[i] > '9') return false;
  out = text.toInt();
  return true;
}

void WifiManager::handleSave() {
  String ssid = server_.arg("ssid");
  String pass = server_.arg("pass");
  String geminiKey = server_.arg("gemini_key");
  geminiKey.trim();

  Settings &cfg = settings_->get();
  long refresh = cfg.refreshMinutes, fetch = cfg.fetchMinutes;
  long start = cfg.activeStartHour, end = cfg.activeEndHour;
  String gatewayArg = server_.arg("assistant_gateway");
  String tokenArg = server_.arg("assistant_token");
  if (server_.hasArg("connectivity_form")) {
    if (!parseUintArg(server_.arg("refresh_min"), refresh, refresh) ||
        !parseUintArg(server_.arg("fetch_min"), fetch, fetch) ||
        !parseUintArg(server_.arg("active_start"), start, start) ||
        !parseUintArg(server_.arg("active_end"), end, end) ||
        refresh > 65535 || fetch > 65535 || start > 255 || end > 255 ||
        !SettingsStore::validateRefresh((uint16_t)refresh, (uint16_t)fetch, (uint8_t)start, (uint8_t)end)) {
      server_.send(400, "text/plain",
                   "Atualizacao invalida: tela 10-240 min, busca entre a tela e 1440 min, "
                   "inicio menor que o fim (0-24).");
      return;
    }
    if (!gatewayArg.length()) tokenArg = "";
    else if (!tokenArg.length()) tokenArg = cfg.assistantGatewayToken;
    if (!SettingsStore::validateAssistant(server_.hasArg("assistant_on"), server_.arg("assistant_model").c_str(),
                                          gatewayArg.c_str(), tokenArg.c_str(),
                                          server_.arg("assistant_zone").c_str())) {
      server_.send(400, "text/plain",
                   "Assistente invalido: confira modelo, gateway (/exec), token (32-128) e fuso.");
      return;
    }
  }
  if (ssid.length() > 0) {
    String finalPass = pass;
    if (finalPass.length() == 0) {
      for (int i = 0; i < cfg.wifiNetworkCount; i++) {
        if (ssid == cfg.wifiSsid[i]) {
          finalPass = cfg.wifiPass[i];
          break;
        }
      }
    }
    settings_->saveWifiNetwork(ssid.c_str(), finalPass.c_str());
  }
  bool ok = true;
  if (geminiKey.length() > 0) ok = settings_->saveGeminiKey(geminiKey.c_str());
  if (server_.hasArg("connectivity_form")) {
    ok = settings_->saveFreeConfirmed(server_.hasArg("free_confirmed")) && ok;
    ok = settings_->saveAssistant(server_.hasArg("assistant_on"), server_.arg("assistant_model").c_str(),
                                  gatewayArg.c_str(), tokenArg.c_str(), server_.arg("assistant_zone").c_str()) && ok;
    ok = settings_->saveRefresh((uint16_t)refresh, (uint16_t)fetch, (uint8_t)start, (uint8_t)end) && ok;
  }
  if (!ok) { server_.send(400, "text/plain", "Configuracao invalida ou nao foi possivel salvar."); return; }

  server_.send(200, "text/html",
               "<html><body><h3>Salvo. Reiniciando...</h3></body></html>");
  delay(1000);
  BoardPower::restartHoldingRails();
}

void WifiManager::loop() {
  if (serverStarted_) server_.handleClient();
}

String WifiManager::statusLine() const {
  if (mode_ == Mode::Station && WiFi.status() == WL_CONNECTED) {
    return WiFi.localIP().toString();
  }
  if (mode_ == Mode::ApPortal) {
    return apName_ + " " + WiFi.softAPIP().toString();
  }
  return "desligado";
}
