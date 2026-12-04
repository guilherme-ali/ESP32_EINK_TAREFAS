/* Formato de tarefas em Markdown, puro: Node para testes, global GatewayTodo no Apps Script V8. */
var GatewayTodo = (function () {
  'use strict';
  const SECTIONS = Object.freeze(['Casa', 'Trabalho', 'Mestrado']);
  const PATHS = Object.freeze({ tasks: 'Tarefas.md', shopping: 'Compras.md',
    archive: '90_Arquivo/Tarefas concluídas.md' });
  const HEADING_RE = /^(#{1,6})\s+(.+?)\s*$/;
  const TASK_RE = /^- \[([ xX])\] (.+)$/;
  const SUFFIX_RE = /\s*✅\s*(\d{4}-\d{2}-\d{2})\s*$/;
  const MONTH_RE = /^\d{4}-\d{2}$/;

  class TodoError extends Error {
    constructor(code, message) {
      super(message);
      this.code = code;
    }
  }

  // Marcadores com exatamente 7 caracteres; '========' (Setext) não é conflito.
  function conflicted(content) { return /^(?:<{7}|={7}|>{7})(?:[ \t\r]|$)/m.test(content); }

  function normalize(text) {
    return String(text).normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase()
      .replace(/\s+/g, ' ').trim();
  }

  function cleanItem(raw) {
    // Controles U+0000–U+001F (inclui \r, \n, \t, NUL) e separadores de linha Unicode.
    if (typeof raw !== 'string' || /[\u0000-\u001f\u2028\u2029]/.test(raw)) return null;
    const s = raw.trim().replace(/^- \[ \](?: |$)/, '').trim();
    return s && Array.from(s).length <= 120 ? s : null;
  }

  // Linhas sem a quebra final; eol e finalNL permitem reconstruir o arquivo sem perdas.
  function split(content) {
    const eol = content.includes('\r\n') ? '\r\n' : '\n';
    const lines = content === '' ? [] : content.split(/\r?\n/);
    const finalNL = content === '' || lines[lines.length - 1] === '';
    if (content !== '' && finalNL) lines.pop();
    return { eol, lines, finalNL };
  }
  function join(doc) {
    return doc.lines.length ? doc.lines.join(doc.eol) + (doc.finalNL ? doc.eol : '') : '';
  }

  function bodyStart(lines) {
    if (lines[0] !== '---') return 0;
    for (let i = 1; i < lines.length; i++) if (lines[i] === '---' || lines[i] === '...') return i + 1;
    return 0;
  }

  function parseTask(line) {
    const m = TASK_RE.exec(line);
    if (!m) return null;
    const s = SUFFIX_RE.exec(m[2]);
    const text = (s ? m[2].slice(0, s.index) : m[2]).trim();
    return text ? { checked: m[1] !== ' ', text, date: s ? s[1] : null } : null;
  }

  function analyze(lines) {
    const headings = [];
    const tasks = [];
    let current = null;
    for (let i = bodyStart(lines); i < lines.length; i++) {
      const h = HEADING_RE.exec(lines[i]);
      if (h) {
        headings.push({ idx: i, level: h[1].length, title: h[2] });
        current = h[1].length === 2 && SECTIONS.includes(h[2]) ? h[2] : null;
        continue;
      }
      const t = parseTask(lines[i]);
      if (t) tasks.push(Object.assign({ idx: i, section: current }, t));
    }
    return { headings, tasks };
  }

  function sectionHeading(a, name) {
    const found = a.headings.filter(h => h.level === 2 && h.title === name);
    if (!found.length) throw new TodoError('SECTION_NOT_FOUND', 'Seção não encontrada: ' + name);
    if (found.length > 1) throw new TodoError('HEADING_NOT_UNIQUE', 'Título duplicado: ' + name);
    return found[0];
  }
  function rangeEnd(a, lines, h) {
    const next = a.headings.find(x => x.idx > h.idx);
    return next ? next.idx : lines.length;
  }
  // Índice da última linha não vazia do intervalo (o próprio título, se estiver vazio).
  function lastNonEmpty(lines, from, end) {
    let j = end - 1;
    while (j > from && lines[j].trim() === '') j--;
    return j;
  }

  function insertIntoSection(lines, name, texts) {
    const a = analyze(lines);
    const h = sectionHeading(a, name);
    const at = lastNonEmpty(lines, h.idx, rangeEnd(a, lines, h));
    lines.splice(at + 1, 0, ...texts.map(t => '- [ ] ' + t));
  }

  function openSectionTasks(a) { return a.tasks.filter(t => !t.checked && t.section !== null); }

  // Itens limpos e sem repetição por normalize; os inválidos são ignorados.
  function uniqueItems(items) {
    const seen = new Set();
    const out = [];
    for (const raw of items) {
      const item = cleanItem(raw);
      if (item === null || seen.has(normalize(item))) continue;
      seen.add(normalize(item));
      out.push(item);
    }
    return out;
  }

  function addUnique(openTasks, items) {
    const seen = new Set(openTasks.map(t => normalize(t.text)));
    const added = [];
    const alreadyOpen = [];
    for (const raw of items) {
      const item = cleanItem(raw);
      if (item === null) continue;
      if (seen.has(normalize(item))) { alreadyOpen.push(item); continue; }
      seen.add(normalize(item));
      added.push(item);
    }
    return { added, alreadyOpen };
  }

  // Exato (primeira ocorrência) e depois normalizado se único.
  function matchOpen(opens, item) {
    const exact = opens.find(t => t.text === item);
    if (exact) return { task: exact };
    const n = normalize(item);
    const found = opens.filter(t => normalize(t.text) === n);
    if (found.length === 1) return { task: found[0] };
    return found.length ? { ambiguous: true } : { notFound: true };
  }

  function list(content, today) {
    const a = analyze(split(content).lines);
    const byName = new Map();
    for (const h of a.headings) {
      if (h.level === 2 && SECTIONS.includes(h.title) && !byName.has(h.title)) {
        byName.set(h.title, { name: h.title, open: [], doneToday: [] });
      }
    }
    for (const name of SECTIONS) if (!byName.has(name)) byName.set(name, { name, open: [], doneToday: [] });
    for (const t of a.tasks) {
      if (t.section === null) continue;
      if (!t.checked) byName.get(t.section).open.push(t.text);
      else if (!t.date || t.date === today) byName.get(t.section).doneToday.push(t.text);
    }
    const sections = Array.from(byName.values());
    return { date: today, sections,
      openCount: sections.reduce((n, s) => n + s.open.length, 0),
      doneTodayCount: sections.reduce((n, s) => n + s.doneToday.length, 0) };
  }

  function add(content, section, items) {
    const doc = split(content);
    const a = analyze(doc.lines);
    sectionHeading(a, section);
    const r = addUnique(openSectionTasks(a), items);
    if (r.added.length) insertIntoSection(doc.lines, section, r.added);
    return { content: join(doc), added: r.added, alreadyOpen: r.alreadyOpen };
  }

  function done(content, items, today) {
    const doc = split(content);
    const opens = openSectionTasks(analyze(doc.lines));
    const out = { done: [], notFound: [], ambiguous: [] };
    const marked = new Set();
    for (const item of uniqueItems(items)) {
      const m = matchOpen(opens, item);
      if (m.notFound) out.notFound.push(item);
      else if (m.ambiguous) out.ambiguous.push(item);
      else if (!marked.has(m.task.idx)) {
        marked.add(m.task.idx);
        doc.lines[m.task.idx] = '- [x] ' + m.task.text + ' ✅ ' + today;
        out.done.push(m.task.text);
      }
    }
    return { content: join(doc), done: out.done, notFound: out.notFound, ambiguous: out.ambiguous };
  }

  function move(content, item, section) {
    const doc = split(content);
    const a = analyze(doc.lines);
    sectionHeading(a, section);
    const result = { moved: null, notFound: [], ambiguous: [], alreadyThere: [] };
    const clean = cleanItem(item);
    if (clean === null) {
      result.notFound.push(String(item));
    } else {
      const m = matchOpen(openSectionTasks(a), clean);
      if (m.notFound) result.notFound.push(clean);
      else if (m.ambiguous) result.ambiguous.push(clean);
      else if (m.task.section === section) result.alreadyThere.push(m.task.text);
      else {
        const line = doc.lines[m.task.idx];
        doc.lines.splice(m.task.idx, 1);
        const a2 = analyze(doc.lines);
        const h = sectionHeading(a2, section);
        const at = lastNonEmpty(doc.lines, h.idx, rangeEnd(a2, doc.lines, h));
        doc.lines.splice(at + 1, 0, line);
        result.moved = { item: m.task.text, from: m.task.section, to: section };
      }
    }
    return { content: join(doc), moved: result.moved, notFound: result.notFound,
      ambiguous: result.ambiguous, alreadyThere: result.alreadyThere };
  }

  function shop(content, items) {
    const doc = split(content);
    const a = analyze(doc.lines);
    const r = addUnique(a.tasks.filter(t => !t.checked), items);
    if (r.added.length) {
      const start = bodyStart(doc.lines);
      const at = lastNonEmpty(doc.lines, start - 1, doc.lines.length);
      doc.lines.splice(at + 1, 0, ...r.added.map(t => '- [ ] ' + t));
    }
    return { content: join(doc), added: r.added, alreadyOpen: r.alreadyOpen };
  }

  function yesterday(today) {
    const p = today.split('-').map(Number);
    return new Date(Date.UTC(p[0], p[1] - 1, p[2] - 1)).toISOString().slice(0, 10);
  }

  function archiveInto(content, byMonth) {
    const doc = split(content);
    for (const month of Array.from(byMonth.keys()).sort()) {
      const entries = Array.from(new Set(byMonth.get(month)));
      const months = analyze(doc.lines).headings
        .filter(h => h.level === 2 && MONTH_RE.test(h.title));
      const a = analyze(doc.lines);
      const same = months.find(h => h.title === month);
      if (same) {
        const end = rangeEnd(a, doc.lines, same);
        const present = new Set(doc.lines.slice(same.idx + 1, end));
        const fresh = entries.filter(e => !present.has(e));
        const at = lastNonEmpty(doc.lines, same.idx, end);
        doc.lines.splice(at + 1, 0, ...fresh);
        continue;
      }
      const later = months.find(h => h.title > month);
      if (later) {
        doc.lines.splice(later.idx, 0, '## ' + month, ...entries, '');
      } else {
        if (doc.lines.length && doc.lines[doc.lines.length - 1].trim() !== '') doc.lines.push('');
        doc.lines.push('## ' + month, ...entries);
      }
    }
    return join(doc);
  }

  function archive(tasks, archiveContent, today) {
    const doc = split(tasks);
    const a = analyze(doc.lines);
    const byMonth = new Map();
    const drop = new Set();
    let reopenedCleaned = 0;
    const eve = yesterday(today);
    for (const t of a.tasks) {
      if (t.section === null) continue;
      if (!t.checked) {
        if (t.date) { doc.lines[t.idx] = '- [ ] ' + t.text; reopenedCleaned++; }
        continue;
      }
      const d = t.date || eve;
      if (d >= today) continue;
      const month = d.slice(0, 7);
      if (!byMonth.has(month)) byMonth.set(month, []);
      byMonth.get(month).push('- [x] ' + t.text + ' ✅ ' + d);
      drop.add(t.idx);
    }
    doc.lines = doc.lines.filter((_, i) => !drop.has(i));
    return { tasks: join(doc), archive: drop.size ? archiveInto(archiveContent, byMonth) : archiveContent,
      archived: drop.size, reopenedCleaned };
  }

  function clearBought(content) {
    const doc = split(content);
    const drop = new Set(analyze(doc.lines).tasks.filter(t => t.checked).map(t => t.idx));
    doc.lines = doc.lines.filter((_, i) => !drop.has(i));
    return { content: join(doc), removed: drop.size };
  }

  return { SECTIONS, PATHS, TodoError, conflicted, normalize, cleanItem, list, add, done, move,
    shop, archive, clearBought };
})();
if (typeof module !== 'undefined' && module.exports) module.exports = GatewayTodo;
