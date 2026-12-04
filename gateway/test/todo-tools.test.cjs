'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const { fixture } = require('./fixture.cjs');

const BASE = '## Casa\n- [ ] Trocar lâmpada\n\n## Trabalho\n- [ ] Revisar relatório\n';
function code(response, expected) {
  assert.equal(response.ok, false, JSON.stringify(response));
  assert.equal(response.error.code, expected, JSON.stringify(response));
}
function ok(response) { assert.equal(response.ok, true, JSON.stringify(response)); return response.result; }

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
    { section: 'Casa', items: ['x'.repeat(121)] }, { section: 'Casa', items: [' '] }, { section: 'Casa', items: [1] },
    { section: 'Casa', items: ['- [ ]'] }, { section: 'Casa', items: 'a' }]) {
    code(f.post('todo_add', args), 'INVALID_ARGS');
  }
  code(f.post('todo_done', { items: [] }), 'INVALID_ARGS');
  code(f.post('todo_move', { item: 'a\nb', section: 'Casa' }), 'INVALID_ARGS');
  code(f.post('todo_move', { item: 'a', section: 'Lazer' }), 'INVALID_ARGS');
  code(f.post('shopping_add', { items: [] }), 'INVALID_ARGS');
  code(f.post('todo_list', { x: 1 }), 'INVALID_ARGS');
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
