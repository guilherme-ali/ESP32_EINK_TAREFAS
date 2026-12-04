#pragma once
#include "../display/epaper.h"
#include "../ui/canvas.h"
#include "../ui/menu.h"
#include "../ui/keyboard.h"
#include "../board/rtc.h"
#include "../board/buttons.h"
#include "../board/button_chord.h"
#include "../board/shtc3.h"
#include "../audio/codec.h"
#include "../audio/capture_session.h"
#include "../ui/listening_feedback.h"
#include "../net/settings.h"
#include "../net/wifi_mgr.h"
#include "../assistant/assistant_job.h"

// Maquina de estados de toda a UI interativa: tela inicial, menus,
// configuracoes, Wi-Fi e o assistente por voz. Tudo que roda so uma vez
// no boot (Wi-Fi, NTP) e o caminho do sono (deep sleep) ficam fora -
// continuam em main.cpp, que mexe direto com esp_sleep e nao faz parte
// deste loop de botoes.
class App {
public:
  App(EPaperDisplay &epd, Canvas &canvas, SettingsStore &settingsStore, AudioCodec &codec,
      WifiManager &wifiMgr, Rtc &rtc, Shtc3 &shtc3);

  // onSleepRequested e chamado quando o app decide dormir (timeout de
  // inatividade na tela inicial, ou PWR longo na tela inicial). Nao
  // retorna (entra em deep sleep) - ver enterScreensaver() em main.cpp.
  using SleepRequestFn = void (*)();
  // onConnectRequested liga o radio, escaneia e conecta na rede salva
  // mais forte por perto (bloqueante); retorna se conseguiu. Ver
  // onConnectRequested() em main.cpp (tambem sincroniza NTP quando conecta).
  using ConnectRequestFn = bool (*)();
  // onPortalRequested sobe o Access Point + portal web e bloqueia ate o
  // usuario sair (BOOT longo) ou salvar (reinicia o ESP). Usado para
  // configurar chaves e gateway, que nao cabem no teclado de 2 botoes.
  using PortalRequestFn = void (*)();
  using UiPrepareFn = bool (*)();
  void begin(SleepRequestFn onSleepRequested, ConnectRequestFn onConnectRequested,
             PortalRequestFn onPortalRequested, ConnectRequestFn onAssistantConnectRequested,
             UiPrepareFn onUiPrepare = nullptr, bool deferUi = false);
  bool prepareWakeCapture();
  bool beginFeedback(ListeningFeedback::PowerOnFn powerOn) {
    return feedback_.begin(epd_, canvas_, powerOn);
  }
  void cancelPendingCapture();
  void handleButtonOverflow();
  void redrawHome() { goHome(); markActivity(); }
  bool canSleep() const;
  bool feedbackBusy() const { return feedback_.busy(); }
  void finishFeedback() { feedback_.finish(); }
  void prepareMainUi() { ensureUi(); }

  void onButton(BtnId id, BtnAction action);

  // Dispatch stays independent from the asynchronous audio display.
  void loop();
  void diagnosticCommand(const String &command);
  bool isAudioActive() const { return capturePending_ || capture_.active() || assistantJob_.active(); }

private:
  enum class Screen {
    Home,
    RootMenu,
    Settings,
    About,
    WifiMenu,
    WifiNetworkDetail,
    WifiScanList,
    KeyboardSsid,
    KeyboardPassword,
    AssistantBusy,
    AssistantResult,
  };

  EPaperDisplay &epd_;
  Canvas &canvas_;
  SettingsStore &settingsStore_;
  AudioCodec &codec_;
  WifiManager &wifiMgr_;
  Rtc &rtc_;
  Shtc3 &shtc3_;
  AssistantJob assistantJob_;
  CaptureSession capture_;
  ListeningFeedback feedback_;
  bool feedbackRestorePending_ = false;
  bool capturePending_ = false, captureFailed_ = false;
  bool uiPrepared_ = false;
  UiPrepareFn onUiPrepare_ = nullptr;
  ButtonChord chord_;
  void ensureUi();
  Menu menu_;
  Keyboard keyboard_;

  Screen screen_ = Screen::Home;
  SleepRequestFn onSleepRequested_ = nullptr;
  ConnectRequestFn onConnectRequested_ = nullptr;
  PortalRequestFn onPortalRequested_ = nullptr;
  ConnectRequestFn onAssistantConnectRequested_ = nullptr;
  uint32_t assistantLastDrawMs_ = 0;
  AssistantJob::State assistantLastState_ = AssistantJob::State::Idle;

  int rootSel_ = 0;
  int settingsSel_ = 0;

  int wifiMenuSel_ = 0;
  int wifiDetailIndex_ = -1;
  int wifiDetailSel_ = 0;
  int wifiScanSel_ = 0;
  static constexpr int kMaxScanResults = 12;
  struct ScanResult {
    char ssid[33];
    int rssi;
  };
  ScanResult scanResults_[kMaxScanResults] = {};
  int scanCount_ = 0;
  char kbSsidBuf_[33] = "";
  char kbPassBuf_[65] = "";

  uint32_t lastActivityMs_ = 0;
  bool diagnosticAwake_ = false;

  void markActivity();

  void goHome();
  void goRootMenu();
  void goSettings();
  void goAbout();
  void goWifiMenu();

  void drawHome();
  void drawRootMenu();
  void drawSettings();
  void drawWifiMenu();
  void drawWifiNetworkDetail();
  void drawWifiScanList();

  void startAssistant();
  void serviceAssistant();
  void showAssistantNotice(const char *message);
  void probeAssistantModels(bool configure);

  bool ensureOnline(); // conecta sob demanda se ainda nao estiver (bloqueante)
  void startWifiScanFlow();

  void onButtonHome(BtnId id, BtnAction action);
  void onButtonRootMenu(BtnId id, BtnAction action);
  void onButtonSettings(BtnId id, BtnAction action);
  void onButtonAbout(BtnId id, BtnAction action);
  void onButtonWifiMenu(BtnId id, BtnAction action);
  void onButtonWifiNetworkDetail(BtnId id, BtnAction action);
  void onButtonWifiScanList(BtnId id, BtnAction action);
  void onButtonKeyboardSsid(BtnId id, BtnAction action);
  void onButtonKeyboardPassword(BtnId id, BtnAction action);
};
