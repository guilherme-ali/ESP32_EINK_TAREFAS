# Testes host executáveis

Na raiz do projeto, em PowerShell:

```powershell
python "tools/check_project.py"
# Análise estática adicional, se cppcheck estiver disponível:
python "tools/check_project.py" --cppcheck
```

O checker executa `git diff --check`, compila e executa os testes. Retorna `1`
para falha de whitespace, compilação, teste ou lint solicitado. Não usa
PlatformIO, upload serial, nem instala pacotes Python. As demais verificações
(codec, e-paper, assistente, gateway) ficam em `python tools/check_integrations.py`.

## Código efetivamente testado

- `src/net/http_client.cpp` (`http_client_tests`): `readResponse`, `retryDelayMs`,
  `writeAll` e `writeFileChunk`, com fragmentação e passagem determinística do
  tempo.
- `src/net/model_probe.cpp` (`model_probe_tests`): consulta do modelo Live
  (`GET /v1beta/models/<modelo>`), com a chave em `x-goog-api-key`; só
  `bidiGenerateContent` com HTTP 200 conta como disponível, e modelo/chave
  inválidos nunca abrem conexão.
- `src/audio/capture_session.cpp` (`capture_session_tests`): captura PCM do
  assistente (dono exclusivo do I2S, prefixo antecipado, ring de 8 s,
  overflow, falhas do codec, conversão de taxa e limites de tempo). O consumidor
  é a própria `CaptureSession::read`.

O link usa `-ffunction-sections -fdata-sections -Wl,--gc-sections`.
O checker recompila sempre e detecta alterações concorrentes em **todos** os
`.cpp`/`.h` sob `src/`, inclusive adição/remoção de arquivos, durante a execução.
`main`/app não são compilados. Não há medição percentual de cobertura.

## Dependência oficial

O SDK instalado tem o cabeçalho cJSON 1.7.17, mas o host precisa do código C,
não de uma biblioteca pré-compilada para ESP32. A descoberta procura um par
`cJSON.c`/`cJSON.h` em `test/host/vendor/cJSON`, `.pio`, `sdk` e frameworks locais
do PlatformIO. Se não encontrar, baixa **v1.7.17 do upstream DaveGamble/cJSON**
para `test/host/.build/v1.7.17/`. O cache permite executar offline depois.
Os arquivos oficiais mantêm os avisos/licença originais.

Para fornecer outra cópia oficial local, inclusive offline:

```powershell
python "tools/check_project.py" --cjson-dir "C:\caminho\cJSON"
```

`--cxx` ou `CXX` substitui o compilador; `CJSON_DIR` substitui a dependência.

## Escopo dos fakes

- `WiFiClientSecure`: liberação de fragmentos programada pelo relógio fake,
  EOF separado de conexão persistente, timeout, escritas curtas e captura dos
  pedidos em `Host::requests`. Não interpreta JSON nem faz TLS real.
  `connectionHosts` conta handshakes reais do mock; `disconnectAfterRead` força
  EOF de leitura parcial.
- `File`/`fs::FS`: bytes em memória, reads/escritas curtas e seek, o bastante
  para `writeFileChunk`.
- `FreeRTOS`/codec na suíte `capture_session_tests` (`capture_session_stubs/`):
  threads host, stream buffer limitado e sinal determinístico estéreo. Não
  simula prioridades/core/DMA/watchdog do ESP32 nem usa o relógio Arduino fake
  entre threads. O relógio de `esp_timer` é monotônico real.
- `Preferences`: fake NVS tipado por namespace, usado por `settings.cpp`.
- `heap_caps`: malloc/free host, sem PSRAM real; `HostCaptureHeap` conta as
  alocações do ring.
