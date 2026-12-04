'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const { run } = require('../scripts/smoke.cjs');

const TOKEN = 'token-de-teste-com-mais-de-trinta-e-dois-caracteres';
const URL_TEST = 'https://example.invalid/exec';

function fakeFetch(payload, calls) {
  return async (url, options) => {
    calls.push({ url, options });
    return { text: async () => (typeof payload === 'string' ? payload : JSON.stringify(payload)) };
  };
}

test('fumaça ok: envia todo_list e imprime contagens', async () => {
  const calls = [], lines = [];
  const code = await run({ url: URL_TEST, token: TOKEN,
    fetch: fakeFetch({ version: 1, ok: true, result: { date: '2026-12-04', openCount: 2, doneTodayCount: 1 } }, calls),
    log: line => lines.push(String(line)) });
  assert.equal(code, 0);
  assert.equal(calls.length, 1);
  assert.equal(calls[0].options.method, 'POST');
  assert.equal(calls[0].options.redirect, 'follow');
  const body = JSON.parse(calls[0].options.body);
  assert.equal(body.version, 1);
  assert.equal(body.token, TOKEN);
  assert.equal(body.tool, 'todo_list');
  assert.deepEqual(body.args, {});
  assert.match(body.id, /^smoke-\d+$/);
  assert.deepEqual(lines, ['ok 2026-12-04 2 1']);
  assert.ok(!lines.join('\n').includes(TOKEN));
  assert.ok(!lines.join('\n').includes(URL_TEST));
});

test('fumaça com erro do gateway retorna 1 e imprime o código', async () => {
  const lines = [];
  const code = await run({ url: URL_TEST, token: TOKEN,
    fetch: fakeFetch({ version: 1, id: null, ok: false, error: { code: 'UNAUTHORIZED' } }, []),
    log: line => lines.push(String(line)) });
  assert.equal(code, 1);
  assert.deepEqual(lines, ['erro UNAUTHORIZED']);
});

test('falha de rede e resposta não JSON não vazam token nem URL', async () => {
  for (const [fetch, expected] of [
    [async () => { throw new Error('falha em ' + URL_TEST + ' com ' + TOKEN); }, 'erro NETWORK'],
    [fakeFetch('<html>' + TOKEN + '</html>', []), 'erro BAD_RESPONSE'],
    [fakeFetch({ version: 2, ok: true }, []), 'erro BAD_RESPONSE']]) {
    const lines = [];
    const code = await run({ url: URL_TEST, token: TOKEN, fetch, log: line => lines.push(String(line)) });
    assert.equal(code, 1);
    assert.deepEqual(lines, [expected]);
  }
});
