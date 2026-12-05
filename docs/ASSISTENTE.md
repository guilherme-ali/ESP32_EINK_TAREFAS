# Assistente de voz

O assistente funciona só por Wi-Fi, direto do aparelho para o Gemini Live e para o
gateway Google Apps Script. Não usa celular, aplicativo nem ponte Bluetooth.
Protocolo, buffers e limites de tempo estão em
[src/assistant/README.md](../src/assistant/README.md).

## Como usar

1. Na tela de tarefas, **segure BOOT** (cerca de 1 s) e espere **Ouvindo**.
2. Fale e **solte** o botão. Cada fala tem limite de 30 s e cada turno, de 180 s.
3. O aparelho conecta ao Wi-Fi, envia a fala e toca a resposta. **PWR cancela** a
   qualquer momento.
4. Na tela de resultado, segurar BOOT de novo faz outra pergunta; qualquer outro
   botão volta à tela de tarefas.

Cada sessão é um turno só. O assistente **não faz pergunta de volta**: escolhe a
seção pelo conteúdo e diz onde colocou. Ele só afirma que algo foi feito quando o
gateway devolveu `ok=true`. Quando uma ferramenta de tarefa ou de compras
funciona, o painel relê a lista.

## O que ele faz

| Pedido | Ferramenta do gateway |
|---|---|
| Adicionar tarefa em Casa, Trabalho ou Mestrado | `todo_add` |
| Concluir uma ou várias tarefas | `todo_done` |
| Mover tarefa de seção | `todo_move` |
| Adicionar à lista de compras | `shopping_add` |
| Ler a lista | `todo_list` |
| Notas do vault: buscar, ler, criar, acrescentar, substituir | `vault_*` (nunca em `Tarefas.md` ou `Compras.md`) |
| Agenda | `calendar_list`, `calendar_create` |
| Pesquisa na web, se habilitada no gateway | `web_search` |

Exemplos de falas, com textos neutros:

- "Adiciona trocar a lâmpada da cozinha."
- "Concluí revisar o relatório e comprar pão."
- "Muda trocar a lâmpada para Casa."
- "Coloca café na lista de compras."
- "Marca uma reunião amanhã às 14h, por meia hora."

A instrução da sessão inclui as tarefas abertas do cache, para o modelo repetir o
texto exatamente como está na lista, e a **última tarefa adicionada**. Por isso um
"muda para Casa" logo depois de adicionar corrige a seção sem repetir o nome. Se uma
tarefa não casar ou casar com mais de uma, o assistente diz quais itens ficaram de
fora e pede que você repita com mais detalhe num novo comando.

## Configuração

Tudo é feito no portal: **Menu > Wi-Fi > Portal (config)**, ou o portal automático do
primeiro boot (veja o [README](../README.md#primeira-configuração)).

1. **Gateway:** publique-o conforme [gateway/README.md](../gateway/README.md). Informe a
   URL HTTPS terminada em `/exec` e o token (o mesmo `GATEWAY_TOKEN` do serviço,
   32 a 128 caracteres). Com isso a lista de tarefas já funciona.
2. **Chave Gemini:** gere no [Google AI Studio](https://aistudio.google.com/apikey) e
   marque a confirmação de projeto gratuito. Na camada gratuita o Google pode usar o
   conteúdo para melhorar seus produtos. A confirmação é sua; o firmware não consulta
   faturamento nem cota.
3. **Assistente por voz:** habilite e use um destes modelos, sem outros:
   - `gemini-4-live` (padrão);
   - `gemini-3.8-live` (reserva).
4. **Fuso IANA** do assistente, por exemplo `America/Sao_Paulo`. O fuso do gateway
   (`TIME_ZONE`) define o que é "hoje" para as tarefas.
5. Salve. O aparelho reinicia.

Não há descoberta nem troca automática de modelo, e nenhum modelo pago é tentado.
Se um modelo estiver indisponível na sua conta, escolha o outro no portal. Com o
perfil de depuração e o cabo, `python tools/device_console.py assistant-models`
consulta os dois, e `assistant-enable` configura o primeiro disponível.

## Pesquisa na web (opcional)

O gateway oferece `web_search` por Gemini com Google Search, desligada por padrão.
Para habilitar, defina no Apps Script `GEMINI_SEARCH_API_KEY`, `GEMINI_SEARCH_MODEL`
(`gemini-2.5-flash` ou `gemini-2.5-flash-lite`) e `SEARCH_FREE_CONFIRMED=true`, de um
projeto sem faturamento. É uma chave e uma cota distintas da voz. Uma pesquisa sem
fontes é recusada; erro ou cota esgotada nunca vira resposta inventada.

## Limites

- Edições viram commits no GitHub e só chegam ao Obsidian no próximo pull do plugin
  Git do PC. Arquivos ainda não enviados ao GitHub não entram nas consultas.
- A busca no vault é literal, com orçamento e resultado `truncated`; não é um índice
  semântico completo.
- Um lembrete de agenda é um evento com notificação, não uma tarefa do Google Tasks.
- O token do gateway vai só no corpo do POST. A conexão com o Gemini e com o gateway
  não valida certificado (veja as limitações no README).
