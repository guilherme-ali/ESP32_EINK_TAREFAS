# Validação de energia e wake

## Estado e limites

O consumo do painel de tarefas **nunca foi medido**. Este guia descreve o que o
firmware faz para poupar energia, como medir e como instalar para medir. Ele não
certifica corrente, autonomia, latência nem aprovação física, e **nenhum número de
autonomia deve ser prometido ou estimado** a partir de percentual de bateria,
tensão isolada ou compilação.

- Compilações e testes host (`todo_check.py`, `assistant_check.py`) provam a lógica
  de política, não o rádio, o painel nem a corrente.
- O consumo do MCU não é o consumo da placa: regulador, carregador, sensores, RTC,
  pulls e o slot microSD podem estabelecer o piso.
- Medições do firmware antigo (gravador, tag `v1.0-gravador`) não valem para este.
- Deep sleep reinicia o boot: o que não está na memória RTC ou no LittleFS se perde.

## O que o firmware faz hoje

Fonte: `src/main.cpp`, `src/todo/refresh_policy.*` e `src/net/settings.*`.

| Item | Comportamento |
|---|---|
| Fontes de wake | Botões (EXT1, nível baixo, BOOT e PWR) e um timer, armados em todo sono |
| Intervalo do timer | `refreshMinutes` (padrão 30; 10 a 240), calculado ao dormir |
| Janela ativa | `activeStartHour` (7) a `activeEndHour` (23, exclusivo; 1 a 24). Se agora ou o próximo wake cair fora dela, o timer aponta para o início da janela (fora dela há um único wake por timer, no `start:00`). Botões acordam a qualquer hora |
| Relógio inválido | O timer usa o intervalo de atualização, sem janela, e o wake busca a lista para acertar a hora pelo NTP |
| Busca de rede | No wake por timer só se a última busca tem `fetchMinutes` (padrão 120; até 1440) ou mais, ou se o relógio é inválido |
| Bateria baixa | Abaixo de **10%** o wake por timer não liga o Wi-Fi (leitura feita antes do rádio, sem a queda do TX); redesenha com o cache |
| Rede travada | Um `esp_timer` de 120 s reinicia o aparelho se o wake por timer não terminar; o aviso aparece no boot seguinte |
| Refresh | Parcial no redesenho comum. Completo no primeiro redesenho do dia, a cada 8 parciais, com moldura RTC inválida (boot frio ou queda de energia) e quando a última tela antes do sono não era a de tarefas |
| Moldura | Última imagem 200×200 guardada na memória RTC lenta, com magic e CRC, para a base do refresh parcial depois do wake |
| Sono por inatividade | Depois de `screensaverTimeoutSec` (padrão 120 s) sem uso, redesenha a tela de tarefas e dorme. Áudio, assistente e busca ativos adiam o sono |
| Rails | Antes de dormir: e-paper e áudio desligados, `GPIO17` (latch da bateria) em HIGH e retido, holds nos três rails |

Sequência do **wake por timer** (caminho curto, sem áudio, menu nem `App`):

1. Lê RTC, SHTC3 e bateria.
2. Decide se busca: Wi-Fi e gateway configurados, bateria de 10% ou mais, e lista
   vencida ou relógio inválido.
3. Se busca: conecta só o Wi-Fi (até 12 s), chama `todo_list`, espera o NTP por até
   5 s, grava o cache e desliga o Wi-Fi. Sem conexão, marca `offline` e mantém a lista.
4. Redesenha a tela de tarefas (parcial ou completa), guarda a moldura e dorme de novo.
5. Um toque em BOOT ou PWR em qualquer ponto interrompe o caminho curto e leva à tela
   de tarefas, sem executar uma segunda ação.

Com os padrões, são cerca de dois wakes por hora dentro da janela (por volta de 32
por dia) e uma busca a cada quatro deles. Isso é a política, não uma estimativa de
consumo.

No perfil de depuração (USB CDC), a serial mostra `[Sleep] wake por timer em Ns`,
`[TimerWake] busca=... bateria=... status=... completo=... mostrado=...` e
`[Rest] completo=... parciais=...`. No perfil `battery` não há console.

## Roteiro de medição do painel

Requer um instrumento de corrente com resolução de microampere **e captura de
picos** (wake, Wi-Fi e refresh), ligado na alimentação da bateria, com o perfil
**`battery`** e o USB desconectado. O USB mascara o consumo e a falha de latch, e
nunca se desliga o `GPIO17` para simular economia. Não use percentual, tensão
isolada ou a referência de 4,086 V da curva da bateria como corrente.

1. **Registro da execução:** revisão da placa, binário e perfil (SHA-256), data,
   tensão e estado da bateria, valores de `refreshMinutes`, `fetchMinutes`, janela
   e tempo para dormir, redes Wi-Fi vistas, instrumento e queda que ele introduz,
   presença do microSD.
2. **Piso de deep sleep:** deixe estabilizar entre dois wakes e meça a corrente de
   repouso. Confira os rails e o latch em HIGH.
3. **Wake por timer sem busca** (lista dentro de `fetchMinutes`): integre a energia
   do ciclo inteiro, do wake ao sono, com refresh parcial. Repita para o completo
   (primeiro do dia, ou o 9º redesenho seguido).
4. **Wake por timer com busca:** integre o ciclo com Wi-Fi, `todo_list`, NTP e
   redesenho. Separe, quando o instrumento permitir, conexão, requisição e refresh.
   Repita com Wi-Fi indisponível, para o caso `offline` e o limite de conexão.
5. **Bateria abaixo de 10%:** confirme que o wake por timer não liga o Wi-Fi. Só
   com procedimento elétrico seguro (por exemplo fonte de bancada com limite de
   corrente no lugar da bateria); nunca descarregue uma LiPo para testar.
6. **Wake por botão:** BOOT (abre a captura do assistente; curto atualiza) e PWR
   (tela de tarefas). Meça até a tela pronta e depois o sono por inatividade.
7. **Sessão do assistente e atualização por BOOT:** energia de uma sessão e de uma
   busca manual.
8. **Janela ativa:** confirme que o último wake do dia aponta para o início da janela
   seguinte: fora da janela deve ocorrer exatamente um wake por timer, no início da janela, e nenhum outro; os botões acordam a qualquer hora.
9. **Repetição:** pelo menos 30 ciclos por caminho principal (timer sem busca, timer
   com busca, BOOT, PWR), registrando cada tentativa, falha e invalidez, com mediana,
   p95 e máximo, sem excluir falhas em silêncio.
10. **Orçamento diário:** somente depois das medições, some `número de ciclos ×
    energia por ciclo` de cada caminho mais o piso de repouso, com a incerteza.
    Autonomia só pode ser descrita como resultado medido, com as condições (Wi-Fi,
    janela, intervalos, temperatura) e a incerteza, nunca como promessa.

**Sem instrumento de corrente**, faça só os ensaios funcionais (itens 5, 6 e 8 pelo
comportamento, mais o aviso de rede travada no boot) e registre `consumo
quantitativo não validado`. Uma anotação do percentual de bateria por alguns dias
é permitida como informação, sem converter em autonomia.

### Verificação funcional rápida

Com o perfil de depuração e o cabo (sem valer como medição de energia):

- A tela de tarefas aparece após o sono e `[Sleep] wake por timer em Ns` bate com
  o intervalo esperado, inclusive `relógio inválido` quando o RTC não tem hora.
- Um toque durante o wake por timer leva à tela de tarefas sem abrir captura.
- O 9º redesenho parcial seguido é completo, e o primeiro do dia também.
- Wi-Fi fora do ar gera `offline` na tela, com a lista do cache preservada.
- `conflito` aparece quando o arquivo no vault tem marcadores de conflito.

## Ferramenta segura

Execute da raiz do projeto, em PowerShell 7. O script é
[`tools/power_test.ps1`](../tools/power_test.ps1), em ASCII.

| Ação | Efeito |
|---|---|
| sem argumentos / `Help` | Ajuda offline, sem Python e sem hardware |
| `Check` | Confere layout, Python/PlatformIO locais e inventário do binário; sem build nem serial |
| `Build` | Build somente do perfil escolhido; não executa runners nem upload |
| `Flash` | Única ação com hardware; exige porta explícita, build feito nesta chamada e esptool v5 |
| `Metrics` | Apenas imprime o comando serial para uso separado; exige o perfil debug e a porta |
| `-DryRun` | Plano textual, sem Python, build, serial ou flash |

```powershell
pwsh -NoProfile -File tools/power_test.ps1 -Action Help
pwsh -NoProfile -File tools/power_test.ps1 -Action Check -Profile battery
pwsh -NoProfile -File tools/power_test.ps1 -Action Build -Profile battery -DryRun
pwsh -NoProfile -File tools/power_test.ps1 -Action Flash -Profile debug -Port COM7 -DryRun
pwsh -NoProfile -File tools/power_test.ps1 -Action Metrics -Profile debug -Port COM7
```

`COM7` é exemplo, não autodetecção. Nenhum desses exemplos acessa hardware.
`Check` avisa se não encontrar esptool v5; o inventário não aprova uma gravação.

O Python do PlatformIO é procurado em `$HOME/.platformio/penv/Scripts/python.exe` e
em `tools/.venv-benchmark/Scripts/python.exe`, se existir; `-PlatformIOPython`
aceita um caminho explícito. O script verifica a importação isolada e o Core v6, sem
usar `pio` nem um Python arbitrário do PATH. Para o esptool, sonda os mesmos
ambientes e exige o módulo **v5**; se não existir, forneça `-EsptoolPython`
apontando um `python.exe` confiável já instalado. Não há download nem instalação
automática. O build recusa pacotes ausentes e conexões de rede, e o bloqueio usa o
Core v6 instalado, devendo ser revisto ao migrar de versão.

| Perfil | Ambiente PlatformIO | Aplicação |
|---|---|---|
| `battery` | `battery`, USB CDC desligado | `C:/pio-builds/ESP32_EINK/battery/firmware.bin` |
| `debug` | `esp32-s3-devkitc-1`, USB CDC ligado | `C:/pio-builds/ESP32_EINK/esp32-s3-devkitc-1/firmware.bin` |

Não use só a existência ou a data de `firmware.bin` como prova de build atualizado.
`Flash` compila primeiro o perfil escolhido, exige sucesso e arquivo não vazio de
até 3 MiB, registra o SHA-256 e protege o binário contra alteração durante a
gravação. Falha de build não permite gravar o binário antigo. O lock vale só para
chamadas deste script: **não execute em paralelo com PlatformIO, checkers ou outro
processo de build**.

## Instalação app-only

Antes: guarde um binário baseline compatível e o SHA-256 dele fora da pasta de
build, e não sobrescreva o único baseline ao compilar um candidato. Confira a
revisão da placa, as partições e a alimentação estável, e feche consoles e
monitores. Para esta etapa não use `pio ... -t upload`.

Somente na bancada, com o aparelho conectado e a porta confirmada:

```powershell
# Apenas build; não grava.
pwsh -NoProfile -File tools/power_test.ps1 -Action Build -Profile battery
# Substitua pelo python.exe real, com esptool v5 já instalado.
$esptoolPython = '<pasta do Python>\Scripts\python.exe'
pwsh -NoProfile -File tools/power_test.ps1 -Action Flash -Profile battery -Port COM7 -EsptoolPython $esptoolPython
```

`Flash` usa somente `write-flash 0x10000 firmware.bin`, seguido de
`verify-flash 0x10000 firmware.bin`, via `python -I -m esptool` v5, com
`--chip esp32s3 --port COMn --baud 460800`. Mantém bootloader, partições, NVS
(configurações) e LittleFS (cache). Não há erase completo, `--erase-all`, `--force`,
OTA nem imagem mesclada. O apagamento setorial inerente ao `write-flash` fica na
faixa da aplicação. O layout exigido é a aplicação em `0x10000` com 3 MiB; se o
layout real diferir, pare, sem migrar partições. A gravação deixa o chip em
bootloader (`--after no-reset`); a verificação seguinte reconecta e só então pede
`--after hard-reset`. Falha nunca é declarada como sucesso, e o USB pode
reenumerar: não insista em outra porta sem conferir.

## Diagnóstico USB versus bateria

No perfil **debug**, com USB e o aparelho acordado, `Metrics` imprime:

```powershell
python tools/device_console.py boot-metrics --port COM7 --timeout 10
```

Esse comando **abre a serial** se executado à parte. Guarde `[Boot]`, `[BootMetrics]`
e `[DiagDone] boot-metrics` do mesmo boot; os marcos são relativos ao boot, não ao
instante físico do botão, e relógios de boots diferentes não se subtraem.
`valid_audio_us=unmeasured` é um limite explícito, não zero.

Para consumo, instale o perfil **battery**, desligue o USB e meça na alimentação da
bateria. Medir o firmware de depuração com o cabo removido não equivale a medir o
`battery`, que é outra configuração e não tem console USB. Logs e USB não entram na
comparação energética final.

## Rollback app-only

Use o **binário baseline arquivado**, do mesmo layout e com o hash anotado. Não use
`Flash` do script para o rollback, pois ele recompila o candidato atual. Somente na
bancada, com esptool v5 já instalado, execute separadamente:

```powershell
# Substitua ambos os caminhos e a porta por valores reais conferidos.
$esptoolPython = '<pasta do Python>\Scripts\python.exe'
$baseline = '<pasta de backup>\baseline-battery-firmware.bin'
Get-FileHash -LiteralPath $baseline -Algorithm SHA256
& $esptoolPython -I -m esptool --chip esp32s3 --port COM7 --before usb-reset --after no-reset write-flash 0x10000 $baseline
# Prossiga somente se write-flash terminou com código 0.
& $esptoolPython -I -m esptool --chip esp32s3 --port COM7 --before no-reset --after hard-reset verify-flash 0x10000 $baseline
```

Não execute a verificação nem volte ao uso se a escrita falhou, e não declare
sucesso se o verify falhar. Nunca apague a flash, grave bootloader, partições, NVS ou
LittleFS, nem restaure um dump completo. Faça um teste de fumaça depois.

## Áudio do assistente (herdado do firmware antigo)

O áudio do assistente reaproveita o codec, o nivelador e a curva de volume do
firmware antigo. Os ensaios abaixo foram feitos nele, em bancada, e não foram
repetidos no painel. Os artefatos desses ensaios não estão neste repositório (ficam
no histórico e na tag `v1.0-gravador`).

- **Nivelador de fala** (só na reprodução): makeup máximo +6 dB; limiar RMS -18 dBFS,
  razão 3:1 e soft knee de 6 dB; gate -50 dBFS; detector RMS de 20 ms e ataque/release
  de ganho de 5/120 ms; teto de pico de 0,5 FS (cerca de -6,02 dBFS); atraso de cerca
  de 5 ms. Numa resposta real o RMS subiu cerca de 2,4 dB, com o pico em -6 dBFS.
- **Curva de volume:** zero é mudo e desliga o amplificador; até 60% a curva é a
  nominal; acima disso há reforço progressivo, +2 dB em 80% e **+4 dB em 100%**, só
  para fala já limitada pelo nivelador. O PCM bruto permanece nominal.
- **Limites:** o reforço de +4 dB foi o teto escolhido porque +6 dB aumentou muito a
  distorção. Os níveis medidos são da cadeia alto-falante, sala e microfone do PC,
  não SPL calibrado nem a THD isolada do amplificador. A THD da cadeia chegou a
  14% a 16% em 500 Hz e 2 kHz com o reforço, e não se afirma ausência de distorção.
  O reforço pode consumir mais durante a reprodução.
- **Primeiro bloco e feedback visual:** o refresh parcial do feedback "Ouvindo"
  levou cerca de 0,6 s e o completo inicial cerca de 2,1 s, medidos por marcos de
  software e BUSY do driver. Não são medições ópticas.

## Verificação de software

Na raiz do clone (nada disso toca hardware):

```powershell
pio run -e battery
pio run -e esp32-s3-devkitc-1
python tools/check_project.py
python tools/check_integrations.py
python test/host/todo_check.py
python test/host/assistant_check.py
```

```sh
cd gateway && npm run lint && npm test && npm run build
```

O kit PowerShell tem teste offline próprio (`tools/power_test_test.ps1`, executado por
`check_integrations.py`), que confere o parser, o ASCII, a ajuda, os planos de
`DryRun` e os links locais deste guia. Ele não simula uma compilação nem comprova o
funcionamento do Core.

## Referências

- [Configuração atual de perfis e build_dir](../platformio.ini).
- [Layout de partições](../partitions.csv) e [console de diagnóstico](../tools/device_console.py).
- [Espressif: write-flash e apagamento setorial](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html).
- [Espressif: verify-flash](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/advanced-commands.html).
- [Espressif: modos de reset](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/advanced-options.html).
