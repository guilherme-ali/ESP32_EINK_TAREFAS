# Painel de tarefas — Plano 1: repositório e gateway

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Criar o repositório `ESP32_EINK_TAREFAS` preservando o antigo e dar ao gateway Apps Script as ferramentas `todo_list`, `todo_add`, `todo_done`, `todo_move` e `shopping_add`, mais a manutenção diária, testadas e prontas para publicar.

**Architecture:** O formato de `Tarefas.md`/`Compras.md` é lido e escrito por um módulo puro novo, `gateway/src/todo.js` (global `GatewayTodo`), sem rede. O núcleo `core.js` expõe as ferramentas pelo pipeline existente (autenticação, validação, `mutate()` com ledger, reconciliação e retentativa de `SHA_CONFLICT`) e ganha `maintain()`. O adaptador `apps-script.js` ganha relógio, escopo de caminho na raiz e poda do ledger. `entry.js` ganha `dailyMaintenance()` e `installTriggers()`.

**Tech Stack:** JavaScript sem dependências de execução; Node ≥ 22 (`node:test`) nos testes; Apps Script V8 em produção. Firmware C++ só para a cópia literal do schema.

**Spec:** `docs/superpowers/specs/2026-12-04-painel-tarefas-design.md`, seções "Repositórios" e "Gateway: ferramentas novas".

**Plano seguinte:** `docs/superpowers/plans/2026-12-04-painel-tarefas-2-firmware.md`, que consome o schema e as ferramentas deste.

## Global Constraints

- Repositório público: nada pessoal em código, testes, docs, planos ou mensagens de commit. Sem tarefas reais, caminhos locais do usuário ou nomes de notas pessoais. Testes usam textos neutros ("Trocar lâmpada", "Revisar relatório", "Comprar pão").
- Caminhos fixos na raiz do repositório do vault, **independentes de `VAULT_PREFIX`**: `Tarefas.md`, `Compras.md`, `90_Arquivo/Tarefas concluídas.md`.
- Seções literais e ordem canônica: `Casa`, `Trabalho`, `Mestrado` (títulos `## Casa` etc.).
- Linhas: `- [ ] texto` (aberta) e `- [x] texto ✅ AAAA-MM-DD` (concluída).
- Item: uma linha, não vazio depois de `trim`, até 120 caracteres (code points), prefixo inicial `- [ ] ` removido. De 1 a 10 itens por chamada.
- "Hoje" é a data no `TIME_ZONE` do gateway.
- Conflito do Obsidian Git: linha que começa com `<<<<<<<`, `=======` ou `>>>>>>>` em `Tarefas.md` ou `Compras.md` → `FILE_CONFLICTED`, nada é escrito.
- Mensagens de erro em português, sem ecoar tokens nem respostas de provedores (padrão de `core.js`).
- `gateway/tool-schema.json` e `src/assistant/tool_schema.h` são cópias literais (`test/host/assistant_schema_test.py`).
- No fim de cada tarefa, em `gateway/`: `npm run lint`, `npm test` e `npm run build` verdes.
- Ações externas (criar repositório, tag, push, arquivar, commit no vault) só com OK explícito do usuário no chat.

## Review Focus

1. Tarefa marcada no PC sem data (`- [x] texto`) logo depois da meia-noite: aparece em `doneToday` até a manutenção das 03:00 e é arquivada com a data de **ontem**. Testes: Task 2 (`list`, `archive`) e Task 3 (meia-noite).
2. Edição quase simultânea do aparelho e do Obsidian Git: o `SHA_CONFLICT` relê `Tarefas.md` e reaplica a operação sobre o conteúdo novo, sem apagar a tarefa do PC. Teste: Task 4.
3. `vault_create` com `tarefas.md` (outra caixa): é recusado com `USE_TODO_TOOLS`, porque no Windows colidiria com `Tarefas.md`. Teste: Task 3.
4. Texto falado sem acento ou com outra caixa ("revisar relatorio") casa com a tarefa única "Revisar relatório"; se casar com duas, nada é marcado e o item volta em `ambiguous`. Teste: Task 2.
5. `todo_add` com o mesmo item duas vezes na mesma chamada: entra uma vez só, e a repetição vai para `alreadyOpen`. Teste: Task 2.

---

### Task 1: Repositório novo, contrato e documentos

Notação: `<ANTIGO>` = pasta local do repositório antigo; `<NOVO>` = `C:/dev/ESP32_EINK_TAREFAS` (fora do Google Drive, sem acento); `<VAULT>` = clone local do vault privado.

**Files:**
- Create: `<NOVO>/docs/CONTRATO_TAREFAS.md`
- Create: `<NOVO>/docs/superpowers/specs/2026-12-04-painel-tarefas-design.md` (cópia do design aprovado)
- Create: `<NOVO>/docs/superpowers/plans/2026-12-04-painel-tarefas-1-gateway.md` e `...-2-firmware.md`
- Create: `<NOVO>/CLAUDE.md`
- Fora do repositório: `<VAULT>/90_Arquivo/Reorganização 2026-12/` recebe `2026-12-04-vault-tarefas-design.md` e `2026-12-04-vault-tarefas.md`

**Interfaces:**
- Produces: o clone `<NOVO>` com `origin` = `guilherme-ali/ESP32_EINK_TAREFAS`; todas as tarefas seguintes rodam nele.

- [ ] **Step 1: Pedir ao usuário OK explícito** para taguear e arquivar o antigo, criar o novo público e commitar no vault. Sem OK, parar aqui.

- [ ] **Step 2: Taguear o antigo**

```bash
git -C "<ANTIGO>" fetch origin
git -C "<ANTIGO>" tag -a v1.0-gravador bf0ebc6 -m "Gravador e assistente ESP32 e-ink: última versão antes do painel de tarefas"
git -C "<ANTIGO>" push origin v1.0-gravador
```

Expected: `git -C "<ANTIGO>" ls-remote --tags origin v1.0-gravador` lista a tag.

- [ ] **Step 3: Criar o novo com o histórico completo**

```bash
gh repo create guilherme-ali/ESP32_EINK_TAREFAS --public --description "Painel de tarefas e-ink (ESP32-S3) com voz e Obsidian"
git clone https://github.com/guilherme-ali/ESP32_EINK.git C:/dev/ESP32_EINK_TAREFAS
git -C C:/dev/ESP32_EINK_TAREFAS remote set-url origin https://github.com/guilherme-ali/ESP32_EINK_TAREFAS.git
git -C C:/dev/ESP32_EINK_TAREFAS push -u origin main --follow-tags
```

Expected: `git -C C:/dev/ESP32_EINK_TAREFAS rev-parse --short origin/main` = `bf0ebc6`.

- [ ] **Step 4: Arquivar o antigo**

```bash
gh repo edit guilherme-ali/ESP32_EINK --description "Arquivado: gravador e assistente ESP32 e-ink. Continuação em ESP32_EINK_TAREFAS"
gh repo archive guilherme-ali/ESP32_EINK --yes
```

Expected: `gh repo view guilherme-ali/ESP32_EINK --json isArchived` → `{"isArchived":true}`.

- [ ] **Step 5: Levar os documentos da reorganização para o vault privado**

`git -C "<VAULT>" pull --no-rebase`, copiar os dois arquivos de `<ANTIGO>/docs/superpowers/{specs,plans}/` para `<VAULT>/90_Arquivo/Reorganização 2026-12/`, depois `git add` só deles, commit `arquiva design e plano da reorganização do vault` e `git push`. Não tocar em `.obsidian/`.

Expected: `git -C "<VAULT>" status --short` vazio e `git -C "<VAULT>" rev-parse HEAD` igual a `origin/main`.

- [ ] **Step 6: Escrever `docs/CONTRATO_TAREFAS.md`**

Conteúdo, a partir do spec ("Anti-objetivos", "Regras de leitura comuns", ferramentas e manutenção): propósito (contrato entre o vault e o painel); formato de `Tarefas.md` (frontmatter opcional, as três seções literais, linhas aberta e concluída); regras de leitura (`[x]` sem data = feita hoje; `[ ]` com `✅` = aberta, sufixo ignorado); regra de inserção (fim da seção, antes das linhas em branco que precedem o próximo título); `Compras.md` (`- [ ] item`, `[x]` removidas na manutenção); `90_Arquivo/Tarefas concluídas.md` com títulos `## AAAA-MM` em ordem cronológica; marcadores de conflito. Exemplo neutro:

```markdown
---
tipo: tarefas
tags: [tarefas]
---
# Tarefas

## Casa
- [ ] Trocar lâmpada da cozinha
- [x] Regar as plantas ✅ 2026-12-04

## Trabalho
- [ ] Revisar relatório mensal

## Mestrado
```

- [ ] **Step 7: Copiar o design e os planos e escrever `CLAUDE.md`**

Copiar de `<ANTIGO>/docs/superpowers/` o design do painel e os dois planos do painel (não os do vault). `CLAUDE.md`:

```markdown
- Rode as checagens do gateway a partir de `gateway/` com `npm run lint`, `npm test` e `npm run build`.
- `gateway/dist/Code.gs` é gerado por `npm run build`.
- Verificações dos módulos assistant usam `test/host/assistant_check.py`, que não executa PlatformIO.
- O firmware de uso real é o ambiente `battery`: `pio run -e battery`.
- Repositório público: nada pessoal em código, testes, docs ou commits.
```

- [ ] **Step 8: Checagem de privacidade**

Ler os textos reais das tarefas em `<VAULT>/Tarefas.md` **só em memória** e procurar cada um, mais `C:\Users`, `Meu Drive` e o nome da pasta do vault, nos arquivos criados nos Steps 6–7. Não gravar esses termos em arquivo algum.

Expected: nenhuma ocorrência.

- [ ] **Step 9: Commit e push (com o OK do Step 1)**

```bash
git -C C:/dev/ESP32_EINK_TAREFAS add docs/CONTRATO_TAREFAS.md docs/superpowers CLAUDE.md
git -C C:/dev/ESP32_EINK_TAREFAS commit -m "docs: contrato de tarefas, design e planos do painel"
git -C C:/dev/ESP32_EINK_TAREFAS push
```

---

### Task 2: Módulo puro do formato de tarefas

**Files:**
- Create: `gateway/src/todo.js`
- Create: `gateway/test/todo.test.cjs`
- Modify: `gateway/scripts/build.cjs:9` (ordem do bundle: `['todo.js', 'core.js', 'web-search.js', 'apps-script.js', 'entry.js']`)

**Interfaces:**
- Produces (UMD igual a `core.js`: `var GatewayTodo = (function () {...})()` + `module.exports`):
  - `SECTIONS = ['Casa', 'Trabalho', 'Mestrado']`
  - `PATHS = { tasks: 'Tarefas.md', shopping: 'Compras.md', archive: '90_Arquivo/Tarefas concluídas.md' }`
  - `class TodoError extends Error { code }` com códigos `SECTION_NOT_FOUND` e `HEADING_NOT_UNIQUE`
  - `conflicted(content: string): boolean`
  - `normalize(text: string): string`: NFD, remove U+0300–U+036F, minúsculas, espaços colapsados, `trim`
  - `cleanItem(raw: string): string | null`: remove `- [ ] ` inicial e faz `trim`; `null` se vazio, com `\r`/`\n` ou com mais de 120 code points
  - `list(content, today) → { date, sections: [{ name, open: string[], doneToday: string[] }], openCount, doneTodayCount }`
  - `add(content, section, items) → { content, added: string[], alreadyOpen: string[] }`
  - `done(content, items, today) → { content, done: string[], notFound: string[], ambiguous: string[] }`
  - `move(content, item, section) → { content, moved: { item, from, to } | null, notFound: string[], ambiguous: string[], alreadyThere: string[] }`
  - `shop(content, items) → { content, added: string[], alreadyOpen: string[] }`
  - `archive(tasks, archiveContent, today) → { tasks, archive, archived: number, reopenedCleaned: number }`
  - `clearBought(content) → { content, removed: number }`

Regras de leitura que os testes não determinam sozinhos:
- Quebra de linha: se o conteúdo tem `\r\n`, a saída usa `\r\n`; preserva a presença ou ausência da quebra final.
- Frontmatter: se a 1ª linha é `---`, ignora até o próximo `---`/`...`.
- Título = `/^#{1,6}\s+(.+?)\s*$/`. Seção = H2 com título em `SECTIONS`. Qualquer título encerra a seção corrente.
- Tarefa = `/^- \[([ xX])\] (.+)$/`. Sufixo = `/\s*✅\s*(\d{4}-\d{2}-\d{2})\s*$/`. Texto exibido = sem sufixo, com `trim`.
- Ponto de inserção numa seção = logo depois da última linha não vazia dela (o próprio título, se a seção estiver vazia).
- Casamento (`done`, `move`), entre abertas: primeiro igualdade exata do texto exibido (vale a primeira ocorrência no arquivo); senão `normalize` igual e **único**; dois ou mais → `ambiguous`. Itens repetidos na mesma chamada são deduplicados por `normalize`.
- Duplicata (`add`, `shop`): `normalize` igual a uma aberta, ou a um item anterior da mesma chamada → `alreadyOpen`.
- Arquivo morto: concluída com `D < hoje` (sem data → `D = ontem`) vai para `## AAAA-MM` de `D`, criado se faltar, antes do primeiro `## AAAA-MM` maior, senão no fim, precedido de linha em branco. Linha idêntica já presente na mesma seção do mês não é repetida, mas sai de `Tarefas.md`. Títulos que não são `AAAA-MM` (por exemplo `## Sem data (antes de 2026-12)`) não entram na ordenação.

Fixture compartilhada dos testes:

```js
const BASE = '# Tarefas\n\n## Casa\n- [ ] Trocar lâmpada\n\n## Trabalho\n\n## Mestrado\n';
```

- [ ] **Step 1: Escrever os testes que falham** (`gateway/test/todo.test.cjs`, com `node:test` e `assert/strict` como `gateway.test.cjs`)

```js
test('list: seções na ordem do arquivo, seção vazia e linhas fora do formato ignoradas', () => {
  const t = '---\ntipo: tarefas\n---\n# Tarefas\n\n## Casa\n- [ ] Trocar lâmpada\n- [x] Regar plantas ✅ 2026-12-04\n' +
    '- [x] Lavar louça ✅ 2026-12-03\nnota solta\n\n## Trabalho\n- [ ] Revisar relatório\n\n## Mestrado\n';
  const r = todo.list(t, '2026-12-04');
  assert.deepEqual(r.sections.map(s => s.name), ['Casa', 'Trabalho', 'Mestrado']);
  assert.deepEqual(r.sections[0], { name: 'Casa', open: ['Trocar lâmpada'], doneToday: ['Regar plantas'] });
  assert.deepEqual(r.sections[2], { name: 'Mestrado', open: [], doneToday: [] });
  assert.equal(r.date, '2026-12-04'); assert.equal(r.openCount, 2); assert.equal(r.doneTodayCount, 1);
});
test('list: [x] sem data é feita hoje e [ ] com ✅ antigo é aberta sem sufixo', () => {
  const r = todo.list('## Casa\n- [x] Varrer\n- [ ] Pintar porta ✅ 2026-11-30\n', '2026-12-04');
  assert.deepEqual(r.sections[0], { name: 'Casa', open: ['Pintar porta'], doneToday: ['Varrer'] });
});
test('list: seção ausente vira lista vazia no fim, em ordem canônica', () => {
  assert.deepEqual(todo.list('## Trabalho\n- [ ] A\n', '2026-12-04').sections.map(s => s.name),
    ['Trabalho', 'Casa', 'Mestrado']);
});
test('conflicted só reconhece marcadores no início da linha', () => {
  for (const s of ['## Casa\n<<<<<<< HEAD\n', '=======\n', 'a\n>>>>>>> outro\n']) assert.equal(todo.conflicted(s), true);
  assert.equal(todo.conflicted('- [ ] a <<<<<<< b\n'), false);
});
test('cleanItem aplica os limites', () => {
  assert.equal(todo.cleanItem('  - [ ] a  '), 'a');
  assert.equal(todo.cleanItem('a\nb'), null); assert.equal(todo.cleanItem('   '), null);
  assert.equal(todo.cleanItem('é'.repeat(120)), 'é'.repeat(120)); assert.equal(todo.cleanItem('é'.repeat(121)), null);
});
test('add: insere antes da linha em branco que precede o próximo título', () => {
  assert.equal(todo.add(BASE, 'Casa', ['Comprar pão']).content,
    '# Tarefas\n\n## Casa\n- [ ] Trocar lâmpada\n- [ ] Comprar pão\n\n## Trabalho\n\n## Mestrado\n');
});
test('add: seção vazia recebe logo após o título; última seção sem linha em branco', () => {
  assert.match(todo.add(BASE, 'Trabalho', ['Revisar relatório']).content, /## Trabalho\n- \[ \] Revisar relatório\n\n## Mestrado/);
  assert.ok(todo.add(BASE, 'Mestrado', ['Ler artigo']).content.endsWith('## Mestrado\n- [ ] Ler artigo\n'));
  assert.equal(todo.add('## Mestrado', 'Mestrado', ['Ler artigo']).content, '## Mestrado\n- [ ] Ler artigo');
});
test('add: CRLF preservado', () => {
  const r = todo.add(BASE.replace(/\n/g, '\r\n'), 'Casa', ['Comprar pão']).content;
  assert.ok(r.includes('- [ ] Comprar pão\r\n')); assert.doesNotMatch(r, /[^\r]\n/);
});
test('add: duplicata aberta em qualquer seção e repetição na mesma chamada vão para alreadyOpen', () => {
  const r = todo.add(BASE, 'Trabalho', ['trocar lampada', 'Ligar contador', 'Ligar contador']);
  assert.deepEqual(r.added, ['Ligar contador']); assert.deepEqual(r.alreadyOpen, ['trocar lampada', 'Ligar contador']);
});
test('add: prefixo removido; seção inexistente ou duplicada falha', () => {
  assert.deepEqual(todo.add(BASE, 'Casa', ['- [ ] Comprar pão']).added, ['Comprar pão']);
  assert.throws(() => todo.add('## Casa\n', 'Trabalho', ['x']), { code: 'SECTION_NOT_FOUND' });
  assert.throws(() => todo.add('## Casa\n## Casa\n', 'Casa', ['x']), { code: 'HEADING_NOT_UNIQUE' });
});
test('done: exato, depois sem acento/caixa/espaços se único; ✅ antigo substituído', () => {
  const s = '## Casa\n- [ ] Revisar relatório\n- [ ] Pintar porta ✅ 2026-11-30\n\n## Trabalho\n- [ ] Revisar  Relatorio anual\n';
  const r = todo.done(s, ['revisar relatorio', 'Pintar porta'], '2026-12-04');
  assert.deepEqual(r.done, ['Revisar relatório', 'Pintar porta']);
  assert.ok(r.content.includes('- [x] Revisar relatório ✅ 2026-12-04\n- [x] Pintar porta ✅ 2026-12-04\n'));
  assert.equal(r.content.match(/✅/g).length, 2);
});
test('done: ambíguo e não encontrado não alteram; exato desempata', () => {
  const s = '## Casa\n- [ ] Ligar para Ana\n\n## Trabalho\n- [ ] ligar para ana\n';
  const r = todo.done(s, ['Ligar Para Ana', 'Comprar leite'], '2026-12-04');
  assert.deepEqual([r.done, r.ambiguous, r.notFound], [[], ['Ligar Para Ana'], ['Comprar leite']]);
  assert.equal(r.content, s);
  assert.deepEqual(todo.done(s, ['Ligar para Ana'], '2026-12-04').done, ['Ligar para Ana']);
});
test('done: tarefa já concluída não casa de novo', () => {
  assert.deepEqual(todo.done('## Casa\n- [x] Varrer ✅ 2026-12-04\n', ['Varrer'], '2026-12-04').notFound, ['Varrer']);
});
test('move: troca de seção sem alterar o texto', () => {
  const r = todo.move(BASE, 'trocar lampada', 'Trabalho');
  assert.deepEqual(r.moved, { item: 'Trocar lâmpada', from: 'Casa', to: 'Trabalho' });
  assert.equal(r.content, '# Tarefas\n\n## Casa\n\n## Trabalho\n- [ ] Trocar lâmpada\n\n## Mestrado\n');
});
test('move: já na seção e não encontrada não alteram', () => {
  const a = todo.move(BASE, 'Trocar lâmpada', 'Casa');
  assert.equal(a.moved, null); assert.deepEqual(a.alreadyThere, ['Trocar lâmpada']); assert.equal(a.content, BASE);
  assert.deepEqual(todo.move(BASE, 'Inexistente', 'Casa').notFound, ['Inexistente']);
});
test('shop: acrescenta após o último item e ignora aberto igual', () => {
  const s = '---\ntipo: compras\n---\n# Compras\n- [ ] Pão\n\n';
  const r = todo.shop(s, ['pao', 'Leite']);
  assert.deepEqual([r.added, r.alreadyOpen], [['Leite'], ['pao']]);
  assert.equal(r.content, '---\ntipo: compras\n---\n# Compras\n- [ ] Pão\n- [ ] Leite\n\n');
});
test('archive: concluídas antes de hoje vão para o mês; sem data usa ontem; reabertas perdem o sufixo', () => {
  const tasks = '## Casa\n- [x] Varrer\n- [x] Regar plantas ✅ 2026-12-04\n- [x] Lavar louça ✅ 2026-11-28\n' +
    '- [ ] Pintar porta ✅ 2026-11-30\n\n## Trabalho\n';
  const arch = '# Tarefas concluídas\n\n## Sem data (antes de 2026-12)\n- [x] Antiga\n';
  const r = todo.archive(tasks, arch, '2026-12-04');
  assert.equal(r.tasks, '## Casa\n- [x] Regar plantas ✅ 2026-12-04\n- [ ] Pintar porta\n\n## Trabalho\n');
  assert.equal(r.archive, arch + '\n## 2026-11\n- [x] Lavar louça ✅ 2026-11-28\n\n## 2026-12\n- [x] Varrer ✅ 2026-12-03\n');
  assert.deepEqual([r.archived, r.reopenedCleaned], [2, 1]);
});
test('archive: reexecução após falha no meio não duplica no arquivo morto', () => {
  const arch = '# Tarefas concluídas\n\n## 2026-11\n- [x] Lavar louça ✅ 2026-11-28\n';
  const r = todo.archive('## Casa\n- [x] Lavar louça ✅ 2026-11-28\n', arch, '2026-12-04');
  assert.equal(r.archive, arch); assert.equal(r.tasks, '## Casa\n');
});
test('clearBought remove só [x]/[X]', () => {
  assert.deepEqual(todo.clearBought('# Compras\n- [x] Pão\n- [ ] Leite\n- [X] Café\n'),
    { content: '# Compras\n- [ ] Leite\n', removed: 2 });
});
```

- [ ] **Step 2: Rodar e ver falhar**

Run: `node --test test/todo.test.cjs` (em `gateway/`)
Expected: FAIL com `Cannot find module '../src/todo.js'`.

- [ ] **Step 3: Implementar `gateway/src/todo.js`** com as interfaces e regras acima, e ajustar a ordem do bundle em `scripts/build.cjs:9`.

- [ ] **Step 4: Rodar e ver passar**

Run: `node --test test/todo.test.cjs && npm run lint && npm test && npm run build`
Expected: todos os testes PASS; build gera `dist/Code.gs` contendo `var GatewayTodo`.

- [ ] **Step 5: Commit**

```bash
git add gateway/src/todo.js gateway/test/todo.test.cjs gateway/scripts/build.cjs
git commit -m "feat(gateway): leitor e escritor do formato de tarefas"
```

---

### Task 3: Schema, validação e `todo_list`

**Files:**
- Modify: `gateway/tool-schema.json` (5 declarações depois de `calendar_create`; `web_search` continua a última)
- Modify: `src/assistant/tool_schema.h` (cópia literal dentro de `R"schema(...)schema"`)
- Modify: `test/host/assistant_schema_test.py:12` (mensagem: "treze declarações")
- Modify: `src/assistant/live_protocol.cpp:186-189` (`knownTool` aceita as 5 ferramentas novas; sem isso o firmware responde `UNKNOWN_TOOL` e `gatewayRequest` devolve vazio)
- Modify: `src/assistant/assistant_job.cpp:211` (`functionCall` **sem** `args` vale como `{}`; hoje vira `INVALID_ARGS`, e o `todo_list` não tem argumentos)
- Modify: `test/host/assistant_protocol_tests.cpp:144` (13 declarações) e `test/host/assistant_runtime_tests.cpp` (`toolsAndCancellation`)
- Modify: `src/assistant/README.md:153` (contagem de declarações, hoje desatualizada)
- Modify: `gateway/src/core.js` (`validate`, `execute`, deps `todo` e `clock`)
- Modify: `gateway/src/apps-script.js` (parâmetro `todoModule`, relógio, escopo de caminho)
- Modify: `gateway/src/entry.js:11-12` (passar `GatewayTodo`)
- Modify: `gateway/test/fixture.cjs` (módulo todo, `Utilities.formatDate`, `env.now`, `setNow`, `deleteProperty`)
- Modify: `gateway/test/gateway.test.cjs:360-364` (13 declarações, `web_search` por último)
- Create: `gateway/test/todo-tools.test.cjs`

**Interfaces:**
- Consumes: `GatewayTodo` (Task 2).
- Produces:
  - `GatewayAppsScript.create(env, core, schema, searchModule, todoModule)`
  - deps do núcleo ganham `todo` e `clock: { now(): number, today(): string }`; no adaptador, `now = env.now ? env.now() : Date.now()` e `today = Utilities.formatDate(new Date(now()), TIME_ZONE, 'yyyy-MM-dd')`
  - `github.read(path, remaining, scope)` e `github.write(path, content, sha, message, scope)`: `scope === undefined` usa `VAULT_PREFIX`; `''` é a raiz do repositório
  - códigos novos: `FILE_CONFLICTED`, `USE_TODO_TOOLS`, `SECTION_NOT_FOUND`, `HEADING_NOT_UNIQUE` (este já existe)
  - fixture: `f.setNow(iso)` (padrão `2026-12-04T15:00:00Z`), `f.app()` devolve `apps.create(env, core, schema, webSearch, todo)`

Declarações (texto exato; `todo_list` **sem** `parameters`, porque o Gemini recusa OBJECT com `properties` vazio):

```json
{ "name": "todo_list",
  "description": "Lê as tarefas do dia em Tarefas.md: abertas e concluídas hoje, por seção (Casa, Trabalho, Mestrado). Use antes de concluir ou mover se a lista não estiver no contexto." },
{ "name": "todo_add",
  "description": "Adiciona tarefas abertas ao fim de uma seção de Tarefas.md. Escolha a seção pelo conteúdo e diga onde colocou. Não duplica tarefas abertas (alreadyOpen).",
  "parameters": { "type": "object", "properties": {
    "section": { "type": "string", "enum": ["Casa", "Trabalho", "Mestrado"], "description": "Seção de destino." },
    "items": { "type": "array", "items": { "type": "string" }, "description": "1 a 10 tarefas, uma linha cada, até 120 caracteres, sem '- [ ]'." } },
    "required": ["section", "items"] } },
{ "name": "todo_done",
  "description": "Marca tarefas abertas como concluídas hoje. Passe o texto exatamente como está na lista. Informe ao usuário os itens em notFound e ambiguous.",
  "parameters": { "type": "object", "properties": {
    "items": { "type": "array", "items": { "type": "string" }, "description": "1 a 10 textos de tarefas abertas." } },
    "required": ["items"] } },
{ "name": "todo_move",
  "description": "Move uma tarefa aberta para outra seção sem alterar o texto. Use para corrigir a seção, inclusive da última tarefa adicionada.",
  "parameters": { "type": "object", "properties": {
    "item": { "type": "string", "description": "Texto da tarefa aberta." },
    "section": { "type": "string", "enum": ["Casa", "Trabalho", "Mestrado"], "description": "Seção de destino." } },
    "required": ["item", "section"] } },
{ "name": "shopping_add",
  "description": "Adiciona itens à lista de compras (Compras.md). Não duplica itens abertos (alreadyOpen).",
  "parameters": { "type": "object", "properties": {
    "items": { "type": "array", "items": { "type": "string" }, "description": "1 a 10 itens, uma linha cada, até 120 caracteres." } },
    "required": ["items"] } }
```

Regras de validação (antes de qualquer rede):
- `parameters` ausente equivale a `{ properties: {}, required: [] }`.
- `type: 'array'`: array com 1 a 10 elementos e `todo.cleanItem(x) !== null` para cada um; senão `INVALID_ARGS`.
- `section` fora de `todo.SECTIONS` → `INVALID_ARGS`. `item` do `todo_move` passa por `cleanItem`.
- `vault_create`/`vault_append`/`vault_replace` com `path.toLowerCase()` em `['tarefas.md', 'compras.md']` → `USE_TODO_TOOLS`.
- `todo_list`: `github.read(todo.PATHS.tasks, undefined, '')`; `null` → `NOT_FOUND`; `conflicted` → `FILE_CONFLICTED`; senão `todo.list(content, clock.today())`.

- [ ] **Step 1: Escrever os testes que falham** (`gateway/test/todo-tools.test.cjs`, mesmos helpers `ok`/`code`/`puts` de `gateway.test.cjs`)

```js
test('todo_list lê Tarefas.md na raiz mesmo com VAULT_PREFIX', () => {
  const f = fixture({ 'Tarefas.md': BASE }, { VAULT_PREFIX: 'Notas' });
  assert.deepEqual(ok(f.post('todo_list', {})).sections[0].open, ['Trocar lâmpada']);
});
test('todo_list usa a data do TIME_ZONE perto da meia-noite', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n- [x] Regar ✅ 2026-12-04\n' });
  f.setNow('2026-12-05T02:30:00Z');
  const r = ok(f.post('todo_list', {}));
  assert.equal(r.date, '2026-12-04'); assert.deepEqual(r.sections[0].doneToday, ['Regar']);
});
test('todo_list: ausente é NOT_FOUND e conflito é FILE_CONFLICTED', () => {
  code(fixture({}).post('todo_list', {}), 'NOT_FOUND');
  code(fixture({ 'Tarefas.md': '## Casa\n<<<<<<< HEAD\n' }).post('todo_list', {}), 'FILE_CONFLICTED');
});
test('validação de itens e seção falha antes da rede', () => {
  const f = fixture({ 'Tarefas.md': BASE });
  for (const args of [{ section: 'Lazer', items: ['a'] }, { section: 'Casa', items: [] },
    { section: 'Casa', items: Array(11).fill('a') }, { section: 'Casa', items: ['a\nb'] },
    { section: 'Casa', items: ['x'.repeat(121)] }, { section: 'Casa', items: [' '] }, { section: 'Casa', items: [1] }]) {
    code(f.post('todo_add', args), 'INVALID_ARGS');
  }
  assert.equal(f.calls.length, 0);
});
test('vault_* recusa Tarefas.md e Compras.md em qualquer caixa; vault_read continua', () => {
  const f = fixture({ 'Tarefas.md': BASE });
  code(f.post('vault_create', { path: 'tarefas.md', content: 'x' }), 'USE_TODO_TOOLS');
  code(f.post('vault_append', { path: 'Tarefas.md', text: 'x' }), 'USE_TODO_TOOLS');
  code(f.post('vault_replace', { path: 'COMPRAS.md', oldText: 'a', newText: 'b' }), 'USE_TODO_TOOLS');
  assert.equal(f.calls.length, 0);
  assert.equal(ok(f.post('vault_read', { path: 'Tarefas.md' })).content, BASE);
});
```

No firmware, em `assistant_protocol_tests.cpp` (`jsonTests`):

```cpp
for (const char *t : {"todo_list", "todo_add", "todo_done", "todo_move", "shopping_add"})
  CHECK(!gatewayRequest(token, id, t, "{}").empty());
CHECK(cJSON_GetArraySize(field(schema.get(), "functionDeclarations")) == 13);
```

E em `assistant_runtime_tests.cpp` (`toolsAndCancellation`), um caso novo no mesmo molde dos existentes: o `toolCall` `{"id":"sem-args","name":"todo_list"}` (sem `args`) chega ao gateway falso com `"tool":"todo_list","args":{}` e não produz `INVALID_ARGS`.

E em `gateway.test.cjs:360-364`, o teste passa a se chamar `web_search é a última de 13 declarações e permanece desabilitada sem configuração`, com `length === 13`, `[12].name === 'web_search'` e `assert.equal(schema.functionDeclarations.find(d => d.name === 'todo_list').parameters, undefined)`.

- [ ] **Step 2: Rodar e ver falhar**

Run: `node --test test/todo-tools.test.cjs test/gateway.test.cjs`
Expected: FAIL (`UNKNOWN_TOOL` em `todo_list`; contagem 8 ≠ 13).

- [ ] **Step 3: Implementar** schema, `tool_schema.h`, validação, `todo_list`, adaptador e fixture conforme as Interfaces.

- [ ] **Step 4: Rodar e ver passar**

Run: `npm run lint && npm test && npm run build` (em `gateway/`) e `python test/host/assistant_check.py` (na raiz; na primeira vez no clone novo, rode antes `python tools/check_project.py`, que baixa o cJSON para `test/host/.build/v1.7.17`; o `assistant_check.py` não baixa)
Expected: tudo PASS; o teste de schema imprime "Assistant schema: treze declarações idênticas ao gateway OK".

- [ ] **Step 5: Commit**

```bash
git add gateway src/assistant test/host/assistant_schema_test.py test/host/assistant_protocol_tests.cpp test/host/assistant_runtime_tests.cpp
git commit -m "feat(gateway): schema das ferramentas de tarefa e todo_list"
```

---

### Task 4: Mutações `todo_add`, `todo_done`, `todo_move` e `shopping_add`

**Files:**
- Modify: `gateway/src/core.js` (`target`, `mutate`, `githubMutation`, `execute`)
- Test: `gateway/test/todo-tools.test.cjs`

**Interfaces:**
- Consumes: Task 2 (`add`/`done`/`move`/`shop`/`conflicted`/`PATHS`) e Task 3 (escopo `''`, `clock`).
- Produces (campo `result` da resposta):
  - `todo_add`: `{ added, alreadyOpen, commit: string | null, reconciled: false }`
  - `todo_done`: `{ done, notFound, ambiguous, commit, reconciled }`
  - `todo_move`: `{ moved, notFound, ambiguous, alreadyThere, commit, reconciled }`
  - `shopping_add`: `{ added, alreadyOpen, commit, reconciled }`
  - retentativa reconciliada pelo trailer (resposta perdida): `{ commit, reconciled: true }`
  - entradas novas do ledger guardam `at: clock.now()` e o preservam em todo `save`

Abordagem: `githubMutation` passa a receber uma operação `{ path, scope, apply(content | null) → { content, result } }`. Para `vault_*`: `path = args.path`, `scope = undefined` e `apply` usa `patch()`, com o resultado `{ path, commit, reconciled }` de hoje inalterado. Para as de tarefa: caminho fixo, `scope = ''`, e `apply` falha com `NOT_FOUND` se o arquivo for `null` e com `FILE_CONFLICTED` se houver marcadores, antes de chamar o módulo. Se o conteúdo não muda, devolve `commit: null` **sem** `PUT`. O destino do ledger das ferramentas de tarefa é `{ owner, repo, branch, scope: 'todo' }`. A mensagem de commit é `'Gateway: ' + tool + trailer`, como hoje.

- [ ] **Step 1: Escrever os testes que falham**

```js
test('todo_add grava um commit e devolve added/alreadyOpen', () => {
  const f = fixture({ 'Tarefas.md': BASE });
  const r = ok(f.post('todo_add', { section: 'Casa', items: ['Comprar pão', 'trocar lampada'] }));
  assert.deepEqual([r.added, r.alreadyOpen, r.reconciled], [['Comprar pão'], ['trocar lampada'], false]);
  assert.equal(puts(f).length, 1); assert.match(f.commits[0].commit.message, /^Gateway: todo_add/);
  assert.ok(f.files.get('Tarefas.md').content.includes('- [ ] Trocar lâmpada\n- [ ] Comprar pão\n'));
});
test('todo_add sem nada novo não grava', () => {
  const f = fixture({ 'Tarefas.md': BASE });
  assert.equal(ok(f.post('todo_add', { section: 'Casa', items: ['Trocar lâmpada'] })).commit, null);
  assert.equal(puts(f).length, 0);
});
test('mesmo id: replay devolve o resultado gravado e falha do ledger reconcilia sem novo PUT', () => {
  const f = fixture({ 'Tarefas.md': BASE }); const a = { section: 'Casa', items: ['Comprar pão'] };
  const first = ok(f.post('todo_add', a)); assert.deepEqual(ok(f.post('todo_add', a)), first);
  const g = fixture({ 'Tarefas.md': BASE }); g.faults.ledgerDone = true;
  code(g.post('todo_add', a), 'INTERNAL_ERROR');
  assert.equal(ok(g.post('todo_add', a)).reconciled, true);
  assert.equal(puts(g).length, 1); assert.equal(g.files.get('Tarefas.md').content.match(/Comprar pão/g).length, 1);
});
test('SHA_CONFLICT relê e reaplica sem apagar a tarefa do PC', () => {
  const f = fixture({ 'Tarefas.md': BASE });
  f.faults.beforePut = () => {
    f.faults.beforePut = null;
    f.setFile('Tarefas.md', BASE.replace('## Trabalho\n', '## Trabalho\n- [ ] Tarefa do PC\n')); f.commit();
  };
  ok(f.post('todo_add', { section: 'Casa', items: ['Comprar pão'] }));
  const c = f.files.get('Tarefas.md').content;
  assert.ok(c.includes('- [ ] Tarefa do PC') && c.includes('- [ ] Comprar pão')); assert.equal(puts(f).length, 2);
});
test('todo_done marca, informa notFound/ambiguous e grava um commit só', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n- [ ] Revisar relatório\n- [ ] Varrer\n' });
  const r = ok(f.post('todo_done', { items: ['revisar relatorio', 'Varrer', 'Nada'] }));
  assert.deepEqual([r.done, r.notFound, r.ambiguous], [['Revisar relatório', 'Varrer'], ['Nada'], []]);
  assert.equal(puts(f).length, 1);
  assert.ok(f.files.get('Tarefas.md').content.includes('- [x] Varrer ✅ 2026-12-04'));
});
test('todo_move muda de seção em um commit; alreadyThere não grava', () => {
  const f = fixture({ 'Tarefas.md': BASE });
  assert.deepEqual(ok(f.post('todo_move', { item: 'Trocar lâmpada', section: 'Trabalho' })).moved,
    { item: 'Trocar lâmpada', from: 'Casa', to: 'Trabalho' });
  const r = ok(f.post('todo_move', { item: 'Trocar lâmpada', section: 'Trabalho' }, 'pedido-2'));
  assert.deepEqual([r.alreadyThere, r.commit], [['Trocar lâmpada'], null]); assert.equal(puts(f).length, 1);
});
test('shopping_add escreve em Compras.md', () => {
  const f = fixture({ 'Compras.md': '# Compras\n' });
  assert.deepEqual(ok(f.post('shopping_add', { items: ['Leite'] })).added, ['Leite']);
  assert.equal(f.files.get('Compras.md').content, '# Compras\n- [ ] Leite\n');
});
test('mutações recusam arquivo em conflito sem escrever', () => {
  const x = '## Casa\n- [ ] A\n=======\n';
  const f = fixture({ 'Tarefas.md': x, 'Compras.md': x });
  code(f.post('todo_add', { section: 'Casa', items: ['B'] }), 'FILE_CONFLICTED');
  code(f.post('todo_done', { items: ['A'] }, 'p2'), 'FILE_CONFLICTED');
  code(f.post('todo_move', { item: 'A', section: 'Trabalho' }, 'p3'), 'FILE_CONFLICTED');
  code(f.post('shopping_add', { items: ['B'] }, 'p4'), 'FILE_CONFLICTED');
  assert.equal(puts(f).length, 0);
});
test('entrada nova do ledger guarda carimbo at', () => {
  const f = fixture({ 'Tarefas.md': BASE }); f.setNow('2026-12-04T15:00:00Z');
  ok(f.post('todo_add', { section: 'Casa', items: ['Comprar pão'] }));
  const [, raw] = [...f.properties].find(([k]) => k.startsWith('gw-ledger:'));
  assert.equal(JSON.parse(raw).at, Date.parse('2026-12-04T15:00:00Z'));
});
```

- [ ] **Step 2: Rodar e ver falhar**

Run: `node --test test/todo-tools.test.cjs`
Expected: FAIL nos testes novos (`UNKNOWN_TOOL`/resultado diferente); os da Task 3 continuam PASS.

- [ ] **Step 3: Implementar** as mutações conforme a abordagem acima.

- [ ] **Step 4: Rodar e ver passar**

Run: `npm run lint && npm test && npm run build`
Expected: tudo PASS, incluindo os testes antigos de `vault_*` e do Calendar.

- [ ] **Step 5: Commit**

```bash
git add gateway/src/core.js gateway/test/todo-tools.test.cjs
git commit -m "feat(gateway): mutações de tarefas e compras com ledger"
```

---

### Task 5: Manutenção diária, poda do ledger e gatilho

**Files:**
- Modify: `gateway/src/core.js` (`maintain`; `create()` devolve `{ handle, maintain }`)
- Modify: `gateway/src/apps-script.js` (`ledger.entries()`, `ledger.remove(key)`)
- Modify: `gateway/src/entry.js` (`dailyMaintenance()`, `installTriggers()`)
- Modify: `gateway/appsscript.json` (escopo `https://www.googleapis.com/auth/script.scriptapp`, exigido por `ScriptApp.newTrigger`/`getProjectTriggers`)
- Test: `gateway/test/todo-tools.test.cjs`, `gateway/test/gateway.test.cjs:366-385`

**Interfaces:**
- Consumes: Task 2 (`archive`, `clearBought`, `conflicted`), Task 3 (escopo `''`, `clock`) e Task 4 (`at` no ledger).
- Produces:
  - `maintain() → { archived, reopenedCleaned, shoppingRemoved, ledgerPruned }`; lança `GatewayError('FILE_CONFLICTED')` sem escrever
  - `ledger.entries(): Array<{ key, state }>` (chave sem o prefixo `gw-ledger:`; `state = null` se ilegível); `ledger.remove(key)`
  - `entry.js`: `dailyMaintenance()` faz `console.log(JSON.stringify(resultado))`; `installTriggers()` cria, se não existir, um gatilho `ScriptApp.newTrigger('dailyMaintenance').timeBased().atHour(3).everyDays(1).inTimezone(TIME_ZONE).create()` e devolve quantos gatilhos desse handler existem

Regras:
- Tudo dentro de `lock.run`. Primeiro lê `Tarefas.md` e `Compras.md` e verifica conflito nos dois antes de qualquer escrita.
- Até 3 tentativas para a dupla de arquivos: ler `Tarefas.md` e o arquivo morto (ausente → `'# Tarefas concluídas\n'`), `todo.archive(...)`, gravar **primeiro o arquivo morto** (se mudou) e **depois** `Tarefas.md` (se mudou). Em `SHA_CONFLICT`, recomeça a tentativa.
- `Compras.md`: `clearBought` e grava se mudou, com até 3 tentativas. Arquivo ausente é ignorado.
- Mensagem de commit: `Gateway: manutenção diária`. Sem ledger.
- Ledger: `done` sem `at` ganha `at = now`; `done` com `now - at > 14 × 86 400 000` é removido; `pending` e ilegíveis ficam.

- [ ] **Step 1: Escrever os testes que falham**

```js
test('manutenção arquiva, limpa compras e é idempotente', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n- [x] Varrer\n- [x] Regar ✅ 2026-12-05\n- [ ] Pintar ✅ 2026-11-30\n',
    'Compras.md': '# Compras\n- [x] Pão\n- [ ] Leite\n' });
  f.setNow('2026-12-05T06:00:00Z'); // 03:00 em America/Sao_Paulo
  assert.deepEqual(f.app().maintain(), { archived: 1, reopenedCleaned: 1, shoppingRemoved: 1, ledgerPruned: 0 });
  assert.equal(f.files.get('Tarefas.md').content, '## Casa\n- [x] Regar ✅ 2026-12-05\n- [ ] Pintar\n');
  assert.ok(f.files.get('90_Arquivo/Tarefas concluídas.md').content.includes('## 2026-12\n- [x] Varrer ✅ 2026-12-04\n'));
  assert.equal(f.files.get('Compras.md').content, '# Compras\n- [ ] Leite\n');
  const before = puts(f).length;
  assert.deepEqual(f.app().maintain(), { archived: 0, reopenedCleaned: 0, shoppingRemoved: 0, ledgerPruned: 0 });
  assert.equal(puts(f).length, before);
});
test('manutenção recusa conflito em qualquer dos dois arquivos sem escrever', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n- [x] Varrer\n', 'Compras.md': '>>>>>>> outro\n' });
  assert.throws(() => f.app().maintain(), { code: 'FILE_CONFLICTED' }); assert.equal(puts(f).length, 0);
});
test('poda do ledger: done antigo sai, pending fica, sem carimbo ganha carimbo', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n' }); const h = 'a'.repeat(64);
  const day = 86400000, now = Date.parse('2026-12-05T06:00:00Z'); f.setNow('2026-12-05T06:00:00Z');
  f.properties.set('gw-ledger:velho', JSON.stringify({ hash: h, target: h, status: 'done', result: {}, at: now - 15 * day }));
  f.properties.set('gw-ledger:novo', JSON.stringify({ hash: h, target: h, status: 'done', result: {}, at: now - day }));
  f.properties.set('gw-ledger:semdata', JSON.stringify({ hash: h, target: h, status: 'done', result: {} }));
  f.properties.set('gw-ledger:pendente', JSON.stringify({ hash: h, target: h, status: 'pending', at: now - 30 * day }));
  assert.equal(f.app().maintain().ledgerPruned, 1);
  assert.equal(f.properties.has('gw-ledger:velho'), false);
  assert.equal(JSON.parse(f.properties.get('gw-ledger:semdata')).at, now);
  assert.ok(f.properties.has('gw-ledger:novo') && f.properties.has('gw-ledger:pendente'));
});
```

Em `gateway.test.cjs`:
- O teste do manifesto passa a esperar `['calendar.events', 'script.external_request', 'script.scriptapp', 'script.storage']`.
- Teste novo `installTriggers instala um gatilho diário às 03:00 e não duplica`: roda o bundle num `vm` com um `ScriptApp` falso que grava a cadeia de chamadas e devolve os gatilhos criados em `getProjectTriggers()`. Chamar `installTriggers()` duas vezes deve dar `create` chamado uma vez, com `atHour(3)`, `everyDays(1)` e `inTimezone('America/Sao_Paulo')`, e as duas chamadas devem retornar `1`.

- [ ] **Step 2: Rodar e ver falhar**

Run: `node --test test/todo-tools.test.cjs test/gateway.test.cjs`
Expected: FAIL (`maintain is not a function`; escopo ausente; `installTriggers` indefinido).

- [ ] **Step 3: Implementar** conforme as Interfaces e as regras.

- [ ] **Step 4: Rodar e ver passar**

Run: `npm run lint && npm test && npm run build`
Expected: tudo PASS; `dist/Code.gs` contém `function dailyMaintenance` e `function installTriggers`.

- [ ] **Step 5: Commit**

```bash
git add gateway
git commit -m "feat(gateway): manutenção diária, poda do ledger e gatilho"
```

---

### Task 6: Documentação, teste de fumaça e implantação

**Files:**
- Modify: `gateway/README.md`: ferramentas novas e caminhos fixos; `FILE_CONFLICTED` e `USE_TODO_TOOLS`; manutenção e `installTriggers`; escopo `script.scriptapp`. A frase "sem expiração" (linha ~279) passa a descrever a poda de `done` com mais de 14 dias.
- Create: `gateway/scripts/smoke.cjs`; Modify: `gateway/package.json` (script `"smoke": "node scripts/smoke.cjs"`)
- Test: `gateway/test/smoke.test.cjs`

**Interfaces:**
- Produces: `smoke.cjs` exporta `async run({ url, token, fetch, log }) → number` (código de saída). Lê `GATEWAY_URL` e `GATEWAY_TOKEN` **só do ambiente** quando executado direto. Envia `todo_list` com `id = 'smoke-' + Date.now()`, segue redirecionamentos e imprime `ok date openCount doneTodayCount` ou `erro <code>`. Nunca imprime o token nem a URL.

- [ ] **Step 1: Teste que falha** (`smoke.test.cjs`): com um `fetch` falso que devolve `{ version: 1, ok: true, result: { date: '2026-12-04', openCount: 2, doneTodayCount: 1 } }`, `run` retorna `0`, o corpo enviado tem `tool: 'todo_list'` e `args: {}`, e nada no `log` contém o token. Com `ok: false, error: { code: 'UNAUTHORIZED' }`, retorna `1` e loga `erro UNAUTHORIZED`.

- [ ] **Step 2:** `node --test test/smoke.test.cjs` → FAIL (módulo ausente).

- [ ] **Step 3:** Implementar `smoke.cjs`, o script do `package.json` e o README.

- [ ] **Step 4:** `npm run lint && npm test && npm run build` → PASS.

- [ ] **Step 5: Commit**

```bash
git add gateway
git commit -m "docs(gateway): ferramentas de tarefa, manutenção e teste de fumaça"
```

- [ ] **Step 6: Implantação (o usuário faz, guiado)**

1. Abrir script.google.com e ver se existe o projeto do gateway.
   - **Existe:** substituir `Code.gs` por `gateway/dist/Code.gs` e `appsscript.json` por `gateway/dist/appsscript.json`. Executar `autorizarGateway` (pede o escopo novo de gatilhos). Depois, Implantar → Gerenciar implantações → editar → **Nova versão**.
   - **Não existe:** seguir "Configuração e deploy manual" do `gateway/README.md`: token fine-grained do GitHub restrito ao repositório do vault (Contents: read/write); propriedades `GATEWAY_TOKEN` (≥ 32 caracteres), `GITHUB_TOKEN`, `GITHUB_OWNER`, `GITHUB_REPO`, `GITHUB_BRANCH=main`, `TIME_ZONE=America/Sao_Paulo`; `autorizarGateway`; implantar como App da Web e anotar a URL `/exec`.
2. Executar `installTriggers` uma vez no editor.
3. No PowerShell, em `gateway/` (o usuário digita os próprios valores):

```powershell
$env:GATEWAY_URL = '<url /exec>'; $env:GATEWAY_TOKEN = '<token>'; npm run smoke
```

Expected: `ok 2026-12-0X <abertas> <feitas>`, com as contagens do `Tarefas.md` real.
