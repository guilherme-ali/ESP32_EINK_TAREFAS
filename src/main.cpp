#include <Arduino.h>
#include <Wire.h>
#include <LittleFS.h>
#include <esp_sleep.h>
#include <esp_sntp.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <driver/rtc_io.h>
#include <freertos/semphr.h>
#include <sys/time.h>
#include <time.h>

#include "config/pins.h"
#include "board/power.h"
#include "board/buttons.h"
#include "board/rtc.h"
#include "board/battery.h"
#include "board/shtc3.h"
#include "board/boot_trace.h"
#include "board/sleep_gate.h"
#include "board/wake_intent.h"
#include "display/epaper.h"
#include "display/retained_frame.h"
#include "ui/canvas.h"
#include "audio/codec.h"
#include "net/settings.h"
#include "net/wifi_mgr.h"
#include "todo/refresh_policy.h"
#include "todo/todo_client.h"
#include "todo/todo_store.h"
#include "app/app.h"

static BoardPower power(PIN_EPD_PWR, PIN_AUDIO_PWR, PIN_VBAT_PWR);
static Rtc rtc;
static Shtc3 shtc3;
static Buttons buttons;
static AudioCodec codec;
static SettingsStore settingsStore;
static WifiManager wifiMgr;

static EPaperPins epdPins = {
  .cs = PIN_EPD_CS, .dc = PIN_EPD_DC, .rst = PIN_EPD_RST, .busy = PIN_EPD_BUSY,
  .mosi = PIN_EPD_MOSI, .sck = PIN_EPD_SCK, .spiHost = SPI2_HOST
};
static EPaperDisplay epd(200, 200, epdPins);
static Canvas canvas(epd);

// A UI interativa inteira (tela de tarefas, menus, configuracoes,
// assistente) vive na maquina de estados de App - main.cpp so cuida do que
// roda uma vez no boot (Wi-Fi, NTP), do wake por timer (caminho curto, sem
// App) e do caminho do sono (deep sleep), que mexem direto com esp_sleep e
// ficam fora do loop de botoes do App.
static App app(epd, canvas, settingsStore, codec, wifiMgr, rtc, shtc3);
static bool sleepPending = false;
static bool sleepDeferred = false;
static bool uiStarted = false;
static bool buttonQueueFailed = false;
static SleepGate sleepGate;
static TaskHandle_t buttonTask = nullptr;
RTC_DATA_ATTR static uint32_t rtcSleepEntries = 0;
// Ultima moldura mostrada antes do sono (memoria RTC lenta, 8 KB no S3). E a
// base do refresh parcial depois de um wake; magic/CRC invalidos (boot frio,
// queda de energia) levam a refresh completo, nunca parcial contra lixo.
RTC_DATA_ATTR static RetainedFrame rtcFrame;

// 2024-01-01 00:00 UTC: abaixo disso o relogio de sistema nunca foi acertado.
static constexpr time_t kValidEpoch = 1704067200;

static void printBootMetrics() {
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.printf("[Boot] reset_reason=%d wakeup=%d ext1_mask=0x%llx sleep_entries=%lu\n",
                (int)esp_reset_reason(), (int)esp_sleep_get_wakeup_cause(),
                (unsigned long long)esp_sleep_get_ext1_wakeup_status(), (unsigned long)rtcSleepEntries);
  const bool displayBusy = app.feedbackBusy();
  Serial.printf("[PowerState] codec_quiescent=%d epd_ready=%d epd_healthy=%d can_sleep=%d display_busy=%d\n",
                codec.quiescent(), displayBusy ? -1 : epd.ready(), displayBusy ? -1 : epd.healthy(),
                app.canSleep(), displayBusy);
  Serial.printf("[BootMetrics] entry_us=%lu button_observed_us=%lu settings_ready_us=%lu audio_ready_us=%lu first_block_us=%lu intent_us=%lu checkpoint_us=%lu display_ready_us=%lu ui_ready_us=%lu valid_audio_us=unmeasured heap_internal=%u largest_internal=%u psram_free=%u\n",
                (unsigned long)BootTrace::get(BootTrace::Entry),
                (unsigned long)BootTrace::get(BootTrace::ButtonObserved),
                (unsigned long)BootTrace::get(BootTrace::SettingsReady),
                (unsigned long)BootTrace::get(BootTrace::AudioReady),
                (unsigned long)BootTrace::get(BootTrace::FirstBlock),
                (unsigned long)BootTrace::get(BootTrace::IntentResolved),
                (unsigned long)BootTrace::get(BootTrace::FirstCheckpoint),
                (unsigned long)BootTrace::get(BootTrace::DisplayReady),
                (unsigned long)BootTrace::get(BootTrace::UiReady),
                heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
#endif
}

static bool readRtc(RtcDateTime &now) {
  now = RtcDateTime();
  return rtc.getDateTime(now) && now.year >= 2024;
}

static Todo::RefreshConfig refreshConfig() {
  const Settings &cfg = settingsStore.get();
  Todo::RefreshConfig rc;
  rc.refreshMinutes = cfg.refreshMinutes;
  rc.fetchMinutes = cfg.fetchMinutes;
  rc.activeStartHour = cfg.activeStartHour;
  rc.activeEndHour = cfg.activeEndHour;
  return rc;
}

// O relogio de sistema tambem precisa existir antes de qualquer conexao.
// O PCF85063 guarda hora local (UTC-3, TZ=BRT3); a conversao deixa
// time(nullptr) em UTC. Devolve se o RTC tinha hora valida.
static bool setSystemClockFromRtc() {
  setenv("TZ", "BRT3", 1);
  tzset();
  RtcDateTime bootTime;
  if (!readRtc(bootTime)) return false;
  struct tm value = {};
  value.tm_year = bootTime.year - 1900; value.tm_mon = bootTime.month - 1;
  value.tm_mday = bootTime.day; value.tm_hour = bootTime.hour;
  value.tm_min = bootTime.minute; value.tm_sec = bootTime.second;
  const time_t epoch = mktime(&value);
  if (epoch <= 0) return false;
  struct timeval tv = {epoch, 0};
  settimeofday(&tv, nullptr);
  return true;
}

static RtcDateTime rtcFromLocal(const struct tm &timeinfo) {
  RtcDateTime dt;
  dt.year = timeinfo.tm_year + 1900;
  dt.month = timeinfo.tm_mon + 1;
  dt.day = timeinfo.tm_mday;
  dt.hour = timeinfo.tm_hour;
  dt.minute = timeinfo.tm_min;
  dt.second = timeinfo.tm_sec;
  return dt;
}

// Desenha a tela de tarefas do repouso e guarda a moldura na memoria RTC.
// Completo (init + base, pisca) quando a politica pede ou a ultima tela nao
// era a Home; parcial nos demais. panelShowsFrame: wake por timer, com o
// controlador desligado e o painel ainda mostrando rtcFrame (a base parcial
// e restaurada dela, sem flash). Sem painel, a moldura e invalidada para o
// proximo refresh ser completo.
static bool showRestScreen(const Todo::Cache &cache, bool lastScreenWasHome, bool panelShowsFrame,
                           bool &full) {
  RtcDateTime now;
  const bool timeValid = readRtc(now);
  const Todo::RestRefresh plan = Todo::restRefresh(now, timeValid, retainedValid(rtcFrame), rtcFrame.fullDay,
                                                   rtcFrame.partials, lastScreenWasHome);
  const bool awake = epd.ready();
  full = plan.full || (!awake && !panelShowsFrame);
  bool shown = false;
  if (awake && !full) {
    App::paintTodo(canvas, cache, settingsStore.get(), rtc, shtc3, false);
    shown = epd.displayPart();
  } else if (epd.healthy()) {
    if (!awake) {
      power.epdOn();
      delay(10);
    }
    if (epd.init()) {
      App::paintTodo(canvas, cache, settingsStore.get(), rtc, shtc3, false);
      shown = full ? epd.displayPartBaseImage()
                   : epd.restorePartialBase(rtcFrame.data) && epd.initPartial() && epd.displayPart();
    }
  }
  if (shown) retainedStore(rtcFrame, epd.buffer(), full, plan.dayKey);
  else rtcFrame.magic = 0;
  Serial.printf("[Rest] completo=%d mostrado=%d parciais=%u dia=%lu\n", full, shown,
                (unsigned)rtcFrame.partials, (unsigned long)plan.dayKey);
  return shown;
}

static bool prepareUi() {
  if (uiStarted) return epd.healthy();
  uiStarted = true;
  shtc3.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  bool ok = epd.ready(); // The audio-view worker (or the timer wake) may already have initialized it.
  if (!ok && epd.healthy()) {
    power.epdOn();
    delay(10);
    ok = epd.init();
    // Wake por botao: o painel ainda mostra a moldura guardada; ela vira a base
    // parcial sem flash. Sem moldura valida, imagem base completa (pisca).
    if (ok && retainedValid(rtcFrame)) ok = epd.restorePartialBase(rtcFrame.data) && epd.initPartial();
    else if (ok) { epd.clear(); ok = epd.displayPartBaseImage() && epd.initPartial(); }
  }
  if (ok) BootTrace::mark(BootTrace::DisplayReady);
  else { power.epdOff(); epd.invalidatePower(); Serial.println("[Display] Painel indisponivel; audio continua independente."); }
  return ok;
}

static void powerOnFeedbackDisplay() {
  power.epdOn();
  delay(10);
}

static void sampleButtons(void *) {
  TickType_t last = xTaskGetTickCount();
  for (;;) {
    buttons.sample();
    vTaskDelayUntil(&last, pdMS_TO_TICKS(5));
  }
}

static void onButtonEvent(BtnId id, BtnAction action) {
  if (sleepPending || buttonQueueFailed) return;
  if (action == BtnAction::PressDown) sleepDeferred = false;
  const uint32_t dispatchedMs = millis();
  const uint32_t observedMs = buttons.lastEventObservedMs();
  app.onButton(id, action);
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.printf("[Button] id=%u action=%u observed_ms=%lu dispatched_ms=%lu max_gap_ms=%lu gaps=%lu\n",
                (unsigned)id, (unsigned)action, (unsigned long)observedMs,
                (unsigned long)dispatchedMs, (unsigned long)buttons.maxSampleGapMs(),
                (unsigned long)buttons.sampleGapCount());
#else
  (void)dispatchedMs;
  (void)observedMs;
#endif
}

static void drawWifiSetupScreen(const String &line1, const String &line2) {
  canvas.clear(EPD_WHITE);
  canvas.drawText(8, 8, "configurar wi-fi", EPD_BLACK, FONT_EMPHASIS);
  canvas.drawFastHLine(8, 30, 184, EPD_BLACK);
  canvas.drawWrappedText(8, 42, line1.c_str(), EPD_BLACK, FONT_BODY, 184, 18);
  canvas.drawWrappedText(8, 96, line2.c_str(), EPD_BLACK, FONT_BODY, 184, 18);
  canvas.drawFastHLine(8, 178, 184, EPD_BLACK);
  canvas.drawText(8, 181, "BOOT longo: usar offline", EPD_BLACK, FONT_BODY);
  epd.displayPart();
}

static bool g_skipWifiSetup = false;
static bool g_ntpPending = false;
static uint32_t g_ntpPollAt = 0;
static void onWifiSetupButtonEvent(BtnId id, BtnAction action) {
  if (id == BtnId::Boot && action == BtnAction::LongPress) {
    g_skipWifiSetup = true;
  }
}

// O PCF85063 nao tem como saber a hora certa sozinho - so acerta com
// ajuda de fora. O NTP e iniciado ao conectar, sem bloquear a sincronizacao;
// serviceNtpRtc grava o RTC quando a hora de sistema estiver disponivel.
static void syncRtcFromNtp() {
  configTime(-3 * 3600, 0, "pool.ntp.org", "time.google.com");
  g_ntpPending = true;
  g_ntpPollAt = 0;
}
static void serviceNtpRtc() {
  if (!g_ntpPending || millis() - g_ntpPollAt < 1000) return;
  g_ntpPollAt = millis();
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 1)) return;

  const RtcDateTime dt = rtcFromLocal(timeinfo);
  if (!rtc.setDateTime(dt)) return;
  g_ntpPending = false;
  Serial.printf("RTC sincronizado via NTP: %04u-%02u-%02u %02u:%02u:%02u\n", dt.year, dt.month,
                dt.day, dt.hour, dt.minute, dt.second);
}

// NTP sincrono do wake por timer (o SNTP ja foi iniciado por configTime): espera
// a sincronizacao (status COMPLETED) ou, com o relogio invalido antes, a hora
// passar de 2024-01-01. Entao grava o RTC com a hora local.
static bool syncRtcFromNtpBlocking(bool clockWasValid, uint32_t timeoutMs) {
  const uint32_t started = millis();
  while (millis() - started < timeoutMs) {
    const bool synced = sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED;
    if (synced || (!clockWasValid && time(nullptr) > kValidEpoch)) {
      const time_t t = time(nullptr);
      struct tm local;
      if (t <= kValidEpoch || !localtime_r(&t, &local)) return false;
      return rtc.setDateTime(rtcFromLocal(local));
    }
    delay(50);
  }
  return false;
}

// O assistente e o TodoJob conectam de tarefas proprias e podem se sobrepor
// (BOOT longo durante uma atualizacao): um connect por vez. A espera e em
// fatias de 50 ms, nunca um bloqueio sem prazo (o TodoJob distingue fim de
// trabalho por eTaskGetState/finished).
static SemaphoreHandle_t g_connectLock = nullptr;
static bool connectExclusive(uint32_t timeoutMs) {
  if (!g_connectLock) return wifiMgr.connect(settingsStore, timeoutMs);
  const uint32_t started = millis();
  while (xSemaphoreTake(g_connectLock, pdMS_TO_TICKS(50)) != pdTRUE)
    if (millis() - started >= 30000) return false;
  const bool ok = wifiMgr.connect(settingsStore, timeoutMs);
  xSemaphoreGive(g_connectLock);
  return ok;
}

// Callback que o App chama sob demanda (menu Wi-Fi) pra ligar o radio,
// escanear e conectar na rede salva mais forte por perto. Aproveita a
// conexao pra tambem acertar o relogio via NTP.
static bool onConnectRequested() {
  app.prepareMainUi();
  bool ok = connectExclusive(15000);
  if (ok && wifiMgr.isConnected()) syncRtcFromNtp();
  return ok;
}

// Callback do worker: não manipula tela/botões.
static bool onAssistantConnectRequested() {
  return connectExclusive(15000);
}

// Connect do TodoJob: roda na tarefa do job (core 0), como o do assistente.
// WifiManager::connect so espera por polling com delay.
static bool onTodoConnectRequested() {
  return connectExclusive(12000);
}

// Callback que o App chama a partir do menu Wi-Fi ("Portal") pra
// configurar chaves e gateway (campos longos demais pro teclado de 2
// botoes) ou cadastrar Wi-Fi pelo celular. Sobe o Access Point, mostra a tela
// de instrucoes e bloqueia ate BOOT longo (ou ate o portal salvar, que
// reinicia o ESP sozinho).
static void onPortalRequested() {
  app.prepareMainUi();
  g_skipWifiSetup = false;
  buttons.setCallback(onWifiSetupButtonEvent);
  wifiMgr.startApPortal(settingsStore);

  String line1 = "Rede: " + wifiMgr.apName();
  String line2 = "Acesse http://" + WiFi.softAPIP().toString() + " pelo celular";
  drawWifiSetupScreen(line1, line2);

  while (!g_skipWifiSetup) {
    wifiMgr.loop();
    buttons.poll();
    delay(5);
  }

  wifiMgr.disconnect();
  buttons.setCallback(onButtonEvent);
  Serial.println("Portal de configuracao fechado.");
}

// Roda so no boot frio. No uso normal o radio fica desligado (WIFI_OFF) e so
// liga sob demanda (ver onConnectRequested/onPortalRequested acima) -
// o portal automatico aqui e so pro PRIMEIRO uso, quando ainda nao ha
// nenhuma rede Wi-Fi salva (sem isso nao haveria como conectar pela
// primeira vez).
static void runWifiSetup() {
  if (settingsStore.get().wifiNetworkCount != 0) {
    WiFi.mode(WIFI_OFF);
    Serial.println("Wi-Fi desligado - conecta sob demanda (menu Wi-Fi ou assistente).");
    return;
  }

  Serial.println("Primeiro uso: nenhuma rede salva, abrindo portal.");
  onPortalRequested();
}

// Arma os dois wakes de todo sono: os botoes (ext1, nivel baixo, como antes)
// e o timer da proxima atualizacao da tela, calculado na hora de dormir.
static bool armWakeSources() {
  bool ok = true;
  for (int pin : {PIN_BTN_BOOT, PIN_BTN_PWR}) {
    ok = (rtc_gpio_pullup_en((gpio_num_t)pin) == ESP_OK) && ok;
    ok = (rtc_gpio_pulldown_dis((gpio_num_t)pin) == ESP_OK) && ok;
  }
  ok = ok && esp_sleep_enable_ext1_wakeup((1ULL << PIN_BTN_BOOT) | (1ULL << PIN_BTN_PWR),
                                          ESP_EXT1_WAKEUP_ANY_LOW) == ESP_OK;
  RtcDateTime now;
  const bool timeValid = readRtc(now);
  const uint32_t seconds = Todo::secondsUntilNextWake(refreshConfig(), now, timeValid);
  ok = ok && esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(seconds) * 1000000ULL) == ESP_OK;
  Serial.printf("[Sleep] wake por timer em %lus (relogio %s)\n", (unsigned long)seconds,
                timeValid ? "valido" : "invalido");
  return ok;
}

// Trava os 3 rails de energia (EPD/AUDIO/VBAT) no estado atual durante
// o deep sleep. Sem isso nada garante que o pino continua no "off" que
// acabamos de escrever - GPIOs comuns podem flutuar durante o sono e
// isso poderia reenergizar EPD/audio por horas de standby. O
// gpio_hold_dis() correspondente fica no inicio do setup(), antes de
// qualquer power.XOn()/XOff() - sem ele a tela nunca mais ligaria.
//
// Deep sleep already powers flash down in IDF 4.4. This configuration is
// specific to deep sleep, never reused for asynchronous light-sleep wake.
static bool holdPowerRailsAndSleep() {
  if (gpio_hold_en((gpio_num_t)PIN_EPD_PWR) != ESP_OK ||
      gpio_hold_en((gpio_num_t)PIN_AUDIO_PWR) != ESP_OK ||
      gpio_hold_en((gpio_num_t)PIN_VBAT_PWR) != ESP_OK) return false;
  gpio_deep_sleep_hold_en();

  // So os dominios que sabemos que nao precisamos - RTC_SLOW_MEM fica
  // ligado no default (guarda os RTC_DATA_ATTR, ex. rtcSleepEntries e rtcFrame).
  if (esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_FAST_MEM, ESP_PD_OPTION_OFF) != ESP_OK ||
      esp_sleep_pd_config(ESP_PD_DOMAIN_XTAL, ESP_PD_OPTION_OFF) != ESP_OK ||
      esp_sleep_pd_config(ESP_PD_DOMAIN_VDDSDIO, ESP_PD_OPTION_OFF) != ESP_OK) return false;

  // Park SPI only once every fallible sleep configuration has succeeded. A
  // rejected sleep can then restore the panel without broken pin routing.
  for (int pin : {PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_SCK, PIN_EPD_MOSI, PIN_EPD_BUSY})
    pinMode(pin, INPUT);
  ++rtcSleepEntries;
  esp_deep_sleep_start();
}

// Desfaz holds e o modo RTC dos botoes quando a configuracao do sono falhou.
static void undoSleepConfig() {
  gpio_deep_sleep_hold_dis();
  gpio_hold_dis((gpio_num_t)PIN_EPD_PWR);
  gpio_hold_dis((gpio_num_t)PIN_AUDIO_PWR);
  gpio_hold_dis((gpio_num_t)PIN_VBAT_PWR);
  rtc_gpio_deinit((gpio_num_t)PIN_BTN_BOOT);
  rtc_gpio_deinit((gpio_num_t)PIN_BTN_PWR);
}

// Prepara o repouso: desenha a tela de tarefas (o painel e biestavel, a
// imagem fica sem energia), guarda a moldura e desliga EPD e audio. O deep
// sleep acontece no loop, depois da soltura dos botoes, com ext1 e timer.
static void enterScreensaver() {
  if (sleepPending) return;
  if (!app.canSleep()) {
    if (app.feedbackBusy() && !app.isAudioActive()) sleepDeferred = true;
    return;
  }
  sleepDeferred = false;
  const bool homeOnPanel = app.lastScreenWasHome(); // antes de ensureUi limpar o estado de feedback
  app.finishFeedback();
  sleepPending = true;
  sleepGate.reset();
  buttons.suppressUntilRelease(BtnId::Boot);
  buttons.suppressUntilRelease(BtnId::Pwr);
  wifiMgr.disconnect();
  codec.end();
  Serial.println("[Sleep] Preparando repouso; aguardando soltura dos botoes.");

  app.prepareMainUi();
  bool full = false;
  showRestScreen(app.todoCache(), homeOnPanel, false, full);
  power.epdOff();
  epd.invalidatePower();
  power.audioOff();
}

static volatile bool g_timerWakePress = false;
static void IRAM_ATTR onTimerWakePress() { g_timerWakePress = true; }

// Wake por timer: caminho curto, sem audio, App, portal nem TodoJob. Busca a
// lista quando vencida (ou com o relogio invalido, para o NTP acerta-lo),
// redesenha a tela de tarefas e volta a dormir com ext1 e timer armados.
// Devolve false, sem dormir, se BOOT ou PWR foi apertado durante o caminho
// (ou a configuracao do sono falhou): o setup() segue o boot normal ate a Home.
static bool runTimerWake() {
  // Um toque curto durante a busca ou o refresh tambem conta (ISR de borda).
  for (int pin : {PIN_BTN_BOOT, PIN_BTN_PWR}) {
    rtc_gpio_deinit((gpio_num_t)pin);
    pinMode(pin, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(pin), onTimerWakePress, FALLING);
  }
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.begin(115200);
#endif
  if (psramFound()) heap_caps_malloc_extmem_enable(512);
  settingsStore.begin();
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  Wire.setTimeOut(50);
  rtc.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  const bool clockValid = setSystemClockFromRtc();
  const bool mounted = LittleFS.begin(false);
  Todo::Cache cache;
  if (mounted) Todo::loadCache(LittleFS, cache);
  shtc3.begin(PIN_I2C_SDA, PIN_I2C_SCL); // bateria e SHTC3 sao lidos ao desenhar

  const Settings &cfg = settingsStore.get();
  const int64_t nowEpoch = static_cast<int64_t>(time(nullptr));
  const bool fetch = Todo::timerWakeShouldFetch(refreshConfig(), nowEpoch, cache, clockValid,
                                                App::todoConfigured(cfg));
  if (fetch) {
    if (wifiMgr.connect(settingsStore, 12000)) {
      configTime(-3 * 3600, 0, "pool.ntp.org", "time.google.com"); // SNTP corre junto do todo_list
      Todo::refreshTodo(cfg, cache, nowEpoch);
      if (syncRtcFromNtpBlocking(clockValid, 5000) && !clockValid) {
        // A busca foi carimbada com o relogio invalido; usa a hora acertada.
        cache.attemptAt = static_cast<int64_t>(time(nullptr));
        if (cache.status == Todo::FetchStatus::Ok) cache.fetchedAt = cache.attemptAt;
      }
    } else {
      // Como o TodoJob sem conexao: lista e fetchedAt intactos, tela mostra "offline".
      cache.status = Todo::FetchStatus::Offline;
      cache.attemptAt = nowEpoch;
    }
    if (mounted) Todo::saveCache(LittleFS, cache);
    wifiMgr.disconnect();
  }

  bool full = false;
  const bool shown = showRestScreen(cache, true, true, full);
  for (int pin : {PIN_BTN_BOOT, PIN_BTN_PWR}) detachInterrupt(digitalPinToInterrupt(pin));
  const bool pressed = g_timerWakePress || digitalRead(PIN_BTN_BOOT) == LOW || digitalRead(PIN_BTN_PWR) == LOW;
  Serial.printf("[TimerWake] busca=%d status=%d completo=%d mostrado=%d botao=%d\n", fetch,
                static_cast<int>(cache.status), full, shown, pressed);
  if (pressed) {
    if (shown && full) epd.initPartial(); // a UI acordada usa refresh parcial
    return false;
  }

  power.epdOff();
  epd.invalidatePower();
  if (armWakeSources()) holdPowerRailsAndSleep();
  undoSleepConfig(); // so chega aqui se a configuracao do sono falhou
  Serial.println("[TimerWake] Falha na configuracao do sono; seguindo o boot normal.");
  return false;
}

void setup() {
  BootTrace::mark(BootTrace::Entry);
  // Safe levels must be preloaded BEFORE releasing previous sleep holds.
  power.begin();
  gpio_hold_dis((gpio_num_t)PIN_EPD_PWR);
  gpio_hold_dis((gpio_num_t)PIN_AUDIO_PWR);
  gpio_hold_dis((gpio_num_t)PIN_VBAT_PWR);
  gpio_deep_sleep_hold_dis();
  const auto wake = esp_sleep_get_wakeup_cause();
  // Wake por timer redesenha e dorme de novo; so volta aqui se um botao pediu a Home.
  const bool timerWakeInterrupted = wake == ESP_SLEEP_WAKEUP_TIMER && !runTimerWake();
  const uint64_t wakePins = wake == ESP_SLEEP_WAKEUP_EXT1 ? esp_sleep_get_ext1_wakeup_status() : 0;
  rtc_gpio_deinit((gpio_num_t)PIN_BTN_BOOT);
  rtc_gpio_deinit((gpio_num_t)PIN_BTN_PWR);
  buttons.begin(PIN_BTN_BOOT, PIN_BTN_PWR, onButtonEvent);
  const bool pwrWake = (wakePins & (1ULL << PIN_BTN_PWR)) ||
                       (wakePins && digitalRead(PIN_BTN_PWR) == LOW);
  const bool captureWake = wakeIntent(wakePins & (1ULL << PIN_BTN_BOOT), pwrWake,
                                      digitalRead(PIN_BTN_PWR) == LOW) == WakeIntent::Capture;
  if (captureWake) buttons.latchWake(BtnId::Boot);
  else if (pwrWake || timerWakeInterrupted) {
    // O gesto que acordou (ou interrompeu o wake por timer) so leva a Home:
    // nunca abre a captura do assistente nem vira uma segunda acao.
    buttons.suppressUntilRelease(BtnId::Boot);
    buttons.suppressUntilRelease(BtnId::Pwr);
  }
  BootTrace::mark(BootTrace::ButtonObserved);
  buttons.useExternalSampling(true);
  if (xTaskCreatePinnedToCore(sampleButtons, "buttons", 2048, nullptr, 6, &buttonTask, 1) != pdPASS) {
    buttons.useExternalSampling(false); // explicit degraded mode, never fake old ticks
    Serial.println("[Buttons] Sem task de amostragem; usando polling limitado.");
  }
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.begin(115200);
#endif
  // Alocacoes de Strings/cJSON/mbedTLS >= 512B usam PSRAM, preservando SRAM DMA para esp-sha/I2S/BLE.
  if (psramFound()) heap_caps_malloc_extmem_enable(512);
  Serial.println("=================================");
  Serial.printf("[Boot] reset_reason=%d wakeup=%d\n", (int)esp_reset_reason(), (int)esp_sleep_get_wakeup_cause());
  Serial.println("Painel de Tarefas");
  Serial.println("=================================");

  settingsStore.begin();
  BootTrace::mark(BootTrace::SettingsReady);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
  Wire.setTimeOut(50);
  if (!app.beginFeedback(powerOnFeedbackDisplay))
    Serial.println("[DisplayFeedback] Worker indisponivel; captura permanece prioritaria.");
  if (captureWake) app.prepareWakeCapture();
  if (!rtc.begin(PIN_I2C_SDA, PIN_I2C_SCL))
    Serial.println("!! AVISO: RTC PCF85063 nao respondeu no I2C.");
  setSystemClockFromRtc();
  // Cache da lista de tarefas; sem formatacao automatica (como antes).
  if (!LittleFS.begin(false)) Serial.println("[Storage] LittleFS indisponivel; lista so em memoria.");
  g_connectLock = xSemaphoreCreateMutex();
  app.setTodoConnect(onTodoConnectRequested);
  app.begin(enterScreensaver, onConnectRequested, onPortalRequested, onAssistantConnectRequested,
            prepareUi, captureWake);
  // Waking must never divert PWR->Home into onboarding. The first-use
  // portal (no saved Wi-Fi) runs only on a cold boot; menus keep it.
  if (wake == ESP_SLEEP_WAKEUP_UNDEFINED) runWifiSetup();
}

void loop() {
  if (buttons.eventsLost()) {
    // Losing a release must not leave an unbounded PTT session. Do not
    // dispatch stale commands after overflow; sleep is still explicit/guarded.
    buttonQueueFailed = true;
    app.handleButtonOverflow();
    buttons.discardEvents();
    buttons.suppressUntilRelease(BtnId::Boot);
    buttons.suppressUntilRelease(BtnId::Pwr);
    buttonQueueFailed = false;
    Serial.println("[Buttons] Fila excedida; gesto cancelado explicitamente.");
  }
  buttons.poll();
  if (sleepDeferred && app.canSleep()) enterScreensaver();
  if (sleepPending) {
    const bool released = digitalRead(PIN_BTN_BOOT) == HIGH && digitalRead(PIN_BTN_PWR) == HIGH;
    if (sleepGate.ready(millis(), released, app.canSleep())) {
      bool ok = armWakeSources();
      if (ok) ok = holdPowerRailsAndSleep();
      // Only reached on a configuration error, never claim sleep succeeded.
      undoSleepConfig();
      sleepPending = false; uiStarted = false;
      // ready() describes the previous controller session, not retained RAM
      // after epdOff(). Rebuild the powered controller on a rejected sleep.
      power.epdOn();
      delay(10);
      if (epd.init()) {
        epd.clear();
        if (!epd.displayPartBaseImage() || !epd.initPartial()) power.epdOff();
      } else power.epdOff();
      prepareUi(); app.redrawHome();
      Serial.printf("[Sleep] Falha na configuracao (%d); aparelho permaneceu acordado.\n", ok);
    }
    delay(5);
    return;
  }
  // O TodoJob tambem usa o radio (outra tarefa): o servidor web espera.
  if (!app.isAudioActive() && !app.todoBusy()) wifiMgr.loop();
  serviceNtpRtc();
  app.loop();
#if ARDUINO_USB_CDC_ON_BOOT
  static String command;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n') {
      command.trim();
      if (command == "boot-metrics") { printBootMetrics(); Serial.println("[DiagDone] boot-metrics"); }
      else if (command == "feedback-cold") {
        const bool allowed = app.canSleep();
        if (allowed) {
          app.finishFeedback();
          power.epdOff();
          epd.invalidatePower();
          delay(20);
        }
        Serial.printf("[FeedbackTest] cold_started=%d\n", allowed && app.prepareWakeCapture());
        Serial.println("[DiagDone] feedback-cold");
      }
      else if (command == "sleep") {
        const bool accepted = app.canSleep();
        Serial.printf("[DiagDone] sleep requested=%d\n", accepted);
        if (accepted) enterScreensaver();
      }
      else if (command.length()) app.diagnosticCommand(command);
      command = "";
    } else if (c != '\r' && command.length() < 64) {
      command += c;
    }
  }
#endif
}
