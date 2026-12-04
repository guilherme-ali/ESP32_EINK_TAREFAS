#pragma once
#include <Arduino.h>

// Todas as configuracoes do dispositivo, persistidas em NVS (namespace
// "cfg"): Wi-Fi, chave Gemini, assistente, audio e intervalos de atualizacao.
struct Settings {
  // Ate 5 redes salvas (Fase D) - o dispositivo escaneia e conecta na
  // que estiver por perto, sob demanda (Sincronizar ou menu Wi-Fi), em
  // vez de manter o radio ligado o tempo todo.
  static constexpr int kMaxWifiNetworks = 5;
  char wifiSsid[kMaxWifiNetworks][33] = {};
  char wifiPass[kMaxWifiNetworks][65] = {};
  uint8_t wifiNetworkCount = 0;
  // Se estiver por perto na hora de conectar, essa rede tem prioridade
  // sobre a de sinal mais forte. "" = sem favorita (so usa sinal).
  char favoriteWifiSsid[33] = "";

  // Chave Gemini (chave NVS historica "sttApiKey") e confirmacao de projeto
  // gratuito: a camada gratuita pode usar o conteudo para melhorar produtos.
  bool geminiFreeConfirmed = false;
  char sttApiKey[128] = "";

  uint16_t screensaverTimeoutSec = 120;

  float micGainDb = 24.0f; // 0-42dB, ver es8311_mic_gain_t
  float speakerVolumePercent = 20.0f; // 0-100; 0 = mute

  bool assistantEnabled = false;
  char assistantModel[96] = "gemini-4-live"; // modelo Live gratuito (NVS vazia = padrao)
  char assistantGatewayUrl[256] = "";
  char assistantGatewayToken[129] = "";
  char assistantTimeZone[64] = "America/Sao_Paulo";

  bool showTempHumidity = true;

  // Atualizacao da tela: a cada refreshMinutes redesenha; a cada fetchMinutes
  // busca dados; so entre activeStartHour (inclusive) e activeEndHour.
  uint16_t refreshMinutes = 30;
  uint16_t fetchMinutes = 120;
  uint8_t activeStartHour = 7;
  uint8_t activeEndHour = 23;
};

class SettingsStore {
public:
  bool begin();
  Settings &get() { return settings_; }

  // Adiciona uma rede nova (se houver vaga) ou atualiza a senha se o
  // SSID ja estiver salvo. Retorna false so quando ja tem 5 redes E o
  // SSID e novo (sem vaga).
  bool saveWifiNetwork(const char *ssid, const char *pass);
  bool removeWifiNetwork(int index);
  bool saveFavoriteWifi(const char *ssid); // "" limpa a favorita
  bool saveGeminiKey(const char *apiKey); // trocar a chave zera geminiFreeConfirmed
  bool saveFreeConfirmed(bool confirmed);
  bool saveMicGain(float db);
  bool saveVolume(float percent);
  bool saveScreensaverTimeout(uint16_t seconds);
  bool saveShowTempHumidity(bool enabled);
  bool saveAssistant(bool enabled, const char *model, const char *gatewayUrl,
                     const char *gatewayToken, const char *timeZone);
  // Mesmas regras de saveAssistant/saveRefresh, sem gravar nada (portal valida tudo antes de salvar).
  static bool validateAssistant(bool enabled, const char *model, const char *gatewayUrl,
                                const char *gatewayToken, const char *timeZone);
  static bool validateRefresh(uint16_t refreshMinutes, uint16_t fetchMinutes, uint8_t startHour,
                              uint8_t endHour);
  bool saveRefresh(uint16_t refreshMinutes, uint16_t fetchMinutes, uint8_t startHour, uint8_t endHour);
  bool hasWifi() const { return settings_.wifiNetworkCount > 0; }

private:
  Settings settings_;
  void load();
};
