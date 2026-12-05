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
#include "../todo/todo_store.h"
#include "../todo/todo_job.h"
#include "../todo/edit_controller.h"
#include <string>

// Maquina de estados de toda a UI interativa: tela de tarefas (Home), menus,
// configuracoes, Wi-Fi, o assistente por voz e o TodoJob (rede em segundo
// plano). Tudo que roda so uma vez no boot (Wi-Fi, NTP), o wake por timer e o
// caminho do sono (deep sleep) ficam fora - continuam em main.cpp, que mexe
// direto com esp_sleep e nao faz parte deste loop de botoes.
class App {
public:
  App(EPaperDisplay &epd, Canvas &canvas, SettingsStore &settingsStore, AudioCodec &codec,
      WifiManager &wifiMgr, Rtc &rtc, Shtc3 &shtc3);

  // onSleepRequested e chamado quando o app decide dormir (timeout de
  // inatividade em qualquer tela). Prepara o sono e volta; o deep sleep
  // acontece no loop de main.cpp - ver enterScreensaver().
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
  // Carrega o cache da lista (LittleFS ja montado por main.cpp) e desenha a Home.
  void begin(SleepRequestFn onSleepRequested, ConnectRequestFn onConnectRequested,
             PortalRequestFn onPortalRequested, ConnectRequestFn onAssistantConnectRequested,
             UiPrepareFn onUiPrepare = nullptr, bool deferUi = false);
  // Connect do TodoJob: roda na tarefa do job (core 0); deve esperar por polling/delay,
  // nunca bloquear sem prazo. Chamar antes de begin().
  void setTodoConnect(ConnectRequestFn onTodoConnect) { onTodoConnect_ = onTodoConnect; }
  bool prepareWakeCapture();
  bool beginFeedback(ListeningFeedback::PowerOnFn powerOn) {
    return feedback_.begin(epd_, canvas_, powerOn);
  }
  void cancelPendingCapture();
  void handleButtonOverflow();
  void redrawHome() { goHome(); markActivity(); }
  // Falso com audio, feedback ou TodoJob em andamento (inclui resultado ainda nao retirado).
  // Um TodoJob ativo ha mais de kTodoJobLimitMs (rede travada) deixa de impedir o sono.
  bool canSleep() const;
  bool feedbackBusy() const { return feedback_.busy(); }
  void finishFeedback() { feedback_.finish(); }
  void prepareMainUi() { ensureUi(); }

  void onButton(BtnId id, BtnAction action);

  // Rede da lista em segundo plano. Falso se ja ha um job, se Wi-Fi/gateway nao estao
  // configurados ou se o TodoJob recusou. Enquanto roda, a Home mostra "atualizando...".
  bool startTodoJob(Todo::TodoJob::Kind kind, const std::string &text = std::string(),
                    const char *section = nullptr);
  bool todoBusy() const { return todoJobRunning_; }
  // Wake por timer interrompido por um botao com a busca ainda por fazer: begin() inicia
  // o TodoJob de atualizacao antes de desenhar, e a primeira Home ja mostra "atualizando...".
  // Chamar antes de begin().
  void refreshTodoOnBegin() { refreshOnBegin_ = true; }
  const Todo::Cache &todoCache() const { return todo_; }
  // A tela de tarefas e a ultima coisa desenhada no painel (nao um menu, aviso ou voz).
  bool lastScreenWasHome() const;

  // Wi-Fi salvo e gateway com URL/token validos.
  static bool todoConfigured(const Settings &cfg);
  // Monta e desenha a tela de tarefas so no framebuffer (quem chama faz o refresh).
  // Usado pela Home e pelo caminho de repouso/wake por timer de main.cpp.
  static void paintTodo(Canvas &canvas, const Todo::Cache &cache, const Settings &cfg, Rtc &rtc,
                        Shtc3 &shtc3, bool updating);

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
    Notice, // aviso simples; qualquer botao volta ao menu raiz
    Edit,   // modo de edicao das tarefas pelos botoes (Todo::EditController)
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
  ConnectRequestFn onTodoConnect_ = nullptr;

  Todo::Cache todo_;
  Todo::TodoJob todoJob_;
  bool todoJobRunning_ = false; // de start ate take: cobre o resultado ainda nao retirado
  // Rede travada (lwIP/driver) nunca termina o job: passado o limite, o sono volta a ser
  // permitido e o deep sleep descarta a tarefa, sem take() (nada mais retira o job).
  static constexpr uint32_t kTodoJobLimitMs = 240000;
  uint32_t todoJobStartedMs_ = 0;
  bool todoJobAbandoned_ = false;
  bool refreshOnBegin_ = false;
  Todo::EditController edit_;
  bool refreshPending_ = false; // alteracao do assistente chegou com um job ativo: refaz o refresh ao retirar
  bool editJobPending_ = false; // o TodoJob em andamento veio do modo de edicao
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
  bool launchTodoJob(Todo::TodoJob::Kind kind, const std::string &text, const char *section);
  void serviceTodoJob();
  bool todoJobBlocksSleep() const { return todoJobRunning_ && !todoJobAbandoned_; }
  void drawRootMenu();
  void drawEdit();
  void goEdit();
  void afterEditStep();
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
  void onButtonNotice(BtnId id, BtnAction action);
  void onButtonEdit(BtnId id, BtnAction action);
  void onButtonWifiMenu(BtnId id, BtnAction action);
  void onButtonWifiNetworkDetail(BtnId id, BtnAction action);
  void onButtonWifiScanList(BtnId id, BtnAction action);
  void onButtonKeyboardSsid(BtnId id, BtnAction action);
  void onButtonKeyboardPassword(BtnId id, BtnAction action);
};
