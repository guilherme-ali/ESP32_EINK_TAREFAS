'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const todo = require('../src/todo.js');

const BASE = '# Tarefas\n\n## Casa\n- [ ] Trocar lâmpada\n\n## Trabalho\n\n## Mestrado\n';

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
  for (const s of ['<<<<<<<', 'a\n=======\r\n', '>>>>>>> ']) assert.equal(todo.conflicted(s), true);
  for (const s of ['========\n', 'Título\n========\n', '<<<<<<<<\n', '>>>>>>>>x\n', '=======x\n']) assert.equal(todo.conflicted(s), false);
});
test('cleanItem rejeita caracteres de controle e separadores de linha Unicode', () => {
  for (const raw of ['a\tb', 'a\rb', 'a\0b', 'a\x1fb', 'a\u2028b', 'a\u2029b']) assert.equal(todo.cleanItem(raw), null);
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

test('cleanItem rejeita entrada que é só o marcador', () => {
  for (const raw of ['- [ ]', '  - [ ]  ', '- [ ] ']) assert.equal(todo.cleanItem(raw), null);
});
