# Painel de tarefas e-ink — design

- **Data:** 2026-12-04
- **Status:** aprovado em 2026-12-04
- **Repositório de destino:** `ESP32_EINK_TAREFAS` (novo; ver "Repositórios")
- **Depende de:** formato de `Tarefas.md`/`Compras.md` já em produção no vault, documentado
  em `docs/CONTRATO_TAREFAS.md`

## Por quê

O gravador ESP32 e-ink foi para a gaveta porque precisava ser carregado para todo lado.
O novo propósito é um **painel fixo na mesa, na bateria e independente**: a tela de repouso
mostra as tarefas do dia, e a voz adiciona e risca tarefas. A lista mora no vault Obsidian
(`Tarefas.md` na raiz), que acabou de ser reorganizado para isso, e é editada também no PC.

Decisões do usuário nesta conversa:

- O que a tela mostra: **tarefas abertas + concluídas hoje (riscadas)**.
- O layout é o **"A" com dia e hora no topo e clima no rodapé** (esboço abaixo).
- O aparelho fica **na bateria**, não no USB.
- É **standalone**: usa só Wi-Fi e não depende do celular.
- Os recursos: **versão enxuta**. Ficam o assistente de voz e o portal Wi-Fi; sai todo o resto
  do gravador.
- A implementação: **ferramentas de tarefa no gateway** (abordagem B).
- O projeto antigo é preservado num **repositório separado**, que será arquivado.

## Objetivos

1. Usar a tela de tarefas como tela de repouso e também como tela inicial com o aparelho acordado.
2. Comandos de voz:
   - **adicionar** tarefa numa seção;
   - **concluir** uma ou várias tarefas, com casamento pelo texto falado;
   - **adicionar à lista de compras**;
   - continuar fazendo o que o assistente já faz (agenda, notas na Inbox, busca no vault e
     busca web opcional).
3. Atualizar sozinho na bateria: redesenhar periodicamente sem rede e reler a lista pela rede
   com menos frequência.
4. Arquivar todo dia as tarefas concluídas antes de hoje e limpar as compras marcadas, sem
   intervenção.
5. Tirar do código tudo que não serve ao novo propósito.

## Não-objetivos

- Gravador de áudio, notas locais, reprodução, transcrição, Google Drive, ponte BLE, app
  Android e wallpapers. Tudo isso continua no repositório antigo.
- Relógio atualizado a cada minuto, que não é viável na bateria.
- Mostrar a lista de compras na tela, que é só por voz.
- Criar ou editar o texto de uma tarefa pelos botões (sem teclado). Pelos botões, só dá para
  **concluir** e **mover de seção**.
- Prazos e datas por tarefa. A porta fica aberta pela convenção `📅 AAAA-MM-DD`, que não
  conflita com o formato atual.
- "Desfazer" por ferramenta dedicada. Para reabrir uma tarefa, edita-se no PC.
- Prometer autonomia em dias. O consumo nunca foi medido
  (`docs/VALIDACAO_ENERGIA_WAKE.md`).

## Anti-objetivos (falha mesmo que "funcione")

- Quebrar o formato de `Tarefas.md`/`Compras.md`, que é contrato com o vault: títulos literais
  `## Casa`/`## Trabalho`/`## Mestrado`, `- [ ] texto` e `- [x] texto ✅ AAAA-MM-DD`.
- O assistente dizer "feito" sem `ok=true` do gateway. A regra já existe e não pode regredir.
- Duplicar ou perder tarefa numa retentativa ou num conflito com o Obsidian Git do PC.
- A tela parecer atual sem estar: hora parada com cara de relógio, ou lista velha sem aviso.
- Depender do celular para qualquer função.
- Perder o projeto do gravador.

## Restrições

- **Placa:** Waveshare ESP32-S3-ePaper-1.54 V2, e-paper 200×200 preto e branco (SSD1681),
  com refresh parcial já implementado (`EPaperDisplay::displayPart`/`initPartial`). Há dois
  botões, BOOT e PWR, RTC PCF85063, sensor SHTC3 e leitura de bateria.
- **Fontes:** `FONT_BODY` (16 px), `FONT_EMPHASIS` (negrito 16 px) e `FONT_CLOCK` (40 px). Todas
  **já cobrem Latin-1 (0x20–0xFF)** e `Canvas` decodifica UTF-8, então os acentos já funcionam.
- **Bateria:** usar o ambiente PlatformIO `battery`, com USB CDC desligado por causa do bug
  documentado no `platformio.ini`. O consumo é desconhecido, por isso os intervalos são
  configuráveis.
- **Gateway:** Google Apps Script Web App com deploy manual (README do gateway).
  - Requisição e resposta até 32 KiB, orçamento de 25 s por chamada e `vault_read` até 24 KiB.
  - Mutações são idempotentes pelo ledger, com retentativa em conflito de SHA.
  - O **ledger tem teto de 400 ids e não expira** (`gateway/README.md:279`). Com uso diário,
    lota em semanas, e este projeto tem de resolver isso.
- **Assistente:** Gemini Live com allowlist de modelos gratuitos (`src/assistant/README.md`).
  Hoje aceita `gemini-3.8-live` e `gemini-3.1-flash-live-preview`; este projeto troca para
  `gemini-4-live` com reserva `gemini-3.8-live` (ver "Assistente" no firmware).
  O firmware já injeta contexto na instrução de sistema (`live_protocol.cpp:81-96`).
- **Sincronização do PC:** o Obsidian Git faz commit, pull (merge) e push a cada 5 min. Edições
  do aparelho chegam ao PC em até ~5 min, e as do PC chegam ao GitHub também em até ~5 min.
- **Repositório público:** nenhum dado pessoal (tarefas, tokens, nomes de projetos de trabalho)
  em commits, fixtures ou exemplos. Use textos neutros nos testes.

## Abordagens consideradas

| Abordagem | Resultado |
|---|---|
| A. Só instruções + `vault_append`/`vault_replace` | Rejeitada. "Fiz X, Y e Z" viraria 3 chamadas e 3 commits (10–20 s), o modelo escreveria as linhas e poderia quebrar o formato, e ninguém arquivaria as concluídas. |
| **B. Ferramentas de tarefa no gateway** | **Escolhida.** O formato é escrito e lido num lugar só (o gateway, com testes), cada comando vira um commit e o arquivamento é diário no servidor. Custo: mexer no gateway e republicar o Apps Script uma vez. |
| C. Lista local no aparelho com sincronização | Rejeitada. A voz precisa de rede de qualquer jeito, e duas cópias da lista (aparelho e PC) geram conflito sem ganho. |

## Repositórios

- **Antigo, `guilherme-ali/ESP32_EINK` (público):** recebe a tag anotada `v1.0-gravador` no
  `main` atual (`bf0ebc6`) e depois é **arquivado** no GitHub. Nada é apagado.
- **Novo, `guilherme-ali/ESP32_EINK_TAREFAS` (público):**
  - Cópia com o histórico completo do antigo.
  - Clone local numa pasta fora do Google Drive e sem acento no caminho, o que torna
    dispensável o `build_dir` fixo (a remoção fica a critério do construtor).
- **Privacidade (decisão do usuário: nada pessoal no repositório público):**
  - entra `docs/CONTRATO_TAREFAS.md`, um documento curto só com o formato de `Tarefas.md` e
    `Compras.md` (títulos, linhas, `✅`, regras de leitura), com exemplos neutros;
  - entra este design, sem caminhos locais do usuário, sem tarefas reais e sem nomes de
    notas pessoais;
  - o design e o plano da reorganização do vault **não entram**. Eles vão para o vault, que é
    privado, em `90_Arquivo/Reorganização 2026-12/`;
  - fixtures e testes usam textos neutros.
- Criar o repositório, enviar, arquivar e taguear são ações externas: só com o OK explícito do
  usuário.

## Gateway: ferramentas novas

Todas passam pelo pipeline existente: autenticação, validação de schema e, nas mutações, o
`mutate()` com ledger, reconciliação e retentativa em `SHA_CONFLICT`.

- **Caminhos:** as ferramentas de tarefa e a manutenção usam caminhos **fixos na raiz do
  repositório do vault**: `Tarefas.md`, `Compras.md` e `90_Arquivo/Tarefas concluídas.md`.
  Esses caminhos **não dependem do `VAULT_PREFIX`**, que continua restringindo só as
  ferramentas genéricas `vault_*`.
- **"Hoje"** é sempre a data no `TIME_ZONE` do gateway.

**Regras de leitura comuns às ferramentas:**

- `- [x] texto` **sem** `✅ data` conta como **concluída hoje**. É o que o Obsidian grava quando
  a caixa é marcada no PC, já que o vault não usa o plugin Tasks.
- `- [ ] texto ✅ data` é uma tarefa reaberta no PC: conta como **aberta**, e o sufixo é ignorado
  na exibição e no casamento.
- **Conflito do Obsidian Git:** se `Tarefas.md` ou `Compras.md` contiver uma linha que começa com
  `<<<<<<<`, `=======` ou `>>>>>>>`:
  - `todo_list` e todas as mutações e a manutenção **recusam com `FILE_CONFLICTED`, sem
    escrever nada**;
  - a resolução é manual, no PC.

### `todo_list` (leitura)

- **Sem argumentos.** Retorna, por seção e na ordem do arquivo:
  ```json
  { "date": "2026-12-04",
    "sections": [ { "name": "Casa", "open": ["…"], "doneToday": ["…"] } ],
    "openCount": 4, "doneTodayCount": 1 }
  ```
- `doneToday` contém as `- [x]` com `✅` de hoje e as `- [x]` sem data (regra acima). `[x]` com
  `✅` de outro dia não aparece.
- O texto é devolvido sem o marcador nem o sufixo `✅ data`.
- Linhas fora das três seções, ou fora do formato, são ignoradas.
- Seção ausente no arquivo vira lista vazia, não erro. Arquivo ausente é `NOT_FOUND`.

### `todo_add` (mutação)

- **Argumentos:** `section` (`"Casa"|"Trabalho"|"Mestrado"`) e `items` (1–10 strings).
- **Cada item:** uma linha só, não vazio depois de `trim`, até 120 caracteres. Se vier com
  `- [ ] ` no início, o prefixo é removido.
- **Onde insere:** como `- [ ] item` ao fim da seção, **antes das linhas em branco que
  precedem o próximo título**. A lista continua "tight" no Obsidian; é a correção do Minor 4 da
  revisão do vault.
- **Duplicata:** item idêntico a uma tarefa aberta de qualquer seção não é inserido e volta em
  `alreadyOpen`.
- **Retorno:** `{ added: [...], alreadyOpen: [...] }`. Se nada for inserido, não há commit.

### `todo_done` (mutação)

- **Argumentos:** `items` (1–10 strings), com o texto da tarefa como o modelo o recebeu do
  contexto.
- **Casamento por item:**
  1. igualdade exata depois de `trim`;
  2. se não houver, igualdade ignorando maiúsculas, acentos e espaços repetidos, desde que
     **única**.
- **Ao casar:** `- [ ] t` vira `- [x] t ✅ AAAA-MM-DD`, preservando o texto original. Se a
  linha já tinha um sufixo `✅` antigo (tarefa reaberta), ele é substituído, nunca duplicado.
- **Retorno:** `{ done: [...], notFound: [...], ambiguous: [...] }`, com um commit para todos os
  itens casados. Sem nenhum casado, não há commit e o retorno tem `ok=true` com as listas.

### `todo_move` (mutação)

- **Argumentos:** `item` (string) e `section` (`"Casa"|"Trabalho"|"Mestrado"`).
- **Casamento:** com as mesmas regras do `todo_done`, só entre as tarefas **abertas**.
- **Efeito:** a linha é removida da seção de origem e inserida ao fim da seção de destino,
  pela mesma regra de inserção do `todo_add` e sem alterar o texto. É um commit só.
- **Retorno:** `{ moved: {item, from, to} | null, notFound, ambiguous, alreadyThere }`. Sem
  mudança, não há commit.

### `shopping_add` (mutação)

- **Argumentos:** `items` (1–10, mesmas regras do `todo_add`).
- Acrescenta `- [ ] item` ao fim de `Compras.md`.
- Duplicatas abertas vão para `alreadyOpen`.

### Proteção do contrato

- `vault_create`, `vault_append` e `vault_replace` passam a **recusar** `Tarefas.md` e
  `Compras.md` com o código `USE_TODO_TOOLS`.
- `vault_read` e `vault_search` continuam permitidos.

### Manutenção diária (gatilho do Apps Script)

- **Instalação:** uma função `installTriggers()`, que o usuário executa uma vez no editor,
  instala um gatilho diário às 03:00 do `TIME_ZONE` para `dailyMaintenance()`. Rodar de novo
  não duplica o gatilho.
- **O que `dailyMaintenance()` faz:**
  1. Move as linhas `- [x] … ✅ D` com `D < hoje` de `Tarefas.md` para
     `90_Arquivo/Tarefas concluídas.md`, sob `## AAAA-MM` do mês de `D` (cria o título se
     faltar, em ordem cronológica). As linhas `- [x]` **sem data** também são movidas, com
     `✅ <ontem>`, porque foram marcadas no PC antes da execução das 03:00. Nas abertas
     reabertas (`- [ ] … ✅ D`), o sufixo é removido. A ordem é: acrescentar no arquivo morto primeiro e depois
     remover de `Tarefas.md`. Uma falha no meio pode duplicar, mas nunca perder. A
     reexecução é idempotente e não duplica uma linha que já está no arquivo morto no mesmo
     mês.
  2. Remove as linhas `- [x]` de `Compras.md`.
  3. **Poda o ledger:** remove entradas `done` com mais de 14 dias. Novas entradas ganham
     carimbo de tempo. Entradas `pending` nunca são podadas automaticamente, e entradas antigas
     sem carimbo são tratadas como do dia da primeira manutenção.
- Usa o mesmo lock do gateway e trata `SHA_CONFLICT` relendo e tentando de novo.

### Schema e testes

- As 5 declarações (`todo_list`, `todo_add`, `todo_done`, `todo_move`, `shopping_add`) entram em
  `gateway/tool-schema.json` e na cópia literal
  `src/assistant/tool_schema.h`. O `test/host/assistant_schema_test.py` continua comparando as
  duas.
- Casos obrigatórios em `gateway/test/`:
  - o `Tarefas.md` real com as três seções e uma seção vazia;
  - inserção antes da linha em branco, e na última seção sem linha em branco no fim;
  - arquivo com CRLF;
  - `✅` perto da meia-noite, com UTC já no dia seguinte e o `TIME_ZONE` ainda em hoje;
  - `[x]` sem data (exibida como feita hoje; arquivada como ontem) e `[ ]` com `✅` antigo;
  - marcadores de conflito, que recusam todas as ferramentas e a manutenção sem escrever;
  - casamento com acento e maiúscula diferentes, `notFound` e `ambiguous`;
  - duplicata em `alreadyOpen`;
  - retentativa com o mesmo id, sem efeito duplicado;
  - recusa de `vault_*` em `Tarefas.md`;
  - manutenção idempotente e poda do ledger.

## Firmware

### O que sai

- Gravação e notas: `src/storage/`, `src/sync/`, telas de notas e gravação.
- Transcrição e Drive: `net/gdrive.*`, `net/stt.*` e as partes do `net/gemini_client.*`
  usadas só nisso.
- Ponte BLE: `src/connectivity/ble_relay.*`, `relay_protocol.*`, o fallback de rede
  `NetworkRoute` e a dependência NimBLE.
- `companion-android/`, `src/ui/wallpapers.h` e `lockscreen.*`.
- Os testes host desses módulos.
- **Cuidado ao remover `net/stt.*`:** a escolha do modelo Live (`app.cpp:690-701`) usa
  `SttNet::requestJson` e `SttNet::JsonDocument` para consultar `/v1beta/models/<modelo>`. Esse
  cliente HTTPS+JSON tem de ser preservado (movido para `net/` ou `assistant/`) antes de apagar
  o resto do STT.

A lista exata é do construtor; o critério é "não serve à tela de tarefas nem ao assistente".
`Settings` perde os campos sem uso. **Atenção:** `sttApiKey` é a chave do Gemini usada pelo
assistente; ela fica, com o rótulo do portal renomeado para "Chave Gemini".

### O que fica

- O assistente (`src/assistant/`).
- Codec e áudio, porque o assistente captura e reproduz.
- O feedback de escuta.
- Wi-Fi, HTTP/TLS e o portal de configuração.
- `board/*`, `display/*` e o `Canvas`/fontes.
- O menu, reduzido a: Atualizar agora, Wi-Fi, Configurações e Sobre.

### Tela de tarefas (repouso e inicial)

```
┌──────────────────────────────┐
│ qui, 4 dez     atualiz. 14:30│  FONT_EMPHASIS à esquerda, FONT_BODY à direita
│──────────────────────────────│
│ ☐ Trocar lâmpada da cozinh…  │  até 7 linhas, FONT_BODY, 1 linha por tarefa
│ ☐ Revisar relatório mensal   │  (truncada com "...": a fonte não tem "…")
│ ☐ …                          │
│ ■ Tarefa feita hoje (riscada)│  caixa preenchida + linha atravessando o texto
│──────────────────────────────│
│ 23,5°C · 58%      1/5 · 82%  │  clima | feitas hoje/total do dia · bateria
└──────────────────────────────┘
```

- **Ordem:** todas as abertas, na ordem das seções do arquivo, e depois as feitas hoje.
- **Mais de 7 itens:** mostrar 6 e, na 7ª linha, "+N tarefas".
- **Lista vazia:** "Nada pendente hoje" centralizado.
- **Topo à direita:**
  - `atualiz. HH:MM` com a hora do redesenho, pelo RTC;
  - `offline` se a última tentativa de reler a lista falhou;
  - `conflito` se o gateway respondeu `FILE_CONFLICTED`. Nesse caso a lista mostrada é a do
    cache, e a solução é resolver o conflito no PC;
  - `--:--` se o RTC é inválido.
- **Rodapé:** sem leitura do SHTC3, o campo do clima fica vazio. A configuração
  `showTempHumidity` continua valendo.
- **Sem Wi-Fi ou gateway configurados:** a tela diz "Configure Wi-Fi e gateway: segure PWR para o menu" (a fonte não tem "→").
- **Cache:** a última resposta do `todo_list` fica em LittleFS (`/todo_cache.json`, com o
  instante da busca), para redesenhar sem rede e depois de um boot frio.

### Atualização na bateria

- **Fontes de wake:** os botões (ext1, como hoje) **mais um timer**.
- **Timer:**
  - dispara a cada `refreshMinutes` (padrão 30) dentro de `activeStartHour`–`activeEndHour`
    (padrão 7–23);
  - fora da janela, o próximo wake é em `activeStartHour`;
  - os três valores ficam no portal, em "Configurações".
- **Wake por timer** (caminho enxuto, sem áudio nem menu):
  1. lê RTC, SHTC3 e bateria;
  2. **se a última busca tem `fetchMinutes` (padrão 120) ou mais**, conecta **só Wi-Fi**, chama
     `todo_list`, aproveita para sincronizar o NTP e atualiza o cache;
  3. redesenha e volta a dormir.
- **Refresh:**
  - parcial nos redesenhos comuns;
  - **completo** no primeiro redesenho do dia e a cada 8 parciais, para limpar resquícios;
  - completo também ao trocar de tela.
- **Wake por botão** (uso humano):
  - mostra a tela de tarefas a partir do cache;
  - **BOOT curto** = atualizar agora (`todo_list`);
  - **BOOT segurado** = assistente (push-to-talk, como hoje);
  - **PWR curto** = modo de edição (abaixo);
  - **PWR longo** = menu (Atualizar agora, Wi-Fi, Configurações, Sobre). O descanso manual
    pelo PWR longo deixa de existir, porque o aparelho já dorme sozinho por inatividade.
  - Depois de `screensaverTimeoutSec` ocioso, redesenha a tela de tarefas e dorme (em vez do
    wallpaper).
- **Depois de uma sessão do assistente** em que alguma ferramenta `todo_*`/`shopping_add`
  respondeu `ok=true`: chama `todo_list` e redesenha.

### Modo de edição pelos botões

```
PWR curto na tela de tarefas → lista com seleção
┌──────────────────────────────┐
│ Editar tarefas          2/5  │
│──────────────────────────────│
│ ☐ Trocar lâmpada da cozinha  │
│█☐ Ligar para o contador █████│  ← selecionada (faixa invertida)
│ ☐ Revisar relatório mensal   │
│──────────────────────────────│
│ PWR próxima · BOOT escolher  │
└──────────────────────────────┘
BOOT → ações da tarefa selecionada
┌──────────────────────────────┐
│ Ligar para o contador        │
│ (em Trabalho)                │
│█ Concluir ███████████████████│
│  Mover para Casa             │
│  Mover para Mestrado         │
│  Voltar                      │
└──────────────────────────────┘
```

- **Quais tarefas:** só as **abertas**, na ordem da tela, com rolagem quando passar de uma
  página. "Mover para" lista as duas seções diferentes da atual.
- **Botões:** PWR curto avança, BOOT curto confirma e PWR longo volta (da lista de ações para a
  lista, e da lista para a tela de tarefas). A inatividade também volta à tela de tarefas e
  depois leva ao sono.
- **Ao confirmar Concluir ou Mover:**
  - a tela mostra "Salvando…";
  - o firmware conecta **só no Wi-Fi** e chama `todo_done`/`todo_move` **diretamente** no
    gateway, sem passar pela IA, como o "Enviar ao Obsidian" fazia;
  - usa o texto exato da tarefa;
  - em sucesso, chama `todo_list` e redesenha;
  - em falha (sem Wi-Fi, `FILE_CONFLICTED`, `notFound`), mostra a mensagem por ~3 s e volta à
    lista, sem alterar o cache.

### Assistente

- **Modelo e áudio:** não há transcrição separada. O aparelho envia PCM 16 kHz mono pelo
  WebSocket do Gemini Live, que entende a fala, chama as ferramentas do gateway e responde em
  áudio 24 kHz. A transcrição em texto (`inputAudioTranscription`/`outputAudioTranscription`)
  vem junto, só para log e tela.
  - **Padrão: `gemini-4-live`** (lançado em 2026-12-02, estável, com camada gratuita e chamada de
    função). Usar o modo rápido: sem `thinking_level`, o que mantém o ciclo `turnComplete` e
    aceita `behavior: "BLOCKING"`. Com `thinking_level`, o ciclo muda e as funções viram
    `NON_BLOCKING`; isso fica fora.
  - **Reserva: `gemini-3.8-live`**, que continua sem data de desligamento.
  - **Sai `gemini-3.1-flash-live-preview`:** é preview e a própria página de descontinuação
    indica `gemini-4-live` como substituto.
  - Mudam juntos: a allowlist (`live_protocol.cpp:65`), a anotação `BLOCKING`
    (`live_protocol.cpp:119`, que passa a valer para os dois), a lista de candidatos
    (`app.cpp:691`, nesta ordem), `settings.cpp:334` e o texto do portal (`wifi_mgr.cpp:326-328`).
  - **Privacidade:** na camada gratuita o Google pode usar o conteúdo para melhorar produtos.
    O portal já exige confirmar isso (`geminiFreeConfirmed`); o texto da confirmação diz isso
    em claro.
  - Fonte: https://ai.google.dev/gemini-api/docs/deprecations e
    https://ai.google.dev/gemini-api/docs/models/gemini-4-live (consultadas em 2026-12-04).
- **Contexto da sessão:** a instrução de sistema ganha a lista atual (do cache, só as abertas,
  com a seção, até ~4 KiB) e as regras:
  - tarefa e compra só pelas ferramentas `todo_*`/`shopping_add` (incluindo `todo_move`);
  - no `todo_done`, passar o texto **exatamente como está na lista**;
  - **não fazer pergunta de volta**, porque cada sessão tem um turno só
    (`assistant_job.cpp:783-786`) e não há retomada. O modelo **infere a seção** pelo conteúdo e
    diz na resposta onde colocou ("coloquei em Trabalho");
  - **correção por voz:** o firmware guarda a **última tarefa adicionada** (texto e seção,
    extraídos da resposta `ok=true` do `todo_add` que passa pelo `AssistantJob`) em memória
    RTC/LittleFS. A instrução da sessão seguinte inclui "Última tarefa adicionada: «X» em Y",
    para que "muda pra Casa" vire `todo_move(X, "Casa")`. A correção pelo nome também funciona
    ("muda «ligar pro contador» pra Casa");
  - em `notFound`/`ambiguous`, dizer quais itens não casaram e pedir que o usuário repita com
    mais detalhe num novo comando;
  - confirmar só com `ok=true`.
- **Sem a lista em cache** (primeiro uso): o modelo chama `todo_list` antes de concluir
  qualquer tarefa.

## Verificação

- **Gateway:** `npm run lint`, `npm test` e `npm run build` em `gateway/`.
- **Firmware:** os testes host existentes que sobrarem, mais os testes novos de layout (a
  renderização num `Canvas` host com lista vazia, 7, 8+, texto longo, acentos e
  offline), de política de wake (janela, `fetchMinutes`, contagem de parciais) e de cache.
  Também `python test/host/assistant_check.py` e `pio run -e battery`.
- **Física, pelo usuário:**
  - adicionar e concluir por voz no Wi-Fi;
  - ver a tela mudar e a tarefa riscada no Obsidian em até ~5 min;
  - riscar no PC e ver no aparelho após a próxima busca;
  - passar uma noite e conferir o arquivamento às 03:00;
  - deixar dias na bateria e anotar o percentual. Isso é informativo: a autonomia **não** é
    prometida (`VALIDACAO_ENERGIA_WAKE.md`).
- **Passos manuais do usuário:**
  - **Estado do gateway desconhecido.** Não há commit do gateway no histórico do vault, e o
    usuário não sabe se existe implantação. O plano começa com o usuário conferindo em
    script.google.com:
    - se existir projeto, publicar a nova versão;
    - se não existir, fazer a configuração inicial guiada: token do GitHub restrito ao
      repositório do vault, propriedades do script, autorização, implantação como App da Web,
      e URL e token no portal do aparelho.
  - Nos dois casos, executar `installTriggers()` uma vez.

## Decisões tomadas por mim (conferir)

1. **Sem pergunta de volta do assistente.** A seção é inferida e anunciada na resposta, e a
   correção é feita **no próprio aparelho**, por voz (`todo_move` com a última tarefa no
   contexto) ou pelo modo de edição. Este ponto foi revisto e aprovado pelo usuário.
2. **`[x]` marcada no PC sem data** aparece riscada como "feita hoje" e é arquivada às 03:00
   com a data de ontem. Assim, riscar no PC tem o mesmo efeito na tela que riscar pela voz.
3. **Tarefa reaberta no PC** (`[ ]` com `✅` sobrando) volta a ser aberta, e a manutenção limpa
   o sufixo.
4. **Conflito do Obsidian Git** só é detectado, sem tentativa de prevenção: o gateway recusa
   tudo sem escrever, e a tela mostra `conflito`. Evitar o conflito exigiria mexer em
   `.obsidian/`, o que o vault proíbe.
5. **Ferramentas de tarefa com caminhos fixos**, fora do `VAULT_PREFIX`, que continua
   limitando só as `vault_*`. É o menor privilégio possível sem abrir o vault inteiro.
6. **Esboço com textos neutros**, porque o repositório é público.
7. **Modelo de voz `gemini-4-live`**, com reserva `gemini-3.8-live`, e retirada do
   `gemini-3.1-flash-live-preview`. Ele é mais rápido para começar a falar (a página oficial
   fala em mais de 3× menos tempo até o primeiro áudio que o 3.8) e tem o mesmo preço.

## Fica com o construtor

- A divisão de módulos e arquivos novos no firmware, e a lista exata do que é removido.
- As coordenadas exatas da tela, dentro do esboço.
- Como estruturar o caminho enxuto do wake por timer no `main.cpp`.
- Os nomes das propriedades novas do Apps Script e dos campos de `Settings`.
- Se o `build_dir` fixo sai do `platformio.ini`.
