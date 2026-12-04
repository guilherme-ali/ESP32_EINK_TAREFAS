'use strict';
const { test } = require('node:test');
const assert = require('node:assert/strict');
const { fixture } = require('./fixture.cjs');

const BASE = '## Casa\n- [ ] Trocar lâmpada\n\n## Trabalho\n- [ ] Revisar relatório\n';
function code(response, expected) {
  assert.equal(response.ok, false, JSON.stringify(response));
  assert.equal(response.error.code, expected, JSON.stringify(response));
}
function puts(f) { return f.calls.filter(c => c.options.method === 'put'); }
function ledgerKeys(f) { return [...f.properties.keys()].filter(k => k.startsWith('gw-ledger:')); }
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
test('mutações em arquivo ausente: NOT_FOUND sem escrever', () => {
  const f = fixture({});
  code(f.post('todo_add', { section: 'Casa', items: ['B'] }), 'NOT_FOUND');
  code(f.post('shopping_add', { items: ['B'] }, 'p2'), 'NOT_FOUND');
  assert.equal(puts(f).length, 0);
});
test('entrada nova do ledger guarda carimbo at', () => {
  const f = fixture({ 'Tarefas.md': BASE }); f.setNow('2026-12-04T15:00:00Z');
  ok(f.post('todo_add', { section: 'Casa', items: ['Comprar pão'] }));
  const [, raw] = [...f.properties].find(([k]) => k.startsWith('gw-ledger:'));
  assert.equal(JSON.parse(raw).at, Date.parse('2026-12-04T15:00:00Z'));
});
test('seção ausente e título duplicado viram códigos de cliente, sem PUT e sem retentativa', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n- [ ] A\n' });
  const r = f.post('todo_add', { section: 'Trabalho', items: ['B'] });
  code(r, 'SECTION_NOT_FOUND'); assert.equal(r.error.retryable, false);
  const g = fixture({ 'Tarefas.md': '## Trabalho\n- [ ] A\n\n## Casa\n- [ ] C\n\n## Casa\n' });
  const m = g.post('todo_move', { item: 'A', section: 'Casa' });
  code(m, 'HEADING_NOT_UNIQUE'); assert.equal(m.error.retryable, false);
  assert.equal(puts(f).length + puts(g).length, 0);
  // Falha determinística não deixa entrada; o replay revalida, falha igual e nada é gravado.
  assert.equal(ledgerKeys(f).length, 0);
  code(f.post('todo_add', { section: 'Trabalho', items: ['B'] }), 'SECTION_NOT_FOUND');
  assert.equal(ledgerKeys(f).length, 0); assert.equal(puts(f).length, 0);
});

test('manutenção arquiva, limpa compras e é idempotente', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n- [x] Varrer\n- [x] Regar ✅ 2026-12-05\n- [ ] Pintar ✅ 2026-11-30\n',
    'Compras.md': '# Compras\n- [x] Pão\n- [ ] Leite\n' });
  f.setNow('2026-12-05T06:00:00Z'); // 03:00 em America/Sao_Paulo
  assert.deepEqual(f.app().maintain(), { archived: 1, reopenedCleaned: 1, shoppingRemoved: 1, ledgerPruned: 0, ledgerSize: 0 });
  assert.equal(f.files.get('Tarefas.md').content, '## Casa\n- [x] Regar ✅ 2026-12-05\n- [ ] Pintar\n');
  assert.ok(f.files.get('90_Arquivo/Tarefas concluídas.md').content.includes('## 2026-12\n- [x] Varrer ✅ 2026-12-04\n'));
  assert.equal(f.files.get('Compras.md').content, '# Compras\n- [ ] Leite\n');
  const before = puts(f).length;
  assert.deepEqual(f.app().maintain(), { archived: 0, reopenedCleaned: 0, shoppingRemoved: 0, ledgerPruned: 0, ledgerSize: 0 });
  assert.equal(puts(f).length, before);
});
test('manutenção recusa conflito em qualquer dos dois arquivos sem escrever', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n- [x] Varrer\n', 'Compras.md': '>>>>>>> outro\n' });
  assert.throws(() => f.app().maintain(), { code: 'FILE_CONFLICTED' }); assert.equal(puts(f).length, 0);
  const g = fixture({ 'Tarefas.md': '## Casa\n<<<<<<< HEAD\n- [x] Varrer\n', 'Compras.md': '# Compras\n- [x] Pão\n' });
  assert.throws(() => g.app().maintain(), { code: 'FILE_CONFLICTED' }); assert.equal(puts(g).length, 0);
});
test('manutenção grava o arquivo morto antes de Tarefas.md e relê em SHA_CONFLICT', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n- [x] Varrer\n' });
  f.setNow('2026-12-05T06:00:00Z');
  f.faults.beforePut = () => {
    f.faults.beforePut = null;
    f.setFile('Tarefas.md', '## Casa\n- [x] Varrer\n- [ ] Tarefa do PC\n'); f.commit();
  };
  assert.equal(f.app().maintain().archived, 1);
  const paths = puts(f).map(c => decodeURIComponent(new URL(c.url).pathname));
  assert.match(paths[0], /90_Arquivo\/Tarefas conclu/); assert.match(paths[paths.length - 1], /Tarefas\.md$/);
  assert.equal(f.files.get('Tarefas.md').content, '## Casa\n- [ ] Tarefa do PC\n');
  assert.equal(f.files.get('90_Arquivo/Tarefas concluídas.md').content.match(/Varrer/g).length, 1);
  assert.ok(f.commits[0].commit.message.startsWith('Gateway: manutenção diária'));
});
test('falha ao gravar Tarefas.md depois do arquivo morto não perde tarefa e a repetição não duplica', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n- [x] Varrer\n' });
  f.setNow('2026-12-05T06:00:00Z');
  f.faults.beforePut = () => { if (puts(f).length === 1) throw new Error('queda'); };
  assert.throws(() => f.app().maintain());
  assert.ok(f.files.get('Tarefas.md').content.includes('Varrer'));
  f.faults.beforePut = null;
  assert.equal(f.app().maintain().archived, 1);
  assert.equal(f.files.get('90_Arquivo/Tarefas concluídas.md').content.match(/Varrer/g).length, 1);
  assert.equal(f.files.get('Tarefas.md').content, '## Casa\n');
});
test('poda do ledger: done antigo sai, pending fica, sem carimbo ganha carimbo', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n' }); const h = 'a'.repeat(64);
  const day = 86400000, now = Date.parse('2026-12-05T06:00:00Z'); f.setNow('2026-12-05T06:00:00Z');
  f.properties.set('gw-ledger:velho', JSON.stringify({ hash: h, target: h, status: 'done', result: {}, at: now - 15 * day }));
  f.properties.set('gw-ledger:novo', JSON.stringify({ hash: h, target: h, status: 'done', result: {}, at: now - day }));
  f.properties.set('gw-ledger:semdata', JSON.stringify({ hash: h, target: h, status: 'done', result: {} }));
  f.properties.set('gw-ledger:pendente', JSON.stringify({ hash: h, target: h, status: 'pending', at: now - 30 * day }));
  f.properties.set('gw-ledger:ilegivel', '{');
  assert.equal(f.app().maintain().ledgerPruned, 1);
  assert.equal(f.properties.has('gw-ledger:velho'), false);
  assert.equal(JSON.parse(f.properties.get('gw-ledger:semdata')).at, now);
  assert.ok(f.properties.has('gw-ledger:novo') && f.properties.has('gw-ledger:pendente') && f.properties.has('gw-ledger:ilegivel'));
});

test('manutenção sem Tarefas.md ainda limpa Compras.md e poda o ledger', () => {
  const f = fixture({ 'Compras.md': '# Compras\n- [x] Pão\n- [ ] Leite\n' }); const h = 'a'.repeat(64);
  const now = Date.parse('2026-12-05T06:00:00Z'); f.setNow('2026-12-05T06:00:00Z');
  f.properties.set('gw-ledger:velho', JSON.stringify({ hash: h, target: h, status: 'done', result: {}, at: now - 15 * 86400000 }));
  assert.deepEqual(f.app().maintain(), { archived: 0, reopenedCleaned: 0, shoppingRemoved: 1, ledgerPruned: 1, ledgerSize: 0 });
  assert.equal(f.files.get('Compras.md').content, '# Compras\n- [ ] Leite\n');
  assert.equal(f.properties.has('gw-ledger:velho'), false);
});
test('manutenção com conflito não escreve arquivos mas ainda poda o ledger', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n<<<<<<< HEAD\n- [x] Varrer\n' }); const h = 'a'.repeat(64);
  const now = Date.parse('2026-12-05T06:00:00Z'); f.setNow('2026-12-05T06:00:00Z');
  f.properties.set('gw-ledger:velho', JSON.stringify({ hash: h, target: h, status: 'done', result: {}, at: now - 15 * 86400000 }));
  f.properties.set('gw-ledger:pendente', JSON.stringify({ hash: h, target: h, status: 'pending', at: now - 30 * 86400000 }));
  assert.throws(() => f.app().maintain(), { code: 'FILE_CONFLICTED' });
  assert.equal(puts(f).length, 0);
  assert.equal(f.properties.has('gw-ledger:velho'), false);
  assert.ok(f.properties.has('gw-ledger:pendente'));
});

test('falhas determinísticas não vazam entradas pending no ledger', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n<<<<<<< HEAD\n' });
  for (let i = 0; i < 5; i++) code(f.post('todo_add', { section: 'Casa', items: ['B'] }, 'c' + i), 'FILE_CONFLICTED');
  assert.equal(ledgerKeys(f).length, 0);
  const g = fixture({ 'n.md': 'x' });
  code(g.post('vault_create', { path: 'n.md', content: 'y' }, 'k1'), 'ALREADY_EXISTS');
  assert.equal(ledgerKeys(g).length, 0);
  // Replay do mesmo id revalida, falha igual e nada é gravado.
  code(g.post('vault_create', { path: 'n.md', content: 'y' }, 'k1'), 'ALREADY_EXISTS');
  assert.equal(ledgerKeys(g).length, 0); assert.equal(puts(g).length, 0);
  const h = fixture({});
  code(h.post('todo_add', { section: 'Casa', items: ['B'] }, 'n1'), 'NOT_FOUND');
  assert.equal(ledgerKeys(h).length, 0);
});
test('falha incerta mantém a entrada pending; id existente nunca é removido', () => {
  const f = fixture({ 'n.md': 'a\n' });
  f.faults.fetch = () => { throw new Error('rede'); };
  code(f.post('vault_append', { path: 'n.md', text: 'b' }, 'u1'), 'REMOTE_UNCERTAIN');
  const keys = ledgerKeys(f); assert.equal(keys.length, 1);
  assert.equal(JSON.parse(f.properties.get(keys[0])).status, 'pending');
  // Pending criado por chamada anterior que agora falha de modo determinístico segue pendente.
  const g = fixture({ 'n.md': 'a\n' });
  g.faults.fetch = () => { throw new Error('rede'); };
  code(g.post('vault_create', { path: 'm.md', content: 'b' }, 'u2'), 'REMOTE_UNCERTAIN');
  g.faults.fetch = null; g.setFile('m.md', 'ja existe'); g.commit();
  code(g.post('vault_create', { path: 'm.md', content: 'b' }, 'u2'), 'ALREADY_EXISTS');
  assert.equal(ledgerKeys(g).length, 1);
});
test('falha na etapa do arquivo morto não impede a limpeza de Compras.md', () => {
  const f = fixture({ 'Tarefas.md': '## Casa\n- [x] Varrer\n', 'Compras.md': '# Compras\n- [x] Pão\n- [ ] Leite\n',
    '90_Arquivo/Tarefas concluídas.md': 'x'.repeat(131073) });
  f.setNow('2026-12-05T06:00:00Z');
  assert.throws(() => f.app().maintain(), { code: 'FILE_TOO_LARGE' });
  assert.equal(f.files.get('Compras.md').content, '# Compras\n- [ ] Leite\n');
  assert.ok(f.files.get('Tarefas.md').content.includes('Varrer'));
  const g = fixture({ 'Tarefas.md': '## Casa\n- [x] Varrer\n', 'Compras.md': '# Compras\n- [x] Pão\n' });
  g.setNow('2026-12-05T06:00:00Z');
  g.faults.beforePut = () => { g.setFile('90_Arquivo/Tarefas concluídas.md', '# T\n' + g.calls.length); g.commit(); };
  assert.throws(() => g.app().maintain(), { code: 'SHA_CONFLICT' });
  assert.equal(g.files.get('Compras.md').content, '# Compras\n');
});
test('manutenção espera o lock por 30 s; requisições seguem com 5 s', () => {
  const f = fixture({ 'Tarefas.md': BASE });
  ok(f.post('todo_add', { section: 'Casa', items: ['Z'] }));
  assert.deepEqual(f.lockWaits, [5000]);
  f.lockWaits.length = 0; f.app().maintain();
  assert.deepEqual(f.lockWaits, [30000]);
  f.faults.busy = true;
  assert.throws(() => f.app().maintain(), { code: 'BUSY' });
});
