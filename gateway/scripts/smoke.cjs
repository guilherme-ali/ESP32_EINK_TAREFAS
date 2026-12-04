'use strict';
// Teste de fumaça manual: chama todo_list no gateway implantado. Nunca imprime token nem URL.

async function run({ url, token, fetch: doFetch = globalThis.fetch, log = console.log }) {
  const envelope = { version: 1, token, id: 'smoke-' + Date.now(), tool: 'todo_list', args: {} };
  let text;
  try {
    // O POST do Apps Script responde 302; o fetch segue o Location com GET.
    const response = await doFetch(url, { method: 'POST', redirect: 'follow',
      headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(envelope) });
    text = await response.text();
  } catch (_) {
    log('erro NETWORK');
    return 1;
  }
  let body;
  try { body = JSON.parse(text); } catch (_) { body = null; }
  if (body === null || typeof body !== 'object' || body.version !== 1 || typeof body.ok !== 'boolean') {
    log('erro BAD_RESPONSE');
    return 1;
  }
  if (!body.ok) {
    const code = body.error && typeof body.error.code === 'string' && /^[A-Z_]{1,40}$/.test(body.error.code)
      ? body.error.code : 'BAD_RESPONSE';
    log('erro ' + code);
    return 1;
  }
  const r = body.result;
  if (!r || typeof r.date !== 'string' || !Number.isInteger(r.openCount) || !Number.isInteger(r.doneTodayCount) ||
      !/^[0-9-]{1,10}$/.test(r.date)) {
    log('erro BAD_RESPONSE');
    return 1;
  }
  log('ok ' + r.date + ' ' + r.openCount + ' ' + r.doneTodayCount);
  return 0;
}

if (require.main === module) {
  const url = process.env.GATEWAY_URL, token = process.env.GATEWAY_TOKEN;
  if (!url || !token) {
    console.error('Defina GATEWAY_URL e GATEWAY_TOKEN no ambiente antes de executar npm run smoke.');
    process.exit(2);
  }
  run({ url, token }).then(code => { process.exitCode = code; });
}
module.exports = { run };
