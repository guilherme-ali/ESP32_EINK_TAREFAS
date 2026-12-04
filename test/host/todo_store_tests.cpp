#include "LittleFS.h"
#include "todo/todo_store.h"
#include <cstdio>
#include <cstdlib>
#include <string>

static int failures = 0;
#define CHECK(cond)                                                              \
  do {                                                                           \
    if (!(cond)) {                                                               \
      std::printf("FALHOU %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
      ++failures;                                                                \
    }                                                                            \
  } while (0)

using namespace Todo;

static bool parse(const std::string &json, Snapshot &out) { return parseTodoList(json.data(), json.size(), out); }

static void testSections() {
  CHECK(sectionIndex("Casa") == 0);
  CHECK(sectionIndex("Trabalho") == 1);
  CHECK(sectionIndex("Mestrado") == 2);
  CHECK(sectionIndex("Outra") == -1);
  CHECK(sectionIndex(nullptr) == -1);
  CHECK(std::string(sectionName(0)) == "Casa");
  CHECK(std::string(sectionName(1)) == "Trabalho");
  CHECK(std::string(sectionName(2)) == "Mestrado");
}

static void testParseOrder() {
  Snapshot s;
  bool ok = parse("{\"date\":\"2026-12-04\",\"sections\":[{\"name\":\"Casa\",\"open\":[\"Trocar lâmpada\"],"
                  "\"doneToday\":[\"Regar plantas\"]},{\"name\":\"Trabalho\",\"open\":[\"Revisar relatório\"],"
                  "\"doneToday\":[]}],\"openCount\":2,\"doneTodayCount\":1}", s);
  CHECK(ok);
  CHECK(s.date == "2026-12-04");
  CHECK(s.openCount == 2 && s.doneTodayCount == 1);
  CHECK(s.entries.size() == 3);
  if (s.entries.size() == 3) {
    CHECK(s.entries[0].text == "Trocar lâmpada" && s.entries[0].section == 0 && !s.entries[0].done);
    CHECK(s.entries[1].text == "Revisar relatório" && s.entries[1].section == 1 && !s.entries[1].done);
    CHECK(s.entries[2].text == "Regar plantas" && s.entries[2].section == 0 && s.entries[2].done);
  }
}

static void testParseEdgeCases() {
  Snapshot s;
  CHECK(parse("{\"date\":\"2026-12-04\",\"sections\":[{\"name\":\"Outra\",\"open\":[\"X\"],\"doneToday\":[]},"
              "{\"name\":\"Mestrado\",\"open\":[\"Comprar pão\"]}],\"openCount\":1,\"doneTodayCount\":0}", s));
  CHECK(s.entries.size() == 1 && s.entries[0].section == 2 && s.entries[0].text == "Comprar pão");

  Snapshot empty;
  CHECK(parse("{\"date\":\"2026-12-04\",\"sections\":[],\"openCount\":0,\"doneTodayCount\":0}", empty));
  CHECK(empty.entries.empty());

  Snapshot keep;
  keep.date = "antes";
  keep.openCount = 7;
  Entry e;
  e.text = "intacto";
  keep.entries.push_back(e);
  const std::string truncated = "{\"date\":\"2026-12-04\",\"sections\":[{\"name\":\"Casa\",\"open\":[\"Tro";
  CHECK(!parse(truncated, keep));
  CHECK(!parse("[1,2]", keep));
  CHECK(!parse("{\"date\":\"x\"}", keep));
  CHECK(!parseTodoList(nullptr, 0, keep));
  CHECK(keep.date == "antes" && keep.openCount == 7 && keep.entries.size() == 1 && keep.entries[0].text == "intacto");
}

static void testLimits() {
  std::string items;
  for (int i = 0; i < 70; ++i) items += std::string(i ? "," : "") + "\"Item " + std::to_string(i) + "\"";
  Snapshot s;
  CHECK(parse("{\"date\":\"d\",\"sections\":[{\"name\":\"Casa\",\"open\":[" + items + "],\"doneToday\":[\"Fim\"]}]}", s));
  CHECK(s.entries.size() == 64);
  if (s.entries.size() != 64) return;
  CHECK(s.entries.back().text == "Item 63" && !s.entries.back().done);

  // 479 bytes + "á" (2 bytes) cruza o limite de 480: corta antes do caractere.
  std::string longText(479, 'a');
  Snapshot t;
  CHECK(parse("{\"sections\":[{\"name\":\"Casa\",\"open\":[\"" + longText + "á\"]}]}", t));
  CHECK(t.entries.size() == 1);
  if (t.entries.size() != 1) return;
  CHECK(t.entries[0].text == longText);
  // 478 + "á" cabe exatamente em 480.
  std::string fits(478, 'b');
  CHECK(parse("{\"sections\":[{\"name\":\"Casa\",\"open\":[\"" + fits + "á\"]}]}", t));
  CHECK(!t.entries.empty() && t.entries[0].text.size() == 480);
  // Emoji (4 bytes) cruzando o limite.
  std::string emojiText(478, 'c');
  CHECK(parse("{\"sections\":[{\"name\":\"Casa\",\"open\":[\"" + emojiText + "\xF0\x9F\x98\x80\"]}]}", t));
  CHECK(!t.entries.empty() && t.entries[0].text == emojiText);
  std::string plain(600, 'd');
  CHECK(parse("{\"sections\":[{\"name\":\"Casa\",\"open\":[\"" + plain + "\"]}]}", t));
  CHECK(!t.entries.empty() && t.entries[0].text.size() == 480);
}

static Cache sampleCache() {
  Cache c;
  c.list.date = "2026-12-04";
  c.list.openCount = 2;
  c.list.doneTodayCount = 1;
  Entry a; a.text = "Trocar lâmpada"; a.section = 0; a.done = false;
  Entry b; b.text = "Revisar \"relatório\" \xF0\x9F\x98\x80"; b.section = 1; b.done = false;
  Entry d; d.text = "Comprar pão"; d.section = 2; d.done = true;
  c.list.entries = {a, b, d};
  c.fetchedAt = 1796400000;
  c.attemptAt = 1796400123;
  c.status = FetchStatus::Offline;
  c.lastAddedText = "Regar plantas";
  c.lastAddedSection = "Casa";
  return c;
}

static void checkSame(const Cache &x, const Cache &y) {
  CHECK(x.list.date == y.list.date);
  CHECK(x.list.openCount == y.list.openCount && x.list.doneTodayCount == y.list.doneTodayCount);
  CHECK(x.list.entries.size() == y.list.entries.size());
  for (size_t i = 0; i < x.list.entries.size() && i < y.list.entries.size(); ++i) {
    CHECK(x.list.entries[i].text == y.list.entries[i].text);
    CHECK(x.list.entries[i].section == y.list.entries[i].section);
    CHECK(x.list.entries[i].done == y.list.entries[i].done);
  }
  CHECK(x.fetchedAt == y.fetchedAt && x.attemptAt == y.attemptAt);
  CHECK(x.status == y.status);
  CHECK(x.lastAddedText == y.lastAddedText && x.lastAddedSection == y.lastAddedSection);
}

static void testCacheRoundTrip() {
  Cache c = sampleCache();
  std::string json = serializeCache(c);
  CHECK(!json.empty());
  Cache back;
  CHECK(parseCache(json.data(), json.size(), back));
  checkSame(c, back);

  Cache untouched = sampleCache();
  CHECK(!parseCache("{\"entries\":", 11, untouched));
  checkSame(untouched, sampleCache());
  const std::string badStatus = "{\"status\":9,\"entries\":[]}";
  CHECK(!parseCache(badStatus.data(), badStatus.size(), untouched));
  const std::string badSection = "{\"status\":1,\"entries\":[{\"t\":\"x\",\"s\":5,\"d\":false}]}";
  CHECK(!parseCache(badSection.data(), badSection.size(), untouched));
  checkSame(untouched, sampleCache());
}

static void testCacheSanitizing() {
  Cache c;
  const std::string huge = "{\"status\":1,\"openCount\":1e300,\"doneTodayCount\":-5,"
                           "\"lastAddedSection\":\"Nada\",\"entries\":[]}";
  CHECK(parseCache(huge.data(), huge.size(), c));
  CHECK(c.list.openCount == 100000 && c.list.doneTodayCount == 0);
  CHECK(c.lastAddedSection.empty());
  // Totais do gateway acima de 64 sobrevivem ao ciclo parse -> cache.
  Snapshot snap;
  const std::string res = "{\"date\":\"d\",\"sections\":[],\"openCount\":100,\"doneTodayCount\":-3}";
  CHECK(parseTodoList(res.data(), res.size(), snap));
  CHECK(snap.openCount == 100 && snap.doneTodayCount == 0);
  Cache rt;
  rt.list = snap;
  rt.status = FetchStatus::Ok;
  std::string js = serializeCache(rt);
  Cache rt2;
  CHECK(parseCache(js.data(), js.size(), rt2) && rt2.list.openCount == 100);
  const std::string ok = "{\"status\":1,\"lastAddedSection\":\"Trabalho\",\"entries\":[]}";
  CHECK(parseCache(ok.data(), ok.size(), c) && c.lastAddedSection == "Trabalho");
  std::string many = "{\"status\":1,\"entries\":[";
  for (int i = 0; i < 70; ++i) many += std::string(i ? "," : "") + "{\"t\":\"x\",\"s\":0,\"d\":false}";
  many += "]}";
  CHECK(parseCache(many.data(), many.size(), c) && c.list.entries.size() == 64);
}

static void testFiles() {
  LittleFS.reset();
  Cache loaded = sampleCache();
  CHECK(!loadCache(LittleFS, loaded));  // arquivo ausente
  CHECK(loaded.status == FetchStatus::Never && loaded.list.entries.empty() && loaded.fetchedAt == 0);

  Cache c = sampleCache();
  CHECK(saveCache(LittleFS, c));
  CHECK(LittleFS.exists("/todo_cache.json"));
  CHECK(!LittleFS.exists("/todo_cache.tmp"));
  bool wroteTmp = false, renamed = false;
  size_t tmpAt = 0, renameAt = 0, i = 0;
  for (const auto &ev : LittleFS.faults->events) {
    if (ev.operation == "open:w" && ev.path == "/todo_cache.tmp") { wroteTmp = true; tmpAt = i; }
    if (ev.operation == "rename" && ev.path == "/todo_cache.tmp") { renamed = true; renameAt = i; }
    ++i;
  }
  CHECK(wroteTmp && renamed && tmpAt < renameAt);
  Cache back;
  CHECK(loadCache(LittleFS, back));
  checkSame(c, back);

  // Falha de rename: o arquivo anterior segue legivel e o tmp e removido.
  Cache next = sampleCache();
  next.status = FetchStatus::Ok;
  next.lastAddedText = "Outra";
  LittleFS.faults->failRename = "/todo_cache.tmp";
  CHECK(!saveCache(LittleFS, next));
  LittleFS.faults->failRename.clear();
  CHECK(!LittleFS.exists("/todo_cache.tmp"));
  Cache still;
  CHECK(loadCache(LittleFS, still));
  checkSame(c, still);

  // Escrita que persiste menos bytes que o esperado (FS cheio): o cache bom nao e substituido.
  LittleFS.faults->truncateFlush = "/todo_cache.tmp";
  LittleFS.faults->truncateFlushBytes = 5;
  CHECK(!saveCache(LittleFS, next));
  LittleFS.faults->truncateFlush.clear();
  CHECK(!LittleFS.exists("/todo_cache.tmp"));
  CHECK(loadCache(LittleFS, still));
  checkSame(c, still);

  // Arquivo corrompido.
  LittleFS.put("/todo_cache.json", "{lixo");
  Cache bad = sampleCache();
  CHECK(!loadCache(LittleFS, bad));
  CHECK(bad.status == FetchStatus::Never && bad.list.entries.empty());
}

int main() {
  testSections();
  testParseOrder();
  testParseEdgeCases();
  testLimits();
  testCacheRoundTrip();
  testCacheSanitizing();
  testFiles();
  if (failures) { std::printf("%d falha(s)\n", failures); return 1; }
  std::printf("todo_store_tests: OK\n");
  return 0;
}
