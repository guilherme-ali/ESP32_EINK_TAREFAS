# Painel de tarefas — Plano 2: firmware

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Transformar o firmware no painel de tarefas na bateria: versão enxuta (assistente + Wi-Fi/portal), tela de tarefas como tela inicial e de repouso, atualização por timer, modo de edição pelos botões e assistente com a lista no contexto, usando `gemini-4-live`.

**Architecture:** Primeiro sai o código do gravador e da ponte BLE, com o build e os testes verdes a cada passo. Depois entra `src/todo/`, com peças puras testadas no host: cache da lista, política de wake, montagem da tela, cliente do gateway, controlador do modo de edição e contexto do assistente. `src/ui/todo_screen` desenha no `Canvas`. `EPaperDisplay::restorePartialBase` permite refresh parcial depois do sono, com a última moldura guardada na memória RTC. `main.cpp` ganha o caminho curto do wake por timer. O `App` passa a ter a tela de tarefas como Home e um `TodoJob` em segundo plano para as chamadas de rede.

**Tech Stack:** C++ (Arduino-ESP32 via PlatformIO `espressif32@6.10.0`, ESP32-S3), cJSON 1.7.17, testes de host com g++ (`C:\Strawberry\c\bin\g++.exe` ou `CXX`) e runners Python.

**Spec:** `docs/superpowers/specs/2026-12-04-painel-tarefas-design.md`, seções "Firmware", "Tela de tarefas", "Atualização na bateria", "Modo de edição pelos botões" e "Assistente".

**Depende de:** `docs/superpowers/plans/2026-12-04-painel-tarefas-1-gateway.md` concluído (repositório novo, ferramentas no gateway e no schema do firmware, `knownTool` estendido).

## Global Constraints

- Ao fim de cada tarefa ficam verdes: `pio run -e battery`, `pio run -e esp32-s3-devkitc-1`, `python tools/check_integrations.py` e `python tools/check_project.py`. Os comandos rodam na raiz do clone `C:/dev/ESP32_EINK_TAREFAS`.
- As chaves NVS (namespace `cfg`) dos campos que ficam **não mudam de nome**, para a configuração atual do aparelho sobreviver à gravação. Campos removidos só deixam de ser lidos.
- GPIO17 (`PIN_VBAT_PWR`) nunca vai a LOW. A sequência de `gpio_hold` dos trilhos antes do sono continua como está.
- Tela 200×200 a 1 bpp: 5000 bytes, bit 1 = branco, 25 bytes por linha, MSB primeiro.
- Constantes de layout já usadas: margem x=10, largura útil 180, cabeçalho em y=10, regra do cabeçalho em y=32, regra do rodapé em y=178, texto do rodapé em y=181. `FONT_BODY` e `FONT_EMPHASIS` têm 16 px.
- As fontes só cobrem Latin-1. "…" (U+2026) e "→" viram "?", então o truncamento usa `...`. "·" (U+00B7), "°" e as letras acentuadas funcionam.
- O RTC guarda hora **local** (`TZ=BRT3`), e `time(nullptr)` é UTC depois do `settimeofday` do boot.
- Modelos de voz: `gemini-4-live` (padrão) e `gemini-3.8-live` (reserva). Nenhum outro.
- Seções literais: `Casa`, `Trabalho`, `Mestrado`, com índices 0, 1 e 2 nessa ordem.
- Repositório público: textos neutros em testes e exemplos.
- Se o assistente passar a ler um campo novo de `Settings`, ele entra também no stub `test/host/assistant_host_platform.h:17-25`.

## Review Focus

1. **Wi-Fi cai no meio do `todo_list` de um wake por timer.** A tela continua com a lista anterior e mostra `offline`; nunca fica vazia. Teste: Task 8 (`refreshTodo` com transporte falhando).
2. **RTC inválido** (bateria trocada, sem NTP ainda). O topo mostra `--:--` sem data, e o próximo wake usa `refreshMinutes`, sem janela. Testes: Task 6 e Task 7.
3. **Texto de tarefa mais largo que a linha ou com emoji** (UTF-8 de 4 bytes). É truncado com `...` dentro da largura, sem cortar um caractere multibyte ao meio; o emoji aparece como `?`. Teste: Task 7 (`fitText`).
4. **Tarefa escolhida no modo de edição já foi concluída no PC.** `todo_done` volta `notFound`: a tela mostra "Tarefa não encontrada" por 3 s e volta à lista, com o cache intacto. Testes: Task 8 (`doneTask`) e Task 10 (controlador).
5. **Moldura da memória RTC inválida** depois de boot frio ou queda de energia (magic ou CRC errados). Faz refresh completo, nunca parcial contra lixo. Teste: Task 4 (`RetainedFrame`).

---

### Task 1: Remover ponte BLE, rota de rede, voz do celular, Opus e app Android

**Files:**
- Delete: `src/connectivity/` inteiro; `src/assistant/phone_voice.*`, `src/assistant/media_protocol.*`, `src/audio/voice_opus.*`; `companion-android/`; `tools/setup_opus.py`, `tools/scan_phone_relay.py`, `tools/android_companion_ui.py`
- Delete (testes): `test/host/relay_protocol_tests.cpp`, `phone_voice_tests.cpp`, `media_protocol_tests.cpp`, `voice_opus_check.py`, `voice_opus_setup_test.py`, `voice_opus_tests.cpp`, `voice_opus_stubs/`, `network_route_tests.cpp`, `network_route_tests_host.cpp`, `network_route_tests.md`, `network_route_policy_tests.cpp`, `network_route_tests_stubs/`
- Modify: `platformio.ini` (sem `lib_deps` NimBLE e sem `extra_scripts = post:tools/setup_opus.py`)
- Modify: `src/net/network_client.h/.cpp` (`connect` vira o caminho `connectDirect`; sai `isPhone` e todo despacho para `PhoneRelay`)
- Modify: `src/assistant/transport.cpp`, `src/assistant/assistant_job.cpp`, `src/assistant/platform.h` (ficam só os ramos Wi-Fi/PCM: sem `PhoneVoice`, `mediaBitrate_ = 0`, pilha `as_live` de 16384, `bufferedAudio = false`)
- Modify: `src/main.cpp` (`onConnectRequested`/`onAssistantConnectRequested` chamam `wifiMgr.connect(settingsStore, 15000)`; saem `NetworkRoute::configure/finish`)
- Modify: `src/app/app.h/.cpp` (sai a tela `PhonePairing`, o item "Parear celular (BLE)" e os comandos seriais de benchmark de rota/mídia; `NetworkRoute::online()` vira `WiFi.status() == WL_CONNECTED`; `finish*` vira `wifiMgr_.disconnect()`)
- Modify: `src/net/settings.h/.cpp` (saem `bleFallbackEnabled`, `blePasskey` e `savePhone`), `src/net/wifi_mgr.cpp` (sai a seção BLE do formulário e a validação do PIN)
- Modify (testes): `connectivity_settings_tests.cpp` (saem os casos de `savePhone`), `assistant_check.py` (saem os builds `media_protocol_tests` e `phone_voice_tests`), `tools/check_integrations.py` (saem as suítes de relay/rota e `voice_opus_check`), `assistant_host_platform.h:115` (sai o stub `NetworkRoute`), `test/host/README.md`; em `check_integrations.py` sai também a opção `--android`

**Interfaces:**
- Produces: conexão só por Wi-Fi, com `ConnectFn` = `wifiMgr.connect(settingsStore, 15000)`.

- [ ] **Step 1: Registrar a linha de base:** rodar os 4 comandos das Global Constraints, todos verdes antes de mexer.
- [ ] **Step 2: Apagar os arquivos e ajustar os usuários** listados acima.
- [ ] **Step 3: Conferir que nada sobrou**

Run: `git grep -n -E "PhoneRelay|NetworkRoute|NimBLE|voice_opus|phone_voice|media_protocol|setup_opus" -- src test tools platformio.ini`
Expected: nenhuma linha.

- [ ] **Step 4: Rodar os 4 comandos das Global Constraints**
Expected: verdes. Os casos de BLE/Opus de `assistant_runtime_tests` (por exemplo `blePlaybackCanStartBeforeSocketTeardown`) saem junto; os de Wi-Fi/PCM ficam intactos.

- [ ] **Step 5: Commit** — `git add -A && git commit -m "refactor: remove ponte BLE, rota de rede, Opus e app Android"`

---

### Task 2: Remover gravador, notas, sincronização, Drive, transcrição, reprodução e wallpapers

**Files:**
- Delete: `src/audio/recorder.*`, `src/audio/player.*`, `src/audio/power_selftest.*`, `src/audio/wav.h`; `src/storage/`; `src/sync/`; `src/net/gdrive.*`, `src/net/stt.*`, `src/net/gemini_client.*`, `src/net/json_utils.*`; `src/assistant/note_export.*`; `src/ui/wallpapers.h`, `src/ui/lockscreen.*`; `tools/check_littlefs_recording.py`, `tools/gen_wallpapers.py`, `tools/img2header.py`; `test/VALIDACAO_GRAVACAO_LONGA.md`, `test/VALIDACAO_SYNC.md`
- Delete (testes): `test/host/host_tests.cpp`, `storage_tests.cpp`, `gemini_tests.cpp`, `fixtures.h`, `progress_tests.cpp`, `recorder_tests.cpp`, `littlefs_recording_tests.cpp`, `power_selftest_check.py`, `power_selftest_tests.cpp`, `power_selftest_stubs/`
- Rename: `test/host/recorder_stubs/` → `test/host/capture_session_stubs/` (os stubs de `esp_heap_caps`/`esp_timer` que a captura usa)
- Modify: `tools/check_integrations.py` (sai `power_selftest_check.py`)
- Create: `test/host/capture_session_tests.cpp` (os casos de `CaptureSession` **movidos** de `recorder_tests.cpp`, por exemplo :128 e :467-565; é a única cobertura da captura do assistente) e `test/host/http_client_tests.cpp` (os casos de `HttpClient` movidos de `host_tests.cpp`; o `transport.cpp` usa `readResponse`)
- Create: `src/net/model_probe.h/.cpp` e `test/host/model_probe_tests.cpp`
- Modify: `tools/check_project.py` (`SOURCES` = `src/net/http_client.cpp`, `src/net/settings.cpp`; suítes `http_client_tests`, `capture_session_tests` com `src/audio/capture_session.cpp` e `model_probe_tests`; saem as demais)
- Modify: `test/host/audio_codec_check.py` e `audio_codec_lifecycle_tests.cpp` (sem `player.cpp`; saem só os casos do `Player`)
- Modify: `src/main.cpp` (sem `NotesStore`, `Recorder`, `Player`, `SttClient`, `GDriveClient`, `LockScreen`, `runDrivePairingIfNeeded`; o portal de primeiro uso abre só quando não há Wi-Fi salvo; antes de dormir não desenha nada novo)
- Modify: `src/app/app.h/.cpp` (construtor `App(EPaperDisplay&, Canvas&, SettingsStore&, AudioCodec&, WifiManager&, Rtc&, Shtc3&)`; saem as telas Recording, Saving, NotesList, NoteDetail, ConfirmDeleteOne, TextViewer, ConfirmDeleteAll, SyncResult, SyncBusy e ExportBusy; menu raiz provisório: Wi-Fi, Configurações, Sobre; Configurações: Ganho microfone, Volume, Tempo p/ dormir, Mostrar temp/umid, Voltar; BOOT curto na Home fica sem ação até a Task 9)
- Modify: `src/ui/screens.h/.cpp` (`drawHome` e `drawAbout` sem contagem de notas e sem espaço de armazenamento de notas)
- Modify: `src/net/wifi_mgr.cpp` (saem as rotas `/notes` e `/note` e o include de `note_files.h`)

**Interfaces:**
- Produces: `bool ModelProbe::liveModelAvailable(const char *apiKey, const char *model, uint32_t timeoutMs)`. Faz `GET https://generativelanguage.googleapis.com/v1beta/models/<model>` com o cabeçalho `x-goog-api-key` por `NetworkClient` + `HttpClient::readResponse` e devolve `true` só com status 200 e `supportedGenerationMethods` contendo `"bidiGenerateContent"`. Substitui `SttNet::requestJson` em `App::probeAssistantModels`.

- [ ] **Step 1: Escrever `model_probe_tests.cpp`** com o stub `Host::responses` de `test/host/stubs/WiFiClientSecure.h`:
  - `200` com `{"supportedGenerationMethods":["bidiGenerateContent"]}` → `true`, e o pedido gravado contém `GET /v1beta/models/gemini-4-live` e `x-goog-api-key: k`;
  - `200` com `["generateContent"]` → `false`;
  - `404` → `false`;
  - modelo com `/` ou espaço → `false` sem conexão (`Host::connectionHosts` vazio).
- [ ] **Step 2: Rodar `python tools/check_project.py`** — Expected: FAIL em `model_probe_tests` (arquivo `model_probe.h` ausente).
- [ ] **Step 3: Apagar, mover os testes de `CaptureSession`/`HttpClient`, implementar `model_probe` e ajustar os usuários** listados acima.
- [ ] **Step 4: Conferir que nada sobrou**

Run: `git grep -n -E "Recorder|NotesStore|NoteFiles|SyncJob|GDrive|SttClient|SttNet|GeminiClient|NoteExport|WALLPAPER|LockScreen|json_utils" -- src test tools`
Expected: nenhuma linha.

- [ ] **Step 5: Rodar os 4 comandos das Global Constraints** — Expected: verdes; `capture_session_tests` e `http_client_tests` passam com os casos movidos.
- [ ] **Step 6: Commit** — `git add -A && git commit -m "refactor: remove gravador, notas, sync, Drive e transcrição"`

---

### Task 3: Configurações enxutas, portal e Gemini 4 Live

**Files:**
- Modify: `src/net/settings.h/.cpp`, `src/net/wifi_mgr.cpp`, `src/assistant/live_protocol.cpp:60-66,119`, `src/app/app.cpp` (candidatos do probe)
- Test: `test/host/connectivity_settings_tests.cpp`, `test/host/assistant_protocol_tests.cpp`

**Interfaces:**
- Produces, em `Settings`:
  - saem `sttEndpoint`, `sttModel`, `summaryModel`, `sttAutoModel`, `geminiFreeOnly`, `drive*`, `autoSyncEnabled`, `audioSampleRateHz` e `wallpaperChoice`;
  - ficam `sttApiKey` (chave Gemini, chave NVS `sttApiKey`) e `geminiFreeConfirmed` (`freeConfirmed`);
  - entram `uint16_t refreshMinutes = 30`, `uint16_t fetchMinutes = 120`, `uint8_t activeStartHour = 7`, `uint8_t activeEndHour = 23` (chaves NVS `refreshMin`, `fetchMin`, `activeStart`, `activeEnd`);
  - `assistantModel` vazio na NVS passa a valer `"gemini-4-live"`.
- Produces, em `SettingsStore`:
  - `bool saveGeminiKey(const char *apiKey)`: trocar a chave zera `geminiFreeConfirmed`, como `saveStt` fazia;
  - `bool saveFreeConfirmed(bool)`;
  - `bool saveMicGain(float db)` (chave NVS `micGain`), que substitui `saveAudio`. A captura do assistente usa a constante 16000 Hz onde lia `audioSampleRateHz`;
  - `bool saveRefresh(uint16_t refreshMinutes, uint16_t fetchMinutes, uint8_t startHour, uint8_t endHour)`, que aceita `10 ≤ refresh ≤ 240`, `refresh ≤ fetch ≤ 1440` e `0 ≤ start < end ≤ 24`;
  - saem `saveStt`, `saveAiPolicy`, `saveDrive*`, `saveAudio`, `saveAutoSync` e `saveWallpaperChoice`.
- Produces: `Assistant::allowedModel` aceita só `gemini-4-live` e `gemini-3.8-live`; `setupJson` anota `"behavior":"BLOCKING"` nas declarações para **os dois**, sem `thinking_level`.

Portal (HTML com `meta charset='utf-8'`), na ordem:
1. Wi-Fi (`ssid`, `pass`).
2. `<h3>Gemini</h3>`, com o campo `gemini_key` (password) e o rótulo exato `Chave Gemini (deixe em branco p/ manter)`. O checkbox `free_confirmed` tem o rótulo exato `Confirmo que esta chave pertence a projeto gratuito, sem faturamento pago. Na camada gratuita, o Google pode usar o conteúdo para melhorar os produtos.`
3. `<h3>Assistente por voz</h3>`, com `assistant_on`, `assistant_model` (placeholder `gemini-4-live`), `assistant_gateway`, `assistant_token` e `assistant_zone`. O texto de ajuda exato é `Permitidos: gemini-4-live (padrão) e gemini-3.8-live. Sem fallback pago.`
4. `<h3>Atualização da tela</h3>`, com `refresh_min`, `fetch_min`, `active_start` e `active_end`.

`handleSave` chama `saveGeminiKey` só quando `gemini_key` não está vazio e deixa de chamar `saveStt`/`saveDriveApp`. O AP passa a se chamar `Tarefas-%02X%02X`.

- [ ] **Step 1: Testes que falham**

```cpp
// connectivity_settings_tests.cpp
CHECK(store.saveAssistant(true, "gemini-4-live", url, token, "America/Sao_Paulo"));
CHECK(store.saveAssistant(true, "models/gemini-3.8-live", url, token, "America/Sao_Paulo"));
CHECK(!store.saveAssistant(true, "gemini-3.1-flash-live-preview", url, token, "America/Sao_Paulo"));
CHECK(store.saveRefresh(30, 120, 7, 23)); CHECK(store.get().fetchMinutes == 120);
CHECK(!store.saveRefresh(5, 120, 7, 23)); CHECK(!store.saveRefresh(60, 30, 7, 23));
CHECK(!store.saveRefresh(30, 120, 23, 7)); CHECK(!store.saveRefresh(30, 120, 7, 25));
CHECK(store.saveFreeConfirmed(true) && store.saveGeminiKey("outra") && !store.get().geminiFreeConfirmed);
// boot com NVS vazia: assistantModel == "gemini-4-live", refreshMinutes == 30, activeEndHour == 23

// assistant_protocol_tests.cpp (jsonTests)
CHECK(allowedModel("gemini-4-live", true)); CHECK(!allowedModel("gemini-3.1-flash-live-preview", true));
for (const char *m : {"gemini-4-live", "gemini-3.8-live"}) {
  auto j = json(setupJson(m, true, "America/Sao_Paulo", 0, true));
  CHECK(printJson(field(field(j.get(), "setup"), "tools")).find("BLOCKING") != std::string::npos);
  CHECK(printJson(j.get()).find("thinking") == std::string::npos);
}
```

Os casos antigos que usam `gemini-3.1-flash-live-preview` como válido trocam para `gemini-4-live`.

- [ ] **Step 2: Rodar** `python tools/check_integrations.py` — Expected: FAIL nos casos novos.
- [ ] **Step 3: Implementar** as Interfaces e o portal; em `App::probeAssistantModels`, os candidatos passam a ser `{"gemini-4-live", "gemini-3.8-live"}` usando `ModelProbe`.
- [ ] **Step 4: Rodar os 4 comandos das Global Constraints** — Expected: verdes.
- [ ] **Step 5: Commit** — `git commit -am "feat: portal enxuto, intervalos de atualização e gemini-4-live"`

---

### Task 4: Moldura guardada na memória RTC e refresh parcial depois do sono

**Files:**
- Modify: `src/display/epaper.h/.cpp` (método novo)
- Create: `src/display/retained_frame.h/.cpp`
- Test: `test/host/epaper_tests.cpp`, `test/host/epaper_check.py` (compila `retained_frame.cpp`)

**Interfaces:**
- Produces:
  - `bool EPaperDisplay::restorePartialBase(const uint8_t *previous)`. Exige `ready()`. Escreve `previous` (5000 bytes) em `0x24` **e** `0x26` **sem** ativar refresh (sem `0x22`/`0x20`), copia para `shadow_` e marca `shadowValid_`. O uso é `init()` → `restorePartialBase(anterior)` → `initPartial()` → desenhar → `displayPart()`. O SSD1681 compara `0x24` (novo) com `0x26` (anterior) e só move os pixels que mudaram. O reset por hardware do `initPartial()` preserva a RAM; o `0x12` do `init()` vem **antes** da escrita (referência: esphome/esphome PR 20354).
  - `struct RetainedFrame { uint32_t magic; uint32_t crc; uint32_t fullDay; uint8_t partials; uint8_t data[5000]; };`
  - `uint32_t crc32(const uint8_t *data, size_t len)` (CRC-32 IEEE, polinômio refletido `0xEDB88320`)
  - `void retainedStore(RetainedFrame &f, const uint8_t *frame, bool full, uint32_t dayKey)`: `full` zera `partials` e grava `fullDay = dayKey`; parcial incrementa `partials`. Recalcula `crc` e grava `magic = 0x54415246`.
  - `bool retainedValid(const RetainedFrame &f)`: `magic` certo e `crc32(data) == crc`.

`main.cpp` declara `RTC_DATA_ATTR static RetainedFrame rtcFrame;` na Task 9. Isso cabe na RTC slow memory do S3 (8 KB). Se o link falhar por falta de espaço, a moldura vai para `/last_frame.bin` em LittleFS, com o mesmo `RetainedFrame`.

- [ ] **Step 1: Testes que falham** (`epaper_tests.cpp`)
  - `restorePartialBase`: depois de `init()`, `fake.commands` termina com `0x24` e `0x26`, sem nenhum `0x20` depois deles.
  - `displayPart()` com o buffer igual a `previous` não envia comando nenhum (sombra).
  - Com 1 pixel diferente, envia `0x24` e `0x20`.
  - `restorePartialBase` sem `init()` devolve `false`.
  - `RetainedFrame`:
    - zerado → inválido;
    - depois de `retainedStore(f, buf, true, 20261204)` → válido, `partials == 0`, `fullDay == 20261204`;
    - um parcial depois → `partials == 1`;
    - um byte de `data` alterado → inválido;
    - `crc32("123456789")` → `0xCBF43926`.
- [ ] **Step 2:** `python test/host/epaper_check.py` → FAIL (método ausente).
- [ ] **Step 3:** Implementar.
- [ ] **Step 4:** Rodar os 4 comandos das Global Constraints → verdes.
- [ ] **Step 5: Commit** — `git commit -am "feat(display): base parcial restaurada da memória RTC"` (incluir os arquivos novos com `git add`)

---

### Task 5: Cache da lista de tarefas

**Files:**
- Create: `src/todo/todo_store.h/.cpp`, `test/host/todo_store_tests.cpp`
- Create: `test/host/todo_check.py`, um runner com um executável por suíte, no molde de `epaper_check.py`, compilando cJSON de `test/host/.build/v1.7.17` como `assistant_check.py` faz. As Tasks 6, 7 e 10 acrescentam suítes nele.
- Modify: `tools/check_integrations.py` (chama `todo_check.py`)

**Interfaces:**
- Produces (namespace `Todo`):
  - `enum class FetchStatus : uint8_t { Never, Ok, Offline, Conflict };`
  - `struct Entry { std::string text; uint8_t section; bool done; };`
  - `struct Snapshot { std::string date; std::vector<Entry> entries; int openCount = 0; int doneTodayCount = 0; };`
  - `struct Cache { Snapshot list; int64_t fetchedAt = 0; int64_t attemptAt = 0; FetchStatus status = FetchStatus::Never; std::string lastAddedText; std::string lastAddedSection; };`
  - `int sectionIndex(const char *name)`: `Casa` → 0, `Trabalho` → 1, `Mestrado` → 2, outro → -1; `const char *sectionName(uint8_t index)` faz o inverso
  - `bool parseTodoList(const char *resultJson, size_t len, Snapshot &out)`. Lê o objeto `result` do `todo_list`. `entries` = todas as abertas, na ordem das seções e dos itens, seguidas de todas as `doneToday`, também em ordem. Máximo de 64 entradas e 480 bytes por texto. Rejeita JSON inválido sem mexer em `out`.
  - `std::string serializeCache(const Cache &)` e `bool parseCache(const char *json, size_t len, Cache &out)`
  - `bool loadCache(fs::FS &fs, Cache &out)` e `bool saveCache(fs::FS &fs, const Cache &c)`. Escreve `/todo_cache.tmp` e depois `rename` para `/todo_cache.json`. Arquivo ausente ou inválido faz `loadCache` devolver `false` com `out` padrão.

- [ ] **Step 1: Testes que falham** (`todo_store_tests.cpp`, com o `LittleFS` em memória de `test/host/stubs/LittleFS.h`)
  - `parseTodoList` com `{"date":"2026-12-04","sections":[{"name":"Casa","open":["Trocar lâmpada"],"doneToday":["Regar plantas"]},{"name":"Trabalho","open":["Revisar relatório"],"doneToday":[]}],"openCount":2,"doneTodayCount":1}` dá, em ordem, `Trocar lâmpada`(0, aberta), `Revisar relatório`(1, aberta) e `Regar plantas`(0, feita).
  - JSON truncado → `false` e `out` intacto.
  - Seção desconhecida é ignorada.
  - 70 itens → 64.
  - `serializeCache` seguido de `parseCache` preserva todos os campos, incluindo acentos e `lastAdded*`.
  - `saveCache` + `loadCache` fazem ida e volta; falha de `rename` simulada (`failRename`) mantém o arquivo anterior legível.
- [ ] **Step 2:** `python test/host/todo_check.py` → FAIL (`todo_store.h` ausente).
- [ ] **Step 3:** Implementar com cJSON.
- [ ] **Step 4:** Rodar os 4 comandos das Global Constraints → verdes.
- [ ] **Step 5: Commit** — `git add src/todo test/host tools && git commit -m "feat(todo): cache da lista de tarefas"`

---

### Task 6: Política de atualização

**Files:**
- Create: `src/todo/refresh_policy.h/.cpp`, `test/host/refresh_policy_tests.cpp`
- Modify: `test/host/todo_check.py`

**Interfaces:**
- Consumes: `Todo::Cache`, `FetchStatus` (Task 5); `RtcDateTime` (`src/board/rtc.h`).
- Produces (namespace `Todo`):
  - `struct RefreshConfig { uint16_t refreshMinutes; uint16_t fetchMinutes; uint8_t activeStartHour; uint8_t activeEndHour; };`
  - `uint32_t dayKey(const RtcDateTime &)`, por exemplo 2026-12-04 → `20261204`
  - `uint32_t secondsUntilNextWake(const RefreshConfig &, const RtcDateTime &now, bool timeValid)`. Com o RTC inválido, devolve `refreshMinutes × 60`. Senão, calcula `próximo = agora + refresh`; se `próximo` cai fora de `[start:00, end:00)`, o wake passa para o próximo `start:00`.
  - `bool shouldFetch(const RefreshConfig &, int64_t nowEpoch, const Cache &)`: `status == Never`, ou `nowEpoch - fetchedAt ≥ fetchMinutes × 60`, ou `nowEpoch < fetchedAt`
  - `bool needFullRefresh(bool frameValid, uint32_t today, uint32_t lastFullDay, uint8_t partials)`: `!frameValid || today != lastFullDay || partials >= 8`

- [ ] **Step 1: Testes que falham**, com `cfg = {30, 120, 7, 23}`:
  - `secondsUntilNextWake`:
    - 14:00 → `1800`
    - 22:20 → `1800`
    - 22:30 → `30600` (23:00 é exclusivo)
    - 22:45 → `29700`
    - 23:30 → `27000`
    - 06:10 → `3000`
    - RTC inválido → `1800`
    - com `{30,120,0,24}`, 23:50 → `1800`
  - `shouldFetch`:
    - `Never` → `true`
    - buscado há 119 min → `false`
    - há 120 min → `true`
    - `fetchedAt` no futuro → `true`
  - `needFullRefresh`:
    - moldura inválida → `true`
    - outro dia → `true`
    - `partials` 7 → `false`
    - `partials` 8 → `true`
- [ ] **Step 2:** `python test/host/todo_check.py` → FAIL.
- [ ] **Step 3:** Implementar.
- [ ] **Step 4:** Rodar os 4 comandos das Global Constraints → verdes.
- [ ] **Step 5: Commit** — `git commit -m "feat(todo): política de wake, busca e refresh completo"` (com `git add` dos arquivos novos)

---

### Task 7: Tela de tarefas

**Files:**
- Create: `src/ui/todo_screen.h/.cpp`, `test/host/todo_screen_tests.cpp`
- Modify: `test/host/todo_check.py` (suíte com `epaper.cpp`, `canvas.cpp`, `todo_store.cpp`, `todo_screen.cpp` e `-I test/host/epaper_stubs`)

**Interfaces:**
- Consumes: `Todo::Cache` (Task 5), `Canvas`/fontes, `RtcDateTime`.
- Produces:
  - `struct TodoRow { std::string text; enum class Kind : uint8_t { Open, Done, More } kind; };`
  - `struct TodoView { std::string dateText, statusText, emptyText, footerLeft, footerRight; std::vector<TodoRow> rows; };`
  - `struct ScreenInputs { const Todo::Cache *cache; RtcDateTime now; bool timeValid; bool configured; int batteryPercent; bool showClimate; bool hasClimate; float tempC; float humidity; };`
  - `TodoView buildTodoView(const ScreenInputs &)`
  - `std::string fitText(const char *text, const Font &font, int maxWidth)`: corta em fronteira de code point e acrescenta `...` só quando passa da largura
  - `void drawTodoScreen(Canvas &, const TodoView &)`: só framebuffer, sem `displayPart`/`display`
  - constantes `kListTop = 36`, `kRowStep = 20`, `kRows = 7`, `kTextX = 24`, `kTextMaxW = 166`

Regras da montagem (spec, "Tela de tarefas"):
- `dateText`: `"<dds>, <d> <mmm>"`, com dias `dom seg ter qua qui sex sáb` e meses `jan fev mar abr mai jun jul ago set out nov dez`; vazio com o RTC inválido.
- `statusText`, em ordem de prioridade:
  1. `Conflict` → `conflito`;
  2. `Offline` → `offline`;
  3. RTC válido → `atualiz. HH:MM` (hora do redesenho);
  4. senão `--:--`.
- `rows`: abertas, depois feitas. Com mais de 7, ficam 6 e a 7ª é `More` com `+N tarefas` (N = total − 6). Cada texto passa por `fitText(..., FONT_BODY, kTextMaxW)`.
- `emptyText`:
  - não configurado → `Configure Wi-Fi e gateway: segure PWR para o menu`;
  - `Never` → `Sem lista ainda: BOOT atualiza`;
  - lista vazia → `Nada pendente hoje`;
  - senão vazio.
- `footerLeft`: `"23,5°C · 58%"` (vírgula decimal, umidade inteira) quando `showClimate && hasClimate`; senão vazio.
- `footerRight`: `"<feitas>/<abertas+feitas> · <bat>%"`.

Desenho:
- Cabeçalho: `dateText` em `FONT_EMPHASIS` em (10,10); `statusText` em `FONT_BODY`, alinhado à direita em x=190; regra em y=32.
- Linha i em `y = kListTop + i × kRowStep`. Caixa 9×9 em (10, y+4); feita = caixa preenchida e risco horizontal em `y+9`, de `kTextX` até `kTextX + textWidth`. `More` não tem caixa.
- `emptyText` quebrado em até 3 linhas (`drawWrappedText`) e centralizado verticalmente na área da lista.
- Rodapé: regra em y=178; `footerLeft` em (10,181); `footerRight` alinhado à direita em x=190.

- [ ] **Step 1: Testes que falham**
  - 8 entradas → 7 linhas, a última `More` com `+2 tarefas`; 7 entradas → 7 linhas sem `More`.
  - Abertas vêm antes das feitas, mesmo que a feita seja de uma seção anterior.
  - `fitText` de um texto longo tem largura ≤ 166 e termina em `...`.
  - `fitText("Café ☕ com Ana ...")` não corta UTF-8 ao meio: o resultado decodifica sem bytes de continuação soltos.
  - Status:
    - `Conflict` → `conflito`;
    - `Offline` → `offline`;
    - `Ok` às 14:05 → `atualiz. 14:05`;
    - RTC inválido → `--:--` com `dateText` vazio.
  - Data: 2026-12-04 → `qui, 4 dez`; 2026-12-05 → `sáb, 5 dez`.
  - Rodapé: `tempC=23.46, humidity=57.6` → `23,5°C · 58%`; `1/5 · 82%`.
  - Pixels, com a fórmula de `listening_feedback_tests.cpp`:
    - linha feita: (14, y+8) preto e (30, y+9) preto;
    - linha aberta: (14, y+8) branco;
    - `emptyText`: algum pixel preto na faixa y 90–130.
- [ ] **Step 2:** `python test/host/todo_check.py` → FAIL.
- [ ] **Step 3:** Implementar.
- [ ] **Step 4:** Rodar os 4 comandos das Global Constraints → verdes.
- [ ] **Step 5: Commit** — `git commit -m "feat(ui): tela de tarefas"` (com `git add` dos arquivos novos)

---

### Task 8: Cliente do gateway e trabalho em segundo plano

**Files:**
- Create: `src/todo/todo_client.h/.cpp`, `src/todo/todo_job.h/.cpp`
- Create: `test/host/todo_client_tests.cpp`
- Modify: `test/host/assistant_check.py` (suíte Windows `todo_client_tests`, no molde de `assistant_runtime_tests`: `ws_codec`, `live_protocol`, `transport`, `todo_client`, `todo_store` + `assistant_host_platform.cpp`, `-lbcrypt`)

**Interfaces:**
- Consumes: `Assistant::gatewayRequest`, `Assistant::ToolGateway::execute` e `parseJson` (assistant); `Todo::Cache`/`parseTodoList` (Task 5).
- Produces (namespace `Todo`):
  - `enum class EditOutcome : uint8_t { Saved, NotFound, Conflict, Failed };`
  - `std::string requestId(const char *tool, uint32_t nonce)`: `"t_" + tool + "_" + 8 hex`, até 80 caracteres e só `[A-Za-z0-9_-]`
  - `std::string call(const Settings &, const char *tool, const std::string &argsJson, const std::string &id)`. Monta o envelope com `gatewayRequest`, chama `execute(url, payload, id, stop, ctx, 25000)` e repete **uma vez** com o mesmo id em `OUTCOME_UNKNOWN`/`REMOTE_UNCERTAIN`, como `note_export.cpp` fazia na tag `v1.0-gravador`. Devolve o envelope.
  - `FetchStatus refreshTodo(const Settings &, Cache &, int64_t nowEpoch)`:
    - ok → `parseTodoList`, `fetchedAt = now`, `Ok`;
    - `FILE_CONFLICTED` → `Conflict`, com a lista intacta;
    - qualquer outra falha → `Offline`, com a lista intacta;
    - em todos os casos, `attemptAt = now`.
  - `EditOutcome doneTask(const Settings &, const std::string &text)`: `Saved` só se `result.done` contém o texto; `notFound`/`ambiguous` → `NotFound`; `FILE_CONFLICTED` → `Conflict`; o resto → `Failed`
  - `EditOutcome moveTask(const Settings &, const std::string &text, const char *section)`: `moved` não nulo → `Saved`; `alreadyThere` → `Saved`; `notFound`/`ambiguous` → `NotFound`; demais iguais a `doneTask`
  - `class TodoJob` (tarefa FreeRTOS de 16384 bytes, prioridade 2, núcleo 0, no molde do antigo `NoteExportJob`: `git show v1.0-gravador:src/assistant/note_export.cpp`):
    - `enum class Kind { Refresh, Done, Move };`
    - `bool start(Kind, const Settings &, const Cache &current, const std::string &text, const char *section, bool (*connect)(), int64_t nowEpoch);`
    - `bool active() const;`
    - `bool take(EditOutcome &outcome, Cache &updated);`, que só devolve `true` uma vez, depois de terminar.

    Para `Done`/`Move`, conecta, chama a mutação e, se `Saved`, faz `refreshTodo`. `Refresh` conecta e chama `refreshTodo`. Sem conexão, devolve `Failed` e `Offline`.

- [ ] **Step 1: Testes que falham**, com `AssistantHost::gatewayBody` como em `assistant_runtime_tests.cpp:153-184`:
  - `refreshTodo` com corpo ok atualiza a lista, `status == Ok` e `fetchedAt == now`.
  - Corpo `{"ok":false,"error":{"code":"FILE_CONFLICTED"}}` → `Conflict`, mantendo a lista anterior.
  - Falha de transporte → `Offline`, mantendo a lista anterior e com `attemptAt == now`.
  - `doneTask`:
    - com `{"done":[],"notFound":["X"],"ambiguous":[]}` → `NotFound`;
    - com `{"done":["X"],...}` → `Saved`.
  - `moveTask` com `moved` → `Saved`.
  - `REMOTE_UNCERTAIN` na primeira resposta e ok na segunda: 2 pedidos com o **mesmo** `id` e resultado `Ok`.
  - `requestId("todo_done", 0xABCDEF01)` = `t_todo_done_abcdef01`.
- [ ] **Step 2:** `python test/host/assistant_check.py` → FAIL.
- [ ] **Step 3:** Implementar o cliente e o `TodoJob`.
- [ ] **Step 4:** Rodar os 4 comandos das Global Constraints → verdes.
- [ ] **Step 5: Commit** — `git commit -m "feat(todo): cliente do gateway e trabalho em segundo plano"` (com `git add` dos arquivos novos)

---

### Task 9: Integração: tela de tarefas, timer, botões e menu

**Files:**
- Modify: `src/main.cpp`, `src/app/app.h/.cpp`, `src/ui/screens.h/.cpp` (sai o `drawHome` antigo)

**Interfaces:**
- Consumes: Tasks 4 a 8.
- Produces:
  - `App::drawHome()` desenha `buildTodoView` + `drawTodoScreen` a partir de `todo_` (`Todo::Cache`, carregado no `begin` por `loadCache(LittleFS, todo_)`);
  - `App::startTodoJob(Todo::TodoJob::Kind, const std::string &text, const char *section)`;
  - `App::lastScreenWasHome()`, usado no sono.

Comportamento (spec, "Atualização na bateria"):
- **Home:**
  - BOOT curto → `startTodoJob(Refresh)`, com `atualizando...` no lugar do status até terminar;
  - BOOT longo → assistente;
  - PWR curto → modo de edição (Task 10; até lá, sem ação);
  - PWR longo → menu raiz `Atualizar agora`, `Wi-Fi`, `Configurações`, `Sobre`.
  - O `PressDown` de BOOT continua chamando `prepareWakeCapture()`, para o assistente começar a ouvir na hora. Por isso, o BOOT **curto** chama `cancelPendingCapture()` antes de atualizar, inclusive quando o clique veio do wake por BOOT (`latchWake`).
- **Ao terminar um `TodoJob`:** `saveCache(LittleFS, todo_)`, desconectar o Wi-Fi e redesenhar a Home.
- **Sono** (`enterScreensaver` e o laço de `main.cpp:468-500`):
  1. desenha a tela de tarefas;
  2. faz refresh completo (`display()`) se `needFullRefresh(retainedValid(rtcFrame), dayKey(agora), rtcFrame.fullDay, rtcFrame.partials)` ou se a última tela não era a Home; senão, `displayPart()`;
  3. `retainedStore(rtcFrame, epd.buffer(), completo, dayKey)`;
  4. arma `esp_sleep_enable_ext1_wakeup` (como hoje) **e** `esp_sleep_enable_timer_wakeup(secondsUntilNextWake(cfg, agora, válido) × 1000000ULL)`;
  5. dorme pela sequência existente.

  Sai o `LockScreen`.
- **Wake por botão** (`prepareUi`): se `retainedValid(rtcFrame)`, faz `epd.init()` → `restorePartialBase(rtcFrame.data)` → `initPartial()`, sem flash. Senão, segue o caminho atual de imagem base completa.
- **Wake por timer:** `setup()` chama `runTimerWake()` logo depois de `power.begin()` e dos `gpio_hold_dis`, e antes de todo o resto. O caminho curto, sem áudio, sem `App` e sem portal:
  1. `settingsStore.begin()`, `Wire.begin(47,48)`, `rtc.begin(47,48)`, relógio do sistema a partir do RTC (mesmo código de `main.cpp:433-446`) e `LittleFS.begin(false)`;
  2. `loadCache`, bateria e `shtc3.read`;
  3. se `shouldFetch` e houver Wi-Fi e gateway configurados: `wifiMgr.connect(settingsStore, 12000)`, `refreshTodo`, NTP síncrono com espera de até 5 s por `time(nullptr) > 1704067200`, `rtc.setDateTime` com a hora local, `saveCache` e `wifiMgr.disconnect()`;
  4. desenha e faz o refresh como no sono, guarda a moldura e dorme com os dois wakes armados.

  Se BOOT ou PWR estiverem em LOW ao fim do passo 4, em vez de dormir, `runTimerWake()` devolve `false` e o `setup()` segue o boot normal até a Home.
- O portal de primeiro uso (`runWifiSetup`) só roda em `ESP_SLEEP_WAKEUP_UNDEFINED` (boot frio) e quando não há Wi-Fi salvo.

- [ ] **Step 1:** Implementar a integração.
- [ ] **Step 2:** Rodar os 4 comandos das Global Constraints → verdes.
- [ ] **Step 3: Verificação física** (o usuário grava `pio run -e battery -t upload` e observa):
  - boot frio mostra a lista após BOOT curto;
  - depois do tempo ocioso, a tela fica com a lista e o aparelho dorme;
  - com `refreshMinutes = 10` no portal, a tela redesenha sozinha sem piscar (parcial);
  - na 9ª atualização, ou na primeira do dia, pisca (completo);
  - BOOT durante um redesenho por timer não se perde e leva à Home.
- [ ] **Step 4: Commit** — `git commit -am "feat: tela de tarefas como início e repouso, wake por timer"`

---

### Task 10: Modo de edição pelos botões

**Files:**
- Create: `src/todo/edit_controller.h/.cpp`, `test/host/edit_controller_tests.cpp`
- Modify: `test/host/todo_check.py`, `src/app/app.h/.cpp` (tela `Screen::Edit`)

**Interfaces:**
- Consumes: `Todo::Snapshot` (Task 5), `EditOutcome` e `TodoJob` (Task 8), `Menu::draw` (`src/ui/menu.h`).
- Produces (namespace `Todo`):
  - `enum class EditScreen { List, Actions, Saving, Message, Exit };`
  - `struct EditAction { enum class Kind { Done, Move, Back } kind; uint8_t section; };`
  - `class EditController`:
    - `void begin(const Snapshot &)`: só as abertas, na ordem da tela; sem abertas → `Exit`
    - `EditScreen screen() const; int selected() const; int count() const; const std::string &selectedText() const; uint8_t selectedSection() const;`
    - `const std::vector<EditAction> &actions() const; int actionSelected() const;`
    - `void next()` (PWR curto, circular), `void choose()` (BOOT curto), `void back()` (PWR longo: Actions → List, List → Exit)
    - `bool pending(EditAction::Kind &kind, std::string &text, uint8_t &section) const`: verdadeiro em `Saving`; o App converte `section` com `sectionName`
    - `void finish(EditOutcome, uint32_t nowMs)`: `Saved` → `Exit`; o resto → `Message`
    - `void tick(uint32_t nowMs)`: `Message` → `List` depois de 3000 ms
    - `const char *message() const`

Ações da tarefa: `Concluir`, `Mover para <cada uma das duas outras seções, na ordem canônica>` e `Voltar`.

Mensagens exatas:
- `NotFound` → `Tarefa não encontrada`;
- `Conflict` → `Conflito no vault: resolva no PC`;
- `Failed` → `Sem conexão. Tente de novo.`

Telas, com `Menu::draw`:
- **Lista:** título `Editar tarefas`, itens com `fitText` e dica `PWR próxima · BOOT escolher`.
- **Ações:** título = texto da tarefa ajustado, itens = ações e dica `em <Seção>`.
- **Salvando:** `Screens::drawText` com `Salvando...`.

No App, PWR curto na Home chama `begin(todo_.list)`. Em `Saving`, chama `startTodoJob(Done|Move, texto, seção)`, e o resultado do job vai para `finish`. `Exit` volta à Home. A inatividade também volta à Home e depois ao sono.

- [ ] **Step 1: Testes que falham**
  - Com 3 abertas (`A` em Casa, `B` em Trabalho, `C` em Mestrado) e 1 feita:
    - `count() == 3`;
    - `next()` três vezes volta a 0.
  - Em `B`, `choose()` → `Actions`, com ações `Done`, `Move(0)`, `Move(2)` e `Back`.
  - `choose()` em `Done` → `Saving`, e `pending` devolve `Done`/`B`.
  - `finish(NotFound, 1000)` → `Message` com `Tarefa não encontrada`; `tick(3999)` continua em `Message`; `tick(4000)` → `List`.
  - `finish(Saved, …)` → `Exit`.
  - `back()` em `Actions` → `List`; `back()` em `List` → `Exit`.
  - `begin` sem abertas → `Exit`.
- [ ] **Step 2:** `python test/host/todo_check.py` → FAIL.
- [ ] **Step 3:** Implementar o controlador e a tela no App.
- [ ] **Step 4:** Rodar os 4 comandos das Global Constraints → verdes.
- [ ] **Step 5: Verificação física:** concluir e mover uma tarefa pelos botões e conferir no Obsidian em até ~5 min.
- [ ] **Step 6: Commit** — `git commit -m "feat: modo de edição pelos botões"` (com `git add` dos arquivos novos)

---

### Task 11: Assistente com a lista no contexto e a última tarefa

**Files:**
- Create: `src/todo/assistant_context.h/.cpp`, `test/host/assistant_context_tests.cpp`
- Modify: `src/assistant/live_protocol.h/.cpp` (`setupJson`), `src/assistant/assistant_job.h/.cpp`, `src/app/app.cpp` (`startAssistant`, `serviceAssistant`), `test/host/todo_check.py`
- Test: `test/host/assistant_protocol_tests.cpp`, `test/host/assistant_runtime_tests.cpp`

**Interfaces:**
- Consumes: `Todo::Cache` (Task 5), `TodoJob` (Task 8).
- Produces:
  - `std::string Todo::assistantContext(const Cache &)`, com no máximo 4096 bytes. Corta a lista por linha inteira e termina com `(lista truncada)` quando corta.
  - `std::string setupJson(const char *model, bool freeConfirmed, const char *timeZone, int64_t utcEpoch, bool toolsEnabled, const std::string &extraContext = "")`, que acrescenta `extraContext` à instrução só quando `toolsEnabled`.
  - `AssistantJob::start(const Settings &, AudioCodec &, ConnectFn, CaptureSession *capture = nullptr, const std::string &context = "")`.
  - `Snapshot` ganha `bool todoChanged; char lastAddedText[256]; char lastAddedSection[16];`.
  - Em `assistant_job.cpp:759-764`, quando `work == Complete`:
    - se `call.name` ∈ {`todo_add`, `todo_done`, `todo_move`, `shopping_add`} e o envelope tem `ok == true` → `todoChanged = true`;
    - se for `todo_add` com `result.added` não vazio → `lastAdded* = (último de added, args.section)`.

Texto exato do contexto (com a lista):

```
TAREFAS: para tarefas e compras use só todo_list, todo_add, todo_done, todo_move e shopping_add; nunca vault_* em Tarefas.md ou Compras.md. Seções: Casa, Trabalho, Mestrado. Não faça perguntas de volta: escolha a seção pelo conteúdo e diga onde colocou. Em todo_done e todo_move, passe o texto exatamente como na lista. Se vier notFound ou ambiguous, diga quais itens não casaram e peça para repetir com mais detalhe. Só confirme com ok=true.
Abertas — Casa: <t1>; <t2> | Trabalho: <t3> | Mestrado: (nenhuma)
Última tarefa adicionada: «<texto>» em <Seção>.
```

- A última linha só aparece com `lastAddedText` não vazio.
- Com `status == Never`, a linha `Abertas — …` vira `Lista indisponível: chame todo_list antes de concluir ou mover.`

No App:
- `startAssistant` passa `Todo::assistantContext(todo_)`.
- Ao terminar, se `todoChanged`, grava `lastAdded*` em `todo_`, chama `saveCache` e `startTodoJob(Refresh)`. A tela de resultado do assistente fica como hoje.

- [ ] **Step 1: Testes que falham**
  - `assistant_context_tests`:
    - cache com `Trocar lâmpada` (Casa) e último adicionado `Comprar pão`/`Casa` → contém `Abertas — Casa: Trocar lâmpada | Trabalho: (nenhuma) | Mestrado: (nenhuma)` e `Última tarefa adicionada: «Comprar pão» em Casa.`;
    - `Never` → contém `chame todo_list`;
    - 200 tarefas de 100 caracteres → tamanho ≤ 4096, terminando em `(lista truncada)`.
  - `assistant_protocol_tests`:
    - `setupJson(..., true, "CTX-TESTE")` contém `CTX-TESTE` na `systemInstruction`;
    - com `toolsEnabled == false`, não contém.
  - `assistant_runtime_tests`, no molde de `toolsAndCancellation`:
    - `todo_add` com gateway falso respondendo ok `{"added":["Comprar pão"],"alreadyOpen":[],"commit":"c1","reconciled":false}` → `snapshot.todoChanged`, `lastAddedText == "Comprar pão"` e `lastAddedSection == "Casa"`;
    - com `ok:false` → `todoChanged == false`.
- [ ] **Step 2:** `python test/host/todo_check.py` e `python test/host/assistant_check.py` → FAIL.
- [ ] **Step 3:** Implementar.
- [ ] **Step 4:** Rodar os 4 comandos das Global Constraints → verdes.
- [ ] **Step 5: Verificação física, por voz:**
  - "adiciona trocar a lâmpada" → o assistente diz a seção;
  - "muda pra Trabalho" → move a última adicionada;
  - "fiz trocar a lâmpada" → a tarefa aparece riscada na tela depois da atualização.
- [ ] **Step 6: Commit** — `git commit -m "feat(assistente): lista de tarefas e última adicionada no contexto"` (com `git add` dos arquivos novos)

---

### Task 12: Documentação e fechamento

**Files:**
- Modify: `README.md` (propósito novo, hardware, configuração pelo portal, gateway, botões, limites de bateria sem prometer autonomia), `src/assistant/README.md` (modelos), `test/host/README.md` (runners e suítes atuais), `docs/VALIDACAO_ENERGIA_WAKE.md` (wake por timer e o roteiro de medição do painel)

- [ ] **Step 1:** Atualizar os documentos.
- [ ] **Step 2:** Rodar os 4 comandos das Global Constraints e `npm run lint && npm test && npm run build` em `gateway/` → verdes.
- [ ] **Step 3: Checagem de privacidade:** a mesma do Plano 1, Task 1, Step 8, sobre `git diff v1.0-gravador --stat` e o conteúdo novo → nenhuma ocorrência.
- [ ] **Step 4: Verificação física final, pelo usuário** (spec, "Verificação"):
  - adicionar e concluir por voz;
  - tarefa riscada no Obsidian em até ~5 min;
  - riscar no PC e ver no aparelho depois da próxima busca;
  - passar uma noite e conferir o arquivamento das 03:00;
  - anotar o percentual de bateria por alguns dias, só como informação.
- [ ] **Step 5: Commit e push (com OK do usuário)** — `git commit -am "docs: painel de tarefas" && git push`
