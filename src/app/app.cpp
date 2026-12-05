#include "app.h"
#include "../ui/screens.h"
#include "../todo/assistant_context.h"
#include "../todo/refresh_policy.h"
#include "../ui/todo_screen.h"
#include <vector>
#include "../board/battery.h"
#include "../board/boot_trace.h"
#include "../audio/tone_test.h"
#include "../net/model_probe.h"
#include <cstdio>
#include <cstring>
#include <time.h>
#include <esp_heap_caps.h>
#include <LittleFS.h>
#include "../assistant/live_protocol.h"

namespace {
struct DiagnosticDone {
  const String &command;
  bool enabled = true;
  explicit DiagnosticDone(const String &value) : command(value) {}
  ~DiagnosticDone() { if (enabled) Serial.printf("[DiagDone] %s\n", command.c_str()); }
};

void setVal(char *dst, size_t n, const char *src) {
  strncpy(dst, src, n - 1);
  dst[n - 1] = '\0';
}

void setItem(MenuItem &item, const char *label) {
  item.label = label;
  item.value[0] = '\0';
}

template <typename T>
int cycleIndex(const T *arr, int n, T current) {
  int idx = 0;
  for (int i = 0; i < n; i++) {
    if (arr[i] == current) { idx = i; break; }
  }
  return (idx + 1) % n;
}

const float kMicGains[] = {0, 6, 12, 18, 24, 30, 36, 42};
constexpr int kMicGainCount = sizeof(kMicGains) / sizeof(kMicGains[0]);

const float kVolumes[] = {0, 20, 40, 60, 80, 100};
constexpr int kVolumeCount = sizeof(kVolumes) / sizeof(kVolumes[0]);

const uint16_t kScreensaverTimeouts[] = {30, 60, 120, 300, 600};
constexpr int kScreensaverTimeoutCount = sizeof(kScreensaverTimeouts) / sizeof(kScreensaverTimeouts[0]);

enum RootIdx { kRootRefresh = 0, kRootWifi, kRootSettings, kRootAbout, kRootCount };

enum SettingsIdx {
  kSetMicGain = 0,
  kSetVolume,
  kSetScreensaver,
  kSetShowTemp,
  kSetBack,
  kSettingsItemCount
};

} // namespace

App::App(EPaperDisplay &epd, Canvas &canvas, SettingsStore &settingsStore, AudioCodec &codec,
         WifiManager &wifiMgr, Rtc &rtc, Shtc3 &shtc3)
    : epd_(epd), canvas_(canvas), settingsStore_(settingsStore), codec_(codec),
      wifiMgr_(wifiMgr), rtc_(rtc), shtc3_(shtc3), menu_(canvas, epd), keyboard_(canvas, epd) {}

void App::begin(SleepRequestFn onSleepRequested, ConnectRequestFn onConnectRequested,
                 PortalRequestFn onPortalRequested, ConnectRequestFn onAssistantConnectRequested,
                 UiPrepareFn onUiPrepare, bool deferUi) {
  onSleepRequested_ = onSleepRequested;
  onConnectRequested_ = onConnectRequested;
  onPortalRequested_ = onPortalRequested;
  onAssistantConnectRequested_ = onAssistantConnectRequested;
  onUiPrepare_ = onUiPrepare;
  screen_ = Screen::Home;
  if (!Todo::loadCache(LittleFS, todo_)) Serial.println("[Todo] Sem cache valido; lista vazia ate a primeira busca.");
  if (refreshOnBegin_) {
    refreshOnBegin_ = false;
    launchTodoJob(Todo::TodoJob::Kind::Refresh, std::string(), nullptr); // a Home abaixo ja mostra "atualizando..."
  }
  if (!deferUi) { ensureUi(); drawHome(); }
  markActivity();
}

void App::ensureUi() {
  // Only the UI task may use Canvas after the audio view relinquishes it.
  feedback_.finish();
  feedbackRestorePending_ = false;
  if (uiPrepared_) return;
  uiPrepared_ = true;
  if (!onUiPrepare_ || onUiPrepare_()) BootTrace::mark(BootTrace::UiReady);
}

bool App::prepareWakeCapture() {
  if (capturePending_) return !captureFailed_;
  if (isAudioActive()) return false;
  capturePending_ = true;
  feedbackRestorePending_ = false;
  const Settings &cfg = settingsStore_.get();
  captureFailed_ = !capture_.start(codec_, 16000, cfg.micGainDb);
  if (!captureFailed_) feedback_.request(ListeningFeedback::State::Listening);
  return !captureFailed_;
}

void App::cancelPendingCapture() {
  if (!capturePending_) return;
  capture_.end();
  capturePending_ = captureFailed_ = false;
  feedbackRestorePending_ = true;
}

void App::handleButtonOverflow() {
  chord_.reset();
  cancelPendingCapture();
  if (assistantJob_.active()) assistantJob_.cancel();
}

bool App::canSleep() const {
  return !isAudioActive() && !feedback_.busy() && !todoJobBlocksSleep();
}

bool App::lastScreenWasHome() const {
  // Captura/feedback de voz desenham por cima da Home sem trocar screen_.
  return screen_ == Screen::Home && uiPrepared_ && !feedbackRestorePending_ && !capturePending_;
}

bool App::todoConfigured(const Settings &cfg) {
  return cfg.wifiNetworkCount > 0 && Todo::gatewayConfigured(cfg);
}

void App::markActivity() { lastActivityMs_ = millis(); }

// ---------------------------------------------------------------------
// Navegacao
// ---------------------------------------------------------------------

void App::goHome() {
  ensureUi();
  screen_ = Screen::Home;
  drawHome();
}

void App::goRootMenu() {
  ensureUi();
  screen_ = Screen::RootMenu;
  drawRootMenu();
}

void App::goSettings() {
  screen_ = Screen::Settings;
  drawSettings();
}

void App::goAbout() {
  screen_ = Screen::About;
  Screens::drawAbout(canvas_, epd_);
}

void App::goWifiMenu() {
  screen_ = Screen::WifiMenu;
  drawWifiMenu();
}

// Liga o radio e conecta sob demanda, se ainda nao estiver conectado.
// Bloqueante - desenha sua propria tela de espera.
bool App::ensureOnline() {
  ensureUi();
  if (WiFi.status() == WL_CONNECTED) return true;
  Screens::drawState(canvas_, epd_, Screens::StateIcon::Wifi, "conectando",
                      "Wi-Fi");
  return onConnectRequested_ ? onConnectRequested_() : false;
}

// ---------------------------------------------------------------------
// Desenho de cada tela
// ---------------------------------------------------------------------

void App::paintTodo(Canvas &canvas, const Todo::Cache &cache, const Settings &cfg, Rtc &rtc, Shtc3 &shtc3,
                    bool updating) {
  ScreenInputs in;
  in.cache = &cache;
  in.now = RtcDateTime();
  in.timeValid = rtc.getDateTime(in.now) && in.now.year >= 2024;
  in.configured = todoConfigured(cfg);
  in.batteryPercent = Battery::readPercent();
  Todo::RefreshConfig rc;
  rc.refreshMinutes = cfg.refreshMinutes;
  rc.fetchMinutes = cfg.fetchMinutes;
  rc.activeStartHour = cfg.activeStartHour;
  rc.activeEndHour = cfg.activeEndHour;
  in.staleLowBattery = Todo::staleBecauseLowBattery(rc, static_cast<int64_t>(time(nullptr)), cache,
                                                    in.timeValid, in.configured, in.batteryPercent);
  in.showClimate = cfg.showTempHumidity;
  in.tempC = in.humidity = 0;
  in.hasClimate = cfg.showTempHumidity && shtc3.read(in.tempC, in.humidity);
  TodoView view = buildTodoView(in);
  if (updating) view.statusText = "atualizando...";
  drawTodoScreen(canvas, view);
}

void App::drawHome() {
  paintTodo(canvas_, todo_, settingsStore_.get(), rtc_, shtc3_, todoJobRunning_);
  epd_.displayPart();
}

// ---------------------------------------------------------------------
// Lista de tarefas (TodoJob)
// ---------------------------------------------------------------------

bool App::startTodoJob(Todo::TodoJob::Kind kind, const std::string &text, const char *section) {
  if (!launchTodoJob(kind, text, section)) return false;
  // Com restauracao de feedback pendente, o loop redesenha a Home (ja com "atualizando...").
  if (screen_ == Screen::Home && !feedbackRestorePending_ && !capturePending_) goHome();
  return true;
}

bool App::launchTodoJob(Todo::TodoJob::Kind kind, const std::string &text, const char *section) {
  const Settings &cfg = settingsStore_.get();
  if (todoJobRunning_ || !todoConfigured(cfg)) return false;
  if (!todoJob_.start(kind, cfg, todo_, text, section, onTodoConnect_, static_cast<int64_t>(time(nullptr)))) {
    Serial.println("[Todo] Job recusado.");
    return false;
  }
  todoJobRunning_ = true;
  todoJobAbandoned_ = false;
  todoJobStartedMs_ = millis();
  return true;
}

void App::serviceTodoJob() {
  if (!todoJobRunning_) return;
  if (!todoJobAbandoned_ && millis() - todoJobStartedMs_ > kTodoJobLimitMs) {
    // Sem take(): a tarefa pode seguir presa no lwIP. O sono a descarta; se ela ainda
    // terminar antes disso, o take() abaixo a retira normalmente.
    todoJobAbandoned_ = true;
    Serial.printf("[Todo] job sem fim ha %lus; o sono fica liberado e descarta a tarefa.\n",
                  static_cast<unsigned long>(kTodoJobLimitMs / 1000));
  }
  // Durante captura/assistente nao grava flash nem mexe no Wi-Fi: retira depois.
  if (isAudioActive()) return;
  Todo::EditOutcome outcome = Todo::EditOutcome::Failed;
  Todo::Cache updated;
  if (!todoJob_.take(outcome, updated)) return;
  todoJobRunning_ = false;
  todoJobAbandoned_ = false;
  const bool fromEdit = editJobPending_;
  editJobPending_ = false;
  // Edicao que nao gravou (NotFound/Conflict/Failed): o cache segue exatamente como estava.
  const bool keepCache = fromEdit && outcome != Todo::EditOutcome::Saved;
  bool saved = false;
  if (!keepCache) {
    // O resultado do job pode preceder a ultima tarefa adicionada pelo assistente: nunca a apaga.
    updated.lastAddedText = todo_.lastAddedText;
    updated.lastAddedSection = todo_.lastAddedSection;
    todo_ = std::move(updated);
    saved = Todo::saveCache(LittleFS, todo_);
  }
  wifiMgr_.disconnect();
  Serial.printf("[Todo] job=%d status=%d itens=%u cache=%d\n", static_cast<int>(outcome),
                static_cast<int>(todo_.status), static_cast<unsigned>(todo_.list.entries.size()), saved);
  // Uma unica repeticao: a flag cai antes; so volta se outro job (ex.: da edicao) ja ocupar a vaga.
  const bool again = refreshPending_;
  refreshPending_ = false;
  if (fromEdit) {
    edit_.finish(outcome, millis());
    if (screen_ == Screen::Edit) {
      afterEditStep();
      if (again && !startTodoJob(Todo::TodoJob::Kind::Refresh)) refreshPending_ = true;
      return;
    }
  }
  if (again && !startTodoJob(Todo::TodoJob::Kind::Refresh)) refreshPending_ = true;
  // Sem markActivity: um timeout vencido durante o job dorme logo depois deste redesenho.
  if (screen_ == Screen::Home && !feedbackRestorePending_) goHome();
}

// ---------------------------------------------------------------------
// Modo de edicao
// ---------------------------------------------------------------------

void App::goEdit() {
  ensureUi();
  edit_.begin(todo_.list);
  if (edit_.screen() == Todo::EditScreen::Exit) return; // sem tarefas abertas
  // BOOT segurado + PWR curto cancela a captura e marca a restauracao da Home: a edicao a substitui.
  feedbackRestorePending_ = false;
  screen_ = Screen::Edit;
  drawEdit();
}

void App::drawEdit() {
  using Todo::EditScreen;
  constexpr int kTitleW = 180;
  constexpr int kLabelW = 150; // largura util da pilula do Menu
  const char *kTitle = "Editar tarefas";
  switch (edit_.screen()) {
    case EditScreen::List: {
      std::vector<std::string> labels;
      labels.reserve(edit_.count());
      // O texto completo fica no controlador; so o desenho e ajustado a largura.
      for (int i = 0; i < edit_.count(); i++)
        labels.push_back(fitText(edit_.openText(i).c_str(), FONT_BODY, kLabelW));
      std::vector<MenuItem> items(labels.size());
      for (size_t i = 0; i < labels.size(); i++) setItem(items[i], labels[i].c_str());
      menu_.draw(kTitle, items.data(), static_cast<int>(items.size()), edit_.selected(),
                 "PWR próxima · BOOT escolher");
      break;
    }
    case EditScreen::Actions: {
      std::vector<std::string> labels;
      for (size_t i = 0; i < edit_.actions().size(); i++) {
        const Todo::EditAction &a = edit_.actions()[i];
        std::string label = a.kind == Todo::EditAction::Kind::Done ? "Concluir"
                            : a.kind == Todo::EditAction::Kind::Back ? "Voltar"
                                                                      : std::string("Mover para ") + Todo::sectionName(a.section);
        labels.push_back(fitText(label.c_str(), FONT_BODY, kLabelW));
      }
      std::vector<MenuItem> items(labels.size());
      for (size_t i = 0; i < labels.size(); i++) setItem(items[i], labels[i].c_str());
      const std::string title = fitText(edit_.selectedText().c_str(), FONT_EMPHASIS, kTitleW);
      const std::string hint = std::string("em ") + Todo::sectionName(edit_.selectedSection());
      menu_.draw(title.c_str(), items.data(), static_cast<int>(items.size()), edit_.actionSelected(), hint.c_str());
      break;
    }
    case EditScreen::Saving: Screens::drawText(canvas_, epd_, kTitle, "Salvando..."); break;
    case EditScreen::Message: Screens::drawText(canvas_, epd_, kTitle, edit_.message()); break;
    case EditScreen::Exit: break;
  }
}

// Reage ao novo estado do controlador: sai para a Home, dispara o job ou redesenha.
void App::afterEditStep() {
  using Todo::EditScreen;
  if (edit_.screen() == EditScreen::Exit) { goHome(); return; }
  if (edit_.screen() == EditScreen::Saving && !editJobPending_) {
    Todo::EditAction::Kind kind = Todo::EditAction::Kind::Back;
    std::string text;
    uint8_t section = 0;
    if (edit_.pending(kind, text, section)) {
      const Todo::TodoJob::Kind jobKind =
          kind == Todo::EditAction::Kind::Done ? Todo::TodoJob::Kind::Done : Todo::TodoJob::Kind::Move;
      // O texto completo do snapshot, nunca o rotulo truncado da tela.
      if (launchTodoJob(jobKind, text, Todo::sectionName(section))) editJobPending_ = true;
      else edit_.finish(Todo::EditOutcome::Failed, millis());
    }
  }
  drawEdit();
}

void App::onButtonEdit(BtnId id, BtnAction action) {
  if (edit_.screen() == Todo::EditScreen::Saving) return; // o job decide o proximo passo
  if (id == BtnId::Pwr && action == BtnAction::ShortClick) edit_.next();
  else if (id == BtnId::Boot && action == BtnAction::ShortClick) edit_.choose();
  else if (id == BtnId::Pwr && action == BtnAction::LongPress) edit_.back();
  else return;
  afterEditStep();
}

void App::drawRootMenu() {
  MenuItem items[kRootCount];
  setItem(items[kRootRefresh], "Atualizar agora");
  setItem(items[kRootWifi], "Wi-Fi");
  setItem(items[kRootSettings], "Configurações");
  setItem(items[kRootAbout], "Sobre");

  menu_.draw("Menu", items, kRootCount, rootSel_, "BOOT sel | PWR nav/volta");
}

void App::drawSettings() {
  const Settings &cfg = settingsStore_.get();
  MenuItem items[kSettingsItemCount];

  setItem(items[kSetMicGain], "Ganho microfone");
  snprintf(items[kSetMicGain].value, sizeof(items[kSetMicGain].value), "%ddB", (int)cfg.micGainDb);

  setItem(items[kSetVolume], "Volume");
  snprintf(items[kSetVolume].value, sizeof(items[kSetVolume].value), "%d%%", (int)cfg.speakerVolumePercent);

  setItem(items[kSetScreensaver], "Tempo p/ dormir");
  snprintf(items[kSetScreensaver].value, sizeof(items[kSetScreensaver].value), "%us",
           cfg.screensaverTimeoutSec);

  setItem(items[kSetShowTemp], "Mostrar temp/umid");
  setVal(items[kSetShowTemp].value, sizeof(items[kSetShowTemp].value),
         cfg.showTempHumidity ? "sim" : "nao");

  setItem(items[kSetBack], "Voltar");

  menu_.draw("Configurações", items, kSettingsItemCount, settingsSel_, "BOOT altera | PWR nav/volta");
}

void App::drawWifiMenu() {
  const Settings &cfg = settingsStore_.get();
  constexpr int kMaxItems = Settings::kMaxWifiNetworks + 4;
  MenuItem items[kMaxItems];
  int n = 0;
  for (int i = 0; i < cfg.wifiNetworkCount; i++) {
    setItem(items[n], cfg.wifiSsid[i]);
    if (strcmp(cfg.wifiSsid[i], cfg.favoriteWifiSsid) == 0) {
      setVal(items[n].value, sizeof(items[n].value), "favorita");
    }
    n++;
  }
  setItem(items[n++], "+ Escanear redes");
  setItem(items[n++], "+ Adicionar manual");
  setItem(items[n++], "Portal (config)");
  setItem(items[n++], "Voltar");

  menu_.draw("Wi-Fi", items, n, wifiMenuSel_, "BOOT sel | PWR nav/volta");
}

void App::drawWifiNetworkDetail() {
  const Settings &cfg = settingsStore_.get();
  bool isFavorite = strcmp(cfg.wifiSsid[wifiDetailIndex_], cfg.favoriteWifiSsid) == 0;

  MenuItem items[4];
  setItem(items[0], "Conectar agora");
  setItem(items[1], isFavorite ? "Favorita (tirar)" : "Marcar favorita");
  setItem(items[2], "Remover");
  setItem(items[3], "Voltar");
  menu_.draw(cfg.wifiSsid[wifiDetailIndex_], items, 4, wifiDetailSel_, "BOOT sel | PWR nav/volta");
}

void App::drawWifiScanList() {
  if (scanCount_ == 0) {
    Screens::drawText(canvas_, epd_, "Wi-Fi",
                       "Nenhuma rede nova encontrada por perto.", "PWR volta");
    return;
  }
  MenuItem items[kMaxScanResults + 1];
  for (int i = 0; i < scanCount_; i++) {
    setItem(items[i], scanResults_[i].ssid);
    snprintf(items[i].value, sizeof(items[i].value), "%ddBm", scanResults_[i].rssi);
  }
  setItem(items[scanCount_], "Voltar");
  menu_.draw("Redes por perto", items, scanCount_ + 1, wifiScanSel_, "BOOT sel | PWR nav/volta");
}

// ---------------------------------------------------------------------
// Assistente
// ---------------------------------------------------------------------

void App::showAssistantNotice(const char *message) {
  ensureUi();
  screen_ = Screen::AssistantResult;
  markActivity();
  Screens::drawText(canvas_, epd_, "Assistente: aviso", message, "Segure BOOT: falar | PWR: sair");
  Serial.printf("[Assistant] %s\n", message);
}

void App::startAssistant() {
  if (assistantJob_.active()) return;
  BootTrace::mark(BootTrace::IntentResolved);
  if (capturePending_ && (captureFailed_ || capture_.failed())) {
    cancelPendingCapture();
    showAssistantNotice("Falha na captura antecipada; tente falar novamente.");
    return;
  }
  assistantJob_.start(settingsStore_.get(), codec_, onAssistantConnectRequested_,
                      capturePending_ ? &capture_ : nullptr, Todo::assistantContext(todo_));
  capturePending_ = false;
  screen_ = Screen::AssistantBusy;
  assistantLastDrawMs_ = millis() - 2000;
  assistantLastState_ = AssistantJob::State::Idle;
  markActivity();
}

void App::serviceAssistant() {
  AssistantJob::Snapshot view;
  assistantJob_.snapshot(view);
  if (view.finished) {
    String message = view.error[0] ? String(view.error) : String(view.text);
    if (!message.length()) message = view.detail;
    if (view.error[0] && view.text[0]) message += "\n\n" + String(view.text);
    if (!assistantJob_.acknowledgeFinished()) return;
    const AssistantJob::Telemetry &m = view.telemetry;
    Serial.printf("[AssistantMetrics] turn=%lu release_us=%lu route_begin_us=%lu route_ready_us=%lu net_connect_us=%lu ws_upgrade_us=%lu setup_complete_us=%lu capture_done_us=%lu backlog_release=%lu backlog_max=%lu input_bytes=%lu first_input_us=%lu last_input_us=%lu activity_end_us=%lu first_audio_us=%lu first_pcm_us=%lu turn_complete_us=%lu response_ready_us=%lu first_i2s_us=%lu last_i2s_us=%lu network_done_us=%lu\n",
                  static_cast<unsigned long>(m.turnId),
                  static_cast<unsigned long>(m.releaseUs), static_cast<unsigned long>(m.routeBeginUs),
                  static_cast<unsigned long>(m.routeReadyUs), static_cast<unsigned long>(m.networkConnectUs),
                  static_cast<unsigned long>(m.wsUpgradeUs), static_cast<unsigned long>(m.setupCompleteUs),
                  static_cast<unsigned long>(m.captureDoneUs), static_cast<unsigned long>(m.backlogAtRelease),
                  static_cast<unsigned long>(m.maxBacklogBytes), static_cast<unsigned long>(m.inputBytes),
                  static_cast<unsigned long>(m.firstInputUs), static_cast<unsigned long>(m.lastInputUs),
                  static_cast<unsigned long>(m.activityEndUs), static_cast<unsigned long>(m.firstAudioMessageUs),
                  static_cast<unsigned long>(m.firstPcmUs), static_cast<unsigned long>(m.turnCompleteUs),
                  static_cast<unsigned long>(m.responseReadyUs), static_cast<unsigned long>(m.firstI2sUs),
                  static_cast<unsigned long>(m.lastI2sUs), static_cast<unsigned long>(m.networkDoneUs));
    Serial.printf("[AssistantDone] turn=%lu state=%d captured_ms=%lu audio_rx_ms=%lu audio_tx_ms=%lu rebuffer=%lu erro=%s texto=%s\n",
                  static_cast<unsigned long>(m.turnId), static_cast<int>(view.state), static_cast<unsigned long>(view.capturedMs),
                  static_cast<unsigned long>(view.receivedAudioMs), static_cast<unsigned long>(view.playedAudioMs),
                  static_cast<unsigned long>(view.rebufferCount),
                  view.error, view.text);
    if (!todoJobRunning_) wifiMgr_.disconnect(); // o TodoJob desconecta ao ser retirado
    screen_ = Screen::AssistantResult;
    ensureUi();
    Screens::drawText(canvas_, epd_, view.error[0] ? "Assistente: aviso" : "Assistente",
                      message.c_str(), "Segure BOOT: falar | PWR: sair");
    markActivity();
    if (view.todoChanged) {
      if (view.lastAddedText[0] && view.lastAddedSection[0]) {
        todo_.lastAddedText = view.lastAddedText;
        todo_.lastAddedSection = view.lastAddedSection;
        Todo::saveCache(LittleFS, todo_);
      }
      // Sem job ativo o refresh e novo; a tela de resultado do assistente permanece.
      if (view.movedText[0] && view.movedSection[0] && todo_.lastAddedText == view.movedText) {
        todo_.lastAddedSection = view.movedSection;
        Todo::saveCache(LittleFS, todo_);
      }
      if (!startTodoJob(Todo::TodoJob::Kind::Refresh)) refreshPending_ = true;
    }
    return;
  }
  const auto visual = !view.released ? ListeningFeedback::State::Listening :
      view.state == AssistantJob::State::Speaking ? ListeningFeedback::State::Speaking :
                                                   ListeningFeedback::State::Thinking;
  feedback_.request(visual);
}

void App::probeAssistantModels(bool configure) {
  if (isAudioActive() || todoJobRunning_) return;
  const Settings &cfg = settingsStore_.get();
  if (!cfg.sttApiKey[0] || !cfg.geminiFreeConfirmed) {
    Serial.println("[Assistant] Configure a chave e confirme o projeto gratuito no portal."); return;
  }
  if (!onAssistantConnectRequested_ || !onAssistantConnectRequested_()) {
    Serial.println("[Assistant] Sem internet para consultar modelos Live."); wifiMgr_.disconnect(); return;
  }
  const char *selected = nullptr;
  for (const char *candidate : {"gemini-4-live", "gemini-3.8-live"}) {
    const bool available = ModelProbe::liveModelAvailable(cfg.sttApiKey, candidate, 10000);
    Serial.printf("[AssistantModel] %s disponivel=%d\n", candidate, available);
    if (available && !selected) selected = candidate;
  }
  if (configure && selected) {
    const bool saved = settingsStore_.saveAssistant(true, selected, cfg.assistantGatewayUrl,
                                                   cfg.assistantGatewayToken, cfg.assistantTimeZone);
    Serial.printf("[Assistant] modelo=%s configurado=%d\n", selected, saved);
  } else if (configure) Serial.println("[Assistant] Nenhum candidato Live disponivel; configuracao preservada.");
  wifiMgr_.disconnect();
  markActivity();
}

void App::startWifiScanFlow() {
  Screens::drawState(canvas_, epd_, Screens::StateIcon::Wifi, "wi-fi", "escaneando redes por perto");
  int found = wifiMgr_.scan();
  const Settings &cfg = settingsStore_.get();

  scanCount_ = 0;
  for (int i = 0; i < found && scanCount_ < kMaxScanResults; i++) {
    String ssid = wifiMgr_.scanSsid(i);
    if (ssid.length() == 0) continue;

    bool alreadySaved = false;
    for (int j = 0; j < cfg.wifiNetworkCount; j++) {
      if (ssid == cfg.wifiSsid[j]) { alreadySaved = true; break; }
    }
    if (alreadySaved) continue;

    bool dup = false;
    for (int j = 0; j < scanCount_; j++) {
      if (ssid == scanResults_[j].ssid) { dup = true; break; } // roteador com 2 antenas repete SSID
    }
    if (dup) continue;

    setVal(scanResults_[scanCount_].ssid, sizeof(scanResults_[scanCount_].ssid), ssid.c_str());
    scanResults_[scanCount_].rssi = wifiMgr_.scanRssi(i);
    scanCount_++;
  }

  wifiScanSel_ = 0;
  screen_ = Screen::WifiScanList;
  drawWifiScanList();
}

// ---------------------------------------------------------------------
// Botoes
// ---------------------------------------------------------------------

void App::onButton(BtnId id, BtnAction action) {
  if (chord_.consume(id, action)) {
    cancelPendingCapture();
    if (assistantJob_.active()) assistantJob_.cancel();
    return;
  }
  if (action == BtnAction::PressDown) {
    markActivity();
    if (id == BtnId::Boot && (screen_ == Screen::Home || screen_ == Screen::AssistantResult))
      prepareWakeCapture();
    else if (id == BtnId::Pwr) cancelPendingCapture();
    return;
  }
  // A soltura longa so pertence ao PTT. Nao deve virar uma segunda acao nas
  // telas que ja tratam pressao longa (voltar, cancelar).
  if (action == BtnAction::LongPressRelease) {
    if (id == BtnId::Boot && assistantJob_.active()) assistantJob_.release(true);
    return;
  }
  markActivity();
  if (assistantJob_.active()) {
    if (id == BtnId::Pwr) assistantJob_.cancel();
    return;
  }
  switch (screen_) {
    case Screen::AssistantBusy: break;
    case Screen::AssistantResult:
      if (id == BtnId::Boot && action == BtnAction::LongPress) startAssistant();
      else { cancelPendingCapture(); goHome(); }
      break;
    case Screen::Home: onButtonHome(id, action); break;
    case Screen::RootMenu: onButtonRootMenu(id, action); break;
    case Screen::Settings: onButtonSettings(id, action); break;
    case Screen::About: onButtonAbout(id, action); break;
    case Screen::Notice: onButtonNotice(id, action); break;
    case Screen::Edit: onButtonEdit(id, action); break;
    case Screen::WifiMenu: onButtonWifiMenu(id, action); break;
    case Screen::WifiNetworkDetail: onButtonWifiNetworkDetail(id, action); break;
    case Screen::WifiScanList: onButtonWifiScanList(id, action); break;
    case Screen::KeyboardSsid: onButtonKeyboardSsid(id, action); break;
    case Screen::KeyboardPassword: onButtonKeyboardPassword(id, action); break;
  }
}

void App::onButtonHome(BtnId id, BtnAction action) {
  if (id == BtnId::Boot) {
    if (action == BtnAction::LongPress) {
      startAssistant();
    } else if (action == BtnAction::ShortClick) {
      // O PressDown (ou o wake por BOOT) ja abriu a captura antecipada do assistente.
      cancelPendingCapture();
      startTodoJob(Todo::TodoJob::Kind::Refresh);
    }
  } else if (id == BtnId::Pwr) {
    if (action == BtnAction::LongPress) goRootMenu();
    else if (action == BtnAction::ShortClick && !todoJobRunning_) goEdit(); // com job ativo, ignora
  }
}

void App::onButtonRootMenu(BtnId id, BtnAction action) {
  if (id == BtnId::Pwr) {
    if (action == BtnAction::ShortClick) {
      rootSel_ = (rootSel_ + 1) % kRootCount;
      drawRootMenu();
    } else if (action == BtnAction::LongPress) {
      goHome();
    }
    return;
  }
  if (id != BtnId::Boot || action != BtnAction::ShortClick) return;

  switch (rootSel_) {
    case kRootRefresh:
      startTodoJob(Todo::TodoJob::Kind::Refresh); // screen_ ainda e o menu: goHome desenha uma vez
      goHome();
      break;
    case kRootWifi:
      if (todoJobRunning_) {
        // O job usa o radio em outra tarefa; scan, conexao manual e portal esperam.
        screen_ = Screen::Notice;
        Screens::drawText(canvas_, epd_, "Wi-Fi", "Atualizando a lista. Tente de novo em instantes.",
                          "qualquer botao volta");
        break;
      }
      goWifiMenu();
      break;
    case kRootSettings:
      goSettings();
      break;
    case kRootAbout:
      goAbout();
      break;
  }
}

void App::onButtonSettings(BtnId id, BtnAction action) {
  if (id == BtnId::Pwr) {
    if (action == BtnAction::ShortClick) {
      settingsSel_ = (settingsSel_ + 1) % kSettingsItemCount;
      drawSettings();
    } else if (action == BtnAction::LongPress) {
      goRootMenu();
    }
    return;
  }
  if (id != BtnId::Boot || action != BtnAction::ShortClick) return;

  const Settings &cfg = settingsStore_.get();
  switch (settingsSel_) {
    case kSetMicGain: {
      int idx = cycleIndex(kMicGains, kMicGainCount, cfg.micGainDb);
      settingsStore_.saveMicGain(kMicGains[idx]);
      break;
    }
    case kSetVolume: {
      int idx = cycleIndex(kVolumes, kVolumeCount, cfg.speakerVolumePercent);
      settingsStore_.saveVolume(kVolumes[idx]);
      break;
    }
    case kSetScreensaver: {
      int idx = cycleIndex(kScreensaverTimeouts, kScreensaverTimeoutCount, cfg.screensaverTimeoutSec);
      settingsStore_.saveScreensaverTimeout(kScreensaverTimeouts[idx]);
      break;
    }
    case kSetShowTemp:
      settingsStore_.saveShowTempHumidity(!cfg.showTempHumidity);
      break;
    case kSetBack:
      goRootMenu();
      return;
  }
  drawSettings();
}

void App::onButtonAbout(BtnId id, BtnAction action) {
  (void)id;
  if (action != BtnAction::ShortClick && action != BtnAction::LongPress) return;
  goRootMenu();
}

void App::onButtonNotice(BtnId id, BtnAction action) {
  (void)id;
  if (action != BtnAction::ShortClick && action != BtnAction::LongPress) return;
  goRootMenu();
}

void App::onButtonWifiMenu(BtnId id, BtnAction action) {
  const Settings &cfg = settingsStore_.get();
  int total = cfg.wifiNetworkCount + 4;

  if (id == BtnId::Pwr) {
    if (action == BtnAction::ShortClick) {
      wifiMenuSel_ = (wifiMenuSel_ + 1) % total;
      drawWifiMenu();
    } else if (action == BtnAction::LongPress) {
      goRootMenu();
    }
    return;
  }
  if (id != BtnId::Boot || action != BtnAction::ShortClick) return;

  if (wifiMenuSel_ < cfg.wifiNetworkCount) {
    wifiDetailIndex_ = wifiMenuSel_;
    wifiDetailSel_ = 0;
    screen_ = Screen::WifiNetworkDetail;
    drawWifiNetworkDetail();
    return;
  }

  int actionIdx = wifiMenuSel_ - cfg.wifiNetworkCount;
  if (actionIdx == 0) {
    startWifiScanFlow();
  } else if (actionIdx == 1) {
    kbSsidBuf_[0] = '\0';
    keyboard_.begin("SSID da rede", kbSsidBuf_, sizeof(kbSsidBuf_), false);
    screen_ = Screen::KeyboardSsid;
  } else if (actionIdx == 2) {
    if (onPortalRequested_) onPortalRequested_();
    drawWifiMenu(); // screen_ continua WifiMenu; so redesenha ao voltar do portal
  } else {
    goRootMenu();
  }
}

void App::onButtonWifiNetworkDetail(BtnId id, BtnAction action) {
  if (id == BtnId::Pwr) {
    if (action == BtnAction::ShortClick) {
      wifiDetailSel_ = (wifiDetailSel_ + 1) % 4;
      drawWifiNetworkDetail();
    } else if (action == BtnAction::LongPress) {
      goWifiMenu();
    }
    return;
  }
  if (id != BtnId::Boot || action != BtnAction::ShortClick) return;

  const Settings &cfg = settingsStore_.get();
  switch (wifiDetailSel_) {
    case 0: { // Conectar agora
      Screens::drawState(canvas_, epd_, Screens::StateIcon::Wifi, "conectando",
                          cfg.wifiSsid[wifiDetailIndex_]);
      bool ok = onConnectRequested_ ? onConnectRequested_() : false;
      Screens::drawText(canvas_, epd_, "Wi-Fi", ok ? "Conectado!" : "Nao foi possivel conectar.",
                         "qualquer botao volta");
      break;
    }
    case 1: { // Marcar/tirar favorita
      bool isFavorite = strcmp(cfg.wifiSsid[wifiDetailIndex_], cfg.favoriteWifiSsid) == 0;
      settingsStore_.saveFavoriteWifi(isFavorite ? "" : cfg.wifiSsid[wifiDetailIndex_]);
      drawWifiNetworkDetail();
      break;
    }
    case 2: // Remover
      settingsStore_.removeWifiNetwork(wifiDetailIndex_);
      goWifiMenu();
      break;
    case 3: // Voltar
      goWifiMenu();
      break;
  }
}

void App::onButtonWifiScanList(BtnId id, BtnAction action) {
  if (scanCount_ == 0) {
    if (id == BtnId::Pwr) goWifiMenu();
    return;
  }

  int total = scanCount_ + 1;
  if (id == BtnId::Pwr) {
    if (action == BtnAction::ShortClick) {
      wifiScanSel_ = (wifiScanSel_ + 1) % total;
      drawWifiScanList();
    } else if (action == BtnAction::LongPress) {
      goWifiMenu();
    }
    return;
  }
  if (id != BtnId::Boot || action != BtnAction::ShortClick) return;

  if (wifiScanSel_ == scanCount_) {
    goWifiMenu();
    return;
  }

  setVal(kbSsidBuf_, sizeof(kbSsidBuf_), scanResults_[wifiScanSel_].ssid);
  kbPassBuf_[0] = '\0';
  char title[48];
  snprintf(title, sizeof(title), "Senha de %s", kbSsidBuf_);
  keyboard_.begin(title, kbPassBuf_, sizeof(kbPassBuf_), true);
  screen_ = Screen::KeyboardPassword;
}

void App::onButtonKeyboardSsid(BtnId id, BtnAction action) {
  if (id == BtnId::Pwr) {
    if (action == BtnAction::ShortClick) keyboard_.onNext();
    else if (action == BtnAction::LongPress) keyboard_.onNextRow();
  } else if (id == BtnId::Boot && action == BtnAction::ShortClick) {
    keyboard_.onSelect();
  }

  if (!keyboard_.isDone()) return;
  if (!keyboard_.wasConfirmed() || kbSsidBuf_[0] == '\0') {
    goWifiMenu();
    return;
  }

  kbPassBuf_[0] = '\0';
  char title[48];
  snprintf(title, sizeof(title), "Senha de %s", kbSsidBuf_);
  keyboard_.begin(title, kbPassBuf_, sizeof(kbPassBuf_), true);
  screen_ = Screen::KeyboardPassword;
}

void App::onButtonKeyboardPassword(BtnId id, BtnAction action) {
  if (id == BtnId::Pwr) {
    if (action == BtnAction::ShortClick) keyboard_.onNext();
    else if (action == BtnAction::LongPress) keyboard_.onNextRow();
  } else if (id == BtnId::Boot && action == BtnAction::ShortClick) {
    keyboard_.onSelect();
  }

  if (!keyboard_.isDone()) return;
  if (keyboard_.wasConfirmed()) {
    settingsStore_.saveWifiNetwork(kbSsidBuf_, kbPassBuf_);
  }
  goWifiMenu();
}

// ---------------------------------------------------------------------
// Loop principal
// ---------------------------------------------------------------------

void App::loop() {
  serviceTodoJob();
  if (capturePending_) return; // classify the wake gesture before UI work
  if (assistantJob_.active() || screen_ == Screen::AssistantBusy) { serviceAssistant(); return; }
  if (feedbackRestorePending_) { goHome(); return; }
  ensureUi();
  if (screen_ == Screen::Edit && edit_.screen() == Todo::EditScreen::Message) {
    edit_.tick(millis());
    if (edit_.screen() != Todo::EditScreen::Message) drawEdit(); // mensagem expirou: volta a lista
  }

  // Qualquer tela (inicial ou menus) dorme sozinha depois do tempo
  // configurado sem apertar botao - o objetivo e nao gastar bateria com a
  // tela acesa mesmo se o usuario for embora no meio de um menu. Com um
  // TodoJob em andamento, espera ele ser retirado (cache salvo, Wi-Fi
  // desligado, Home redesenhada) e so entao dorme; um job abandonado
  // (rede travada, ver serviceTodoJob) nao segura mais o sono.
  uint32_t timeoutMs = settingsStore_.get().screensaverTimeoutSec * 1000UL;
  if (!diagnosticAwake_ && !todoJobBlocksSleep() && millis() - lastActivityMs_ >= timeoutMs) {
    if (screen_ == Screen::Edit && edit_.screen() != Todo::EditScreen::Saving) {
      edit_.exit();
      goHome(); // a Home fica no painel (lastScreenWasHome) antes do sono
    }
    if (onSleepRequested_) onSleepRequested_(); // prepara o sono; dorme no loop de main.cpp
  }
}

void App::diagnosticCommand(const String &command) {
  DiagnosticDone done{command};
  markActivity();
  if (command == "wifi" && (isAudioActive() || todoJobRunning_)) {
    Serial.println("[Diag] Rede indisponivel durante captura ou operacao ativa.");
    return;
  }
#if ARDUINO_USB_CDC_ON_BOOT
  if (command == "feedback-start") {
    Serial.printf("[FeedbackTest] started=%d\n", canSleep() && prepareWakeCapture());
    return;
  }
  if (command == "feedback-stop") {
    cancelPendingCapture();
    Serial.println("[FeedbackTest] capture_cancelled");
    return;
  }
  if (command.startsWith("audio-tone ")) {
    char mode[5] = {}, sequence[8] = {}, extra = 0;
    ToneTestParams params{};
    unsigned frequency = 0, duration = 0, settle = 0;
    int consumed = 0;
    const int fields = std::sscanf(command.c_str() + 11, "%4s %f %u %u %f %u %7s %n", mode,
                                   &params.amplitudeDbfs, &frequency, &duration,
                                   &params.volumePercent, &settle, sequence, &consumed);
    const char *remaining = command.c_str() + 11 + consumed;
    const bool trimParsed = fields == 7 && (!remaining[0] ||
        std::sscanf(remaining, "%f %c", &params.dacTrimDb, &extra) == 1);
    if (!trimParsed || (std::strcmp(mode, "dac") && std::strcmp(mode, "both") && std::strcmp(mode, "drc")) ||
        (std::strcmp(sequence, "cold") && std::strcmp(sequence, "capture") && std::strcmp(sequence, "resume")) ||
        !canSleep()) {
      Serial.printf("[ToneDone] {\"pass\":false,\"quiescent\":%s,\"framecount\":0,\"reason\":\"busy_or_invalid_command\"}\n",
                    codec_.quiescent() ? "true" : "false");
      return;
    }
    params.both = !std::strcmp(mode, "both");
    params.speechLeveling = !std::strcmp(mode, "drc");
    params.frequencyHz = frequency;
    params.durationMs = duration;
    params.settleMs = settle;
    params.sequence = !std::strcmp(sequence, "capture") ? ToneTestParams::Sequence::CaptureFirst :
                      !std::strcmp(sequence, "resume") ? ToneTestParams::Sequence::Resume : ToneTestParams::Sequence::Cold;
    runToneTest(codec_, params);
    markActivity();
    return;
  }
  if (command == "assistant-early-start" && !isAudioActive()) {
    prepareWakeCapture();
    delay(100); // diagnostic only: establish a prefix before choosing the PTT consumer
    startAssistant();
    return;
  }
#endif
  if (command == "assistant-models" || command == "assistant-enable") {
    probeAssistantModels(command == "assistant-enable"); return;
  }
  if (command == "assistant-start" && !isAudioActive()) { startAssistant(); return; }
  if (command == "assistant-release") { assistantJob_.release(); return; }
  if (command == "assistant-cancel") { assistantJob_.cancel(); return; }
  if (assistantJob_.active()) {
    AssistantJob::Snapshot snapshot;
    assistantJob_.snapshot(snapshot);
    Serial.printf("[Assistant] turn=%lu state=%d captured_ms=%lu released=%d finished=%d\n",
                  static_cast<unsigned long>(snapshot.telemetry.turnId), static_cast<int>(snapshot.state), static_cast<unsigned long>(snapshot.capturedMs),
                  snapshot.released, snapshot.finished);
    if (command == "status") Serial.println("[DiagDone] status");
    return;
  }
  if (command == "status") {
    const Settings &cfg = settingsStore_.get();
    Serial.printf("[Jobs] screen=%d capture_pending=%d capture_active=%d assistant_active=%d\n",
                  (int)screen_, capturePending_, capture_.active(), assistantJob_.active());
    Serial.printf("[PowerConfig] mic_gain_db=%.1f volume_percent=%.1f timeout_sec=%u\n",
                  cfg.micGainDb, cfg.speakerVolumePercent,
                  cfg.screensaverTimeoutSec);
    Serial.printf("[Status] gratuito_confirmado=%d psram=%u\n", cfg.geminiFreeConfirmed, ESP.getFreePsram());
    Serial.printf("[Status] rota=%s assistente=%d live=%s gateway=%d heap=%u\n",
                  WiFi.status() == WL_CONNECTED ? "Wi-Fi" : "offline",
                  cfg.assistantEnabled, cfg.assistantModel, cfg.assistantGatewayUrl[0] != '\0', ESP.getFreeHeap());
    Serial.printf("[Todo] configurado=%d job=%d abandonado=%d status=%d itens=%u busca=%lld\n",
                  todoConfigured(cfg), todoJobRunning_, todoJobAbandoned_, static_cast<int>(todo_.status),
                  static_cast<unsigned>(todo_.list.entries.size()), static_cast<long long>(todo_.fetchedAt));
  } else if (command == "battery") {
    Serial.printf("[Battery] percent=%d\n", Battery::readPercent());
  } else if (command == "stayawake 1") {
    diagnosticAwake_ = true; Serial.println("[Diag] descanso suspenso durante testes USB");
  } else if (command == "stayawake 0") {
    diagnosticAwake_ = false; Serial.println("[Diag] descanso normal restaurado");
  } else if (command == "wifi") {
    ensureOnline();
    if (screen_ == Screen::Home) goHome(); // a tela "conectando" nao fica por cima da Home
  } else if (command == "portal") {
    // Mesmo portal do menu Wi-Fi; bloqueia ate salvar (reinicia) ou BOOT longo,
    // entao o [DiagDone] so sai ao fechar: o aviso abaixo e o ack imediato.
    Serial.println("[Diag] portal aberto pela serial");
    if (onPortalRequested_) onPortalRequested_();
    goHome();
  } else if (command == "refresh") {
    Serial.printf("[Todo] refresh pela serial iniciado=%d\n", startTodoJob(Todo::TodoJob::Kind::Refresh));
  } else {
    Serial.println("[Diag] comandos: status | battery | stayawake 1/0 | wifi | portal | refresh");
  }
}
