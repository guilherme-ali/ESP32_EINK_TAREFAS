# Painel de Tarefas e-ink

Painel de mesa, a bateria, para a placa **Waveshare ESP32-S3-ePaper-1.54**. A tela
mostra as tarefas do dia, lidas de um vault Obsidian por um gateway Google Apps
Script, e a voz adiciona e risca tarefas. Os botões concluem e movem tarefas.
O aparelho funciona só com Wi-Fi: não depende de celular, de aplicativo nem de
cabo USB.

```
┌──────────────────────────────┐
│ qui, 4 dez     atualiz. 14:30│
│──────────────────────────────│
│ ☐ Trocar lâmpada             │
│ ☐ Revisar relatório          │
│ ■ Comprar pão   (riscada)    │
│──────────────────────────────│
│ 23,5°C · 58%      1/3 · 82%  │
└──────────────────────────────┘
```

Esboço com textos neutros; a tela real é um bitmap 200×200, preto e branco.

Este repositório descende de um gravador de ideias por voz. Esse firmware
(gravação de notas, transcrição, Google Drive, ponte BLE e aplicativo Android)
foi removido e continua na tag anotada `v1.0-gravador`.

## Como funciona

```
Obsidian (PC) <-> GitHub <-> Gateway (Google Apps Script) <-> painel (Wi-Fi)
```

- O vault guarda `Tarefas.md` e `Compras.md`. O formato é um contrato, descrito
  em [docs/CONTRATO_TAREFAS.md](docs/CONTRATO_TAREFAS.md).
- O gateway (`gateway/`) é o único código que lê e escreve esses arquivos. Ele
  expõe as ferramentas `todo_list`, `todo_add`, `todo_done`, `todo_move` e
  `shopping_add`, além das de nota, agenda e busca web. Todo dia às 03:00 ele
  arquiva as tarefas concluídas antes de hoje e limpa as compras marcadas. Veja
  [gateway/README.md](gateway/README.md).
- O painel guarda a última lista em `/todo_cache.json` (LittleFS), então
  redesenha sem rede, inclusive depois de um boot frio.
- Edições feitas no painel viram commits no GitHub e chegam ao Obsidian no
  próximo pull do plugin Git do PC. A lista do PC chega ao painel na próxima
  busca. Os tempos dependem da sua sincronização; não há garantia de instantâneo.

## Hardware

- **Placa:** [Waveshare ESP32-S3-ePaper-1.54](https://www.waveshare.com/esp32-s3-epaper-1.54.htm),
  versão V2 (ESP32-S3-PICO-1-N8R8: 8 MB de flash e 8 MB de PSRAM octal)
- **Tela:** e-paper 1,54" 200×200 preto e branco, controlador SSD1681
- **Relógio:** RTC PCF85063, mantido acertado pelo NTP quando há Wi-Fi
- **Sensor:** SHTC3 (temperatura e umidade no rodapé)
- **Bateria:** LiPo 1S lida pelo ADC; o `GPIO17` fica em HIGH como latch de
  alimentação
- **Áudio:** codec ES8311, microfone e alto-falante, usados só pelo assistente
- **Botões:** BOOT e PWR, os únicos dois da placa
- **microSD:** o slot existe, mas o firmware não o usa

A pinagem está em `src/config/pins.h`.

## Botões

| Contexto | BOOT curto | BOOT segurado (~1 s) | PWR curto | PWR longo |
|---|---|---|---|---|
| **Tela de tarefas** | Atualiza a lista agora | Assistente de voz: fale e solte | Modo de edição | Menu |
| **Assistente falando** | Sem ação | Soltar encerra a fala e envia | Cancela | Cancela |
| **Resultado do assistente** | Volta à tela de tarefas | Nova pergunta | Volta à tela de tarefas | Volta à tela de tarefas |
| **Modo de edição** | Escolhe | Sem ação | Próximo item | Volta |
| **Menus** | Seleciona ou altera | Sem ação | Próximo item | Volta |

- **Wake do sono:** BOOT acorda e já abre a captura do assistente (curto atualiza,
  segurado fala); PWR acorda na tela de tarefas, sem iniciar nada.
- **BOOT e PWR juntos** cancelam uma captura ou conversa em andamento.
- **Modo de edição** (PWR curto na tela de tarefas): lista só as tarefas abertas.
  BOOT abre as ações da tarefa: **Concluir**, **Mover para** cada uma das duas
  outras seções, ou **Voltar**. Concluir e mover chamam o gateway direto, sem
  passar pela IA, e usam o texto exato da tarefa. A tela mostra "Salvando...";
  em sucesso a lista é relida, e em falha (sem Wi-Fi, conflito, tarefa não
  encontrada) a mensagem aparece por alguns segundos e a lista segue como estava.
  Sem tarefas abertas, o modo de edição não abre.
- **Menu** (PWR longo): Atualizar agora, Wi-Fi, Configurações e Sobre.
  - **Wi-Fi:** redes salvas (até 5, com favorita), escanear, adicionar manualmente
    pelo teclado de dois botões e **Portal (config)**.
  - **Configurações:** ganho do microfone, volume, tempo para dormir (30 s, 60 s,
    120 s, 5 min ou 10 min; padrão 120 s) e mostrar temperatura e umidade.
- Depois do tempo ocioso, o painel redesenha a tela de tarefas e entra em deep sleep.
  Não há mais comando para dormir à mão.

## A tela

- Até 7 linhas, uma por tarefa, com texto truncado por `...`. Primeiro todas as
  abertas, na ordem do arquivo, e depois as feitas hoje, riscadas. Com mais de 7
  itens, mostra 6 e uma linha `+N tarefas`.
- Topo, à direita: `atualiz. HH:MM` (hora do redesenho, pelo RTC), `offline`
  (a última busca falhou, a lista mostrada é a do cache), `bat. baixa` (a busca
  está vencida, mas a bateria está abaixo de 10% e a rede não é usada; a lista é
  velha e o aviso só existe na tela, não no cache), `conflito` (o gateway
  recusou por marcadores de conflito do Git no arquivo; resolva no PC), `--:--`
  (RTC sem hora válida) ou `atualizando...` durante uma busca.
- Rodapé: temperatura e umidade à esquerda; à direita, feitas hoje/total do dia
  e o percentual da bateria.
- Lista vazia: "Nada pendente hoje". Sem Wi-Fi ou gateway: "Configure Wi-Fi e
  gateway: segure PWR para o menu". Sem lista ainda: "Sem lista ainda: BOOT atualiza".

## Assistente de voz

Segure BOOT na tela de tarefas, espere **Ouvindo**, fale e solte. O áudio vai por
Wi-Fi para o Gemini Live, que chama as ferramentas do gateway e responde em áudio.
Cada sessão tem um turno só, e o assistente não faz pergunta de volta: infere a
seção e diz onde colocou. Ele só confirma uma ação quando o gateway respondeu
`ok=true`. Depois de uma sessão que alterou tarefas ou compras, o painel relê a
lista.

- **Modelos:** `gemini-4-live` (padrão) e `gemini-3.8-live` (reserva). Nenhum outro
  é aceito, e não há troca automática nem modelo pago.
- **Chave Gemini:** exige confirmar no portal que ela é de projeto gratuito. Na
  camada gratuita o Google pode usar o conteúdo para melhorar seus produtos.

Comandos, exemplos e configuração: [docs/ASSISTENTE.md](docs/ASSISTENTE.md).
Detalhes de protocolo e limites: [src/assistant/README.md](src/assistant/README.md).

## Primeira configuração

1. **Publique o gateway** seguindo [gateway/README.md](gateway/README.md): token
   do GitHub restrito ao repositório do vault, propriedades do script, autorização,
   implantação como App da Web e `installTriggers()` uma vez. Anote a URL `/exec` e
   o `GATEWAY_TOKEN`.
2. **Grave o firmware** (seção abaixo) e ligue o aparelho.
3. **Portal de configuração:** no primeiro boot, sem nenhuma rede salva, ele sobe
   um ponto de acesso aberto chamado `Tarefas-XXXX` e mostra o nome e o IP na
   tela. Conecte um celular ou notebook, abra `http://192.168.4.1` e preencha o
   formulário. **BOOT segurado** sai do portal. Para reabrir depois: **Menu > Wi-Fi >
   Portal (config)**. Salvar reinicia o aparelho.

| Seção do portal | Campos |
|---|---|
| Wi-Fi | SSID e senha de uma rede (até 5 salvas; senha vazia mantém a existente) |
| Gemini | Chave Gemini (vazia mantém) e confirmação de projeto gratuito |
| Assistente por voz | Habilitar; modelo (`gemini-4-live` ou `gemini-3.8-live`); URL `/exec` do gateway; token do gateway (32 a 128 caracteres); fuso IANA |
| Atualização da tela | Atualizar a tela a cada N min (10 a 240, padrão **30**); buscar dados a cada N min (da atualização até 1440, padrão **120**); início do horário ativo (0 a 23, padrão **7**); fim (1 a 24, padrão **23**) |

Para mostrar a lista basta Wi-Fi mais URL e token do gateway. Chave Gemini e
assistente habilitado só são necessários para a voz. Os valores de atualização
fora da faixa são recusados no portal.

O portal é aberto (sem senha) e só deve ficar ligado durante a configuração.
A chave Gemini e o token ficam na memória NVS do aparelho; não os coloque no
repositório. A chave Gemini é guardada no campo NVS histórico `sttApiKey`; o nome
foi mantido para que aparelhos já configurados não percam a chave.

## Bateria e limites de energia

**Este projeto não promete autonomia.** O consumo do painel nunca foi medido;
a placa tem regulador, carregador, sensores e RTC que também consomem. Os
intervalos são configuráveis justamente por isso. O que o firmware faz para
poupar energia:

- **Deep sleep** entre usos, com o painel e-paper mantendo a imagem sem energia,
  os rails de e-paper e áudio desligados e o `GPIO17` retido em HIGH. Dois wakes
  ficam armados: os botões e um timer.
- **Wi-Fi desligado** na maior parte do tempo. Ele liga só para buscar a lista,
  atualizar por BOOT, concluir ou mover pelo modo de edição, falar com o
  assistente e usar o menu Wi-Fi ou o portal. Depois de cada uso ele desliga.
- **Timer de atualização:** acorda a cada `refreshMinutes` (30) somente dentro da
  janela ativa, de `activeStartHour` (7) até `activeEndHour` (23, exclusivo).
  Perto do fim da janela o próximo wake é no início do dia seguinte; fora dela há um único
  wake por timer, no início da janela, e os botões acordam a qualquer hora. Com o RTC inválido, o intervalo é o de atualização.
- **Busca por rede com menos frequência:** o wake por timer só liga o Wi-Fi quando
  a última busca tem `fetchMinutes` (120) ou mais, ou quando o relógio é inválido
  (a conexão acerta a hora pelo NTP). Nos outros wakes, só redesenha com o cache.
- **Sem busca com bateria baixa:** o wake por timer **não liga o Wi-Fi com menos de
  10%** de bateria, porque o pico de transmissão pode derrubar a tensão e reiniciar
  o aparelho em laço. A tela ainda é redesenhada, com a lista do cache. BOOT e as
  demais ações do usuário não têm essa trava.
- **Rede travada:** no wake por timer, um limite de 120 s reinicia o aparelho se a
  conexão não terminar, para não deixar o rádio ligado.
- **Refresh parcial e completo:** o redesenho comum é parcial, sem piscar, a partir
  da última moldura guardada na memória RTC. O refresh **completo** (que pisca)
  ocorre no primeiro redesenho do dia, a cada 8 parciais, quando a moldura guardada
  é inválida (boot frio ou queda de energia) e quando a última tela mostrada antes
  do sono não era a de tarefas.
- **Wake por botão** mostra a lista do cache na hora; a rede só é usada se você
  pedir a atualização ou falar.

O roteiro para medir o consumo real, e o que ainda não foi medido, está em
[docs/VALIDACAO_ENERGIA_WAKE.md](docs/VALIDACAO_ENERGIA_WAKE.md). Se quiser, anote o
percentual da bateria ao longo de alguns dias: serve como informação, não como
medida de corrente nem de autonomia.

## Compilar e gravar

Projeto [PlatformIO](https://platformio.org/), framework Arduino. Dois perfis:

| Ambiente | Uso | USB CDC | Firmware |
|---|---|---|---|
| `esp32-s3-devkitc-1` (padrão) | Depuração com cabo | Ligado | `C:/pio-builds/ESP32_EINK/esp32-s3-devkitc-1/firmware.bin` |
| `battery` | Uso normal fora do cabo | Desligado | `C:/pio-builds/ESP32_EINK/battery/firmware.bin` |

```powershell
pio run -e esp32-s3-devkitc-1   # compila o perfil de depuração, sem gravar
pio run -e battery              # compila o perfil de bateria, sem gravar
pio run -e battery -t upload    # grava o perfil de bateria (ajuste upload_port)
pio device monitor -e esp32-s3-devkitc-1   # serial; só no perfil de depuração
```

- **Grave o perfil `battery` antes de usar o aparelho sem cabo.** O USB CDC nativo do
  ESP32-S3 trava o chip quando o VBUS some (ver `platformio.ini`), então o perfil
  de bateria não o inicializa e **não tem console USB**.
- `platformio.ini` fixa `upload_port` e `monitor_port` em `COM7` e `build_dir` em
  `C:/pio-builds/ESP32_EINK`: em outra máquina ou sistema, ajuste os dois (porta e
  diretório de build).
- O diretório de build é `C:/pio-builds/ESP32_EINK` (`build_dir`), fora do projeto,
  para evitar falhas do linker MinGW com caminhos acentuados no Windows. A
  ferramenta `tools/power_test.ps1` exige esse caminho.
- Um `pio run -e battery -t upload` comum grava só o bootloader, a tabela de
  partições, o `boot_app0` e a aplicação: a configuração salva em NVS (Wi-Fi,
  gateway, chave) e o LittleFS (cache) são preservados. Mudar o `partitions.csv` ou
  apagar a flash (erase) os apaga.
- O primeiro boot (ou o primeiro depois de apagar a flash) formata a partição do
  LittleFS, que guarda só o cache da lista, descartável: ele é refeito na próxima
  busca.

### Atualizar só a aplicação

`tools/power_test.ps1` (PowerShell 7) grava somente a aplicação em `0x10000` e
confere com `verify-flash`, sem tocar em bootloader, tabela de partições, NVS
(configurações) nem LittleFS (cache). Sem argumentos só mostra a ajuda. Não instala
nem baixa dependências.

```powershell
pwsh -NoProfile -File tools/power_test.ps1
pwsh -NoProfile -File tools/power_test.ps1 -Action Build -Profile battery
# Simulação: não abre COM nem compila/grava.
pwsh -NoProfile -File tools/power_test.ps1 -Action Flash -Profile battery -Port COM7 -DryRun
# Gravação real, com um Python que tenha esptool v5:
pwsh -NoProfile -File tools/power_test.ps1 -Action Flash -Profile battery -Port COM7 -EsptoolPython <caminho>\python.exe
```

Procedimento, rollback e limites em
[docs/VALIDACAO_ENERGIA_WAKE.md](docs/VALIDACAO_ENERGIA_WAKE.md).

O particionamento (`partitions.csv`) reserva 3 MiB para o firmware, sem OTA, e cerca
de 4,75 MiB de LittleFS, onde fica apenas o cache da lista.

## Verificações

Rode na raiz do repositório. Os runners são verificações de software, não ensaios
de hardware nem de corrente.

```powershell
pio run -e battery
pio run -e esp32-s3-devkitc-1
python tools/check_project.py
python tools/check_integrations.py
python test/host/todo_check.py        # suítes da lista, tela, política e edição
python test/host/assistant_check.py   # módulos do assistente (sem PlatformIO)
```

```sh
cd gateway && npm run lint && npm test && npm run build
```

`check_integrations.py` já inclui os dois runners host e o trio do gateway, e exige
um compilador C++ no PATH (ou em `CXX`), Node 22 ou posterior e, para o kit
PowerShell, `pwsh`. `check_project.py` baixa o cJSON 1.7.17 se não achar uma cópia
local. Detalhes das suítes em [test/host/README.md](test/host/README.md).

Para depurar com cabo, com o perfil `esp32-s3-devkitc-1` e o aparelho acordado:

```powershell
python tools/device_console.py "stayawake 1" --timeout 3
python tools/device_console.py status --timeout 3
python tools/device_console.py boot-metrics --timeout 10
python tools/device_console.py refresh --timeout 3     # busca a lista agora
python tools/device_console.py portal --timeout 3      # abre o Portal (config) sem os botões
python tools/device_console.py "stayawake 0" --timeout 3
```

`portal` abre o mesmo portal do menu Wi-Fi e prende o aparelho nele até salvar
(reinicia) ou BOOT longo; nesse tempo a serial não responde. A linha `Portal AP`
pode não chegar ao console: confirme pela rede `Tarefas-XXXX` no ar.

O console exige `pyserial` e `--port` quando a porta não é `COM7`. Acorde o
aparelho antes de cada sessão.

## Estrutura do projeto

```
.gitignore, .vscode/, .kilo/   configuração de editor e de ferramentas do autor
CLAUDE.md           instruções de trabalho do repositório
src/
  main.cpp          boot, wake por botão e por timer, entrada em deep sleep
  app/              máquina de estados: tela de tarefas, menus, edição, assistente
  todo/             cache, cliente do gateway, política de refresh, edição, contexto
  assistant/        assistente: WebSocket do Gemini Live, ferramentas, protocolo
  ui/               canvas, fontes, menus, teclado, tela de tarefas, feedback
  display/          driver do SSD1681 e moldura retida na memória RTC
  board/            energia, botões, RTC, SHTC3, bateria, regras de wake e sono
  audio/            codec ES8311, captura e reprodução do assistente
  net/              Wi-Fi, portal de configuração, configurações (NVS), HTTP
  config/pins.h     pinagem da placa
include/, lib/      README padrão do PlatformIO; lib/es8311/ é o driver do codec
gateway/            gateway Google Apps Script (ferramentas de tarefa, vault, agenda)
docs/               contrato de tarefas, assistente, validação de energia
docs/superpowers/   design e planos desta reescrita
test/host/          testes em C++ e Python no PC, sem PlatformIO
test/README         README padrão do PlatformIO
tools/              scripts de verificação, console serial, gravação app-only
tools/fonts/        fontes Open Sans usadas por font2header.py
platformio.ini      perfis esp32-s3-devkitc-1 e battery
partitions.csv      3 MiB de app e LittleFS
```

## Limitações conhecidas

- **Sem garantia de autonomia** e sem medição de corrente (veja "Bateria").
- **Relógio fixo em UTC-3** (`BRT3`): o RTC e a data na tela usam esse fuso sem
  horário de verão. O fuso configurável no portal vale para o assistente, e o do
  gateway define o que é "hoje" para as tarefas.
- **Conflito do Obsidian Git:** o gateway recusa tudo sem escrever e a tela mostra
  `conflito`; a solução é resolver no PC.
- **Texto das tarefas só pelo PC ou pela voz:** sem teclado, os botões só concluem
  e movem. Reabrir uma tarefa é editar o arquivo no PC.
- **TLS sem verificação de certificado** (`setInsecure()`) nos clientes do
  assistente e da consulta de modelos: a conexão é cifrada, mas não autentica o
  servidor por certificado. Há risco de interceptação ativa, inclusive do token do
  gateway e da chave Gemini. Não trate esse modo como TLS validado.
- **Latência do e-paper:** o refresh parcial leva cerca de meio segundo e o completo
  alguns segundos, conforme medições de driver do firmware antigo. Não é garantia
  de resposta instantânea.
- **Validação física limitada:** os testes host não provam o comportamento do
  rádio, do painel nem do consumo.
