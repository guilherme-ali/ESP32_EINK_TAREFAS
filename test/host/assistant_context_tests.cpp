#include "todo/assistant_context.h"
#include <cstdio>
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

static bool has(const std::string &s, const std::string &part) { return s.find(part) != std::string::npos; }
static bool endsWith(const std::string &s, const std::string &tail) {
  return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

static Entry entry(const char *text, uint8_t section, bool done = false) {
  Entry e; e.text = text; e.section = section; e.done = done; return e;
}

static void testWithList() {
  Cache c;
  c.status = FetchStatus::Ok;
  c.list.entries.push_back(entry("Trocar lâmpada", 0));
  c.list.entries.push_back(entry("Regar plantas", 0, true));
  c.lastAddedText = "Comprar pão";
  c.lastAddedSection = "Casa";
  const std::string s = assistantContext(c);
  CHECK(s.compare(0, 8, "TAREFAS:") == 0);
  CHECK(has(s, "Só confirme com ok=true.\nAbertas — Casa: Trocar lâmpada | Trabalho: (nenhuma) | Mestrado: (nenhuma)"));
  CHECK(!has(s, "Regar plantas"));
  CHECK(endsWith(s, "\nÚltima tarefa adicionada: «Comprar pão» em Casa."));
  CHECK(s.size() <= kAssistantContextMax);
}

static void testNoLastAddedAndMultiple() {
  Cache c;
  c.status = FetchStatus::Ok;
  c.list.entries.push_back(entry("Trocar lâmpada", 0));
  c.list.entries.push_back(entry("Comprar pão", 0));
  c.list.entries.push_back(entry("Revisar relatório", 1));
  const std::string s = assistantContext(c);
  CHECK(has(s, "Abertas — Casa: Trocar lâmpada; Comprar pão | Trabalho: Revisar relatório | Mestrado: (nenhuma)"));
  CHECK(!has(s, "Última tarefa"));
}

static void testNever() {
  Cache c;
  const std::string s = assistantContext(c);
  CHECK(has(s, "chame todo_list"));
  CHECK(!has(s, "Abertas —"));
}

static Cache bigCache() {
  Cache c;
  c.status = FetchStatus::Ok;
  for (int i = 0; i < 200; ++i) {
    std::string t = std::to_string(i) + " ";
    t.append(100 - t.size(), 'x');
    c.list.entries.push_back(entry(t.c_str(), static_cast<uint8_t>(i % 3)));
  }
  return c;
}

static void testTruncated() {
  Cache c = bigCache();
  const std::string s = assistantContext(c);
  CHECK(s.size() <= kAssistantContextMax);
  CHECK(endsWith(s, "(lista truncada)"));
  // corte so em tarefa inteira (itens "NNN xxx..." de 100 bytes)
  const size_t cut = s.size() - std::string(" (lista truncada)").size();
  CHECK(s[cut - 1] == 'x');
  const size_t lastSpace = s.rfind(' ', cut - 1);
  CHECK(cut - lastSpace - 1 >= 96 && cut - lastSpace - 1 <= 98); // "N " + x: tarefa inteira
}

static void testTruncatedKeepsLastAdded() {
  Cache c = bigCache();
  c.lastAddedText = "Comprar pão";
  c.lastAddedSection = "Casa";
  const std::string s = assistantContext(c);
  const std::string tail = "\nÚltima tarefa adicionada: «Comprar pão» em Casa.";
  CHECK(s.size() <= kAssistantContextMax);
  CHECK(endsWith(s, tail));
  CHECK(has(s, std::string(" (lista truncada)") + tail));
}

static void testSingleHugeItem() {
  Cache c;
  c.status = FetchStatus::Ok;
  c.list.entries.push_back(entry(std::string(5000, 'x').c_str(), 0));
  const std::string s = assistantContext(c);
  CHECK(s.size() <= kAssistantContextMax);
  CHECK(has(s, "Abertas — (lista truncada)"));
  CHECK(!has(s, "  "));
}

int main() {
  testSingleHugeItem();
  testWithList();
  testNoLastAddedAndMultiple();
  testNever();
  testTruncated();
  testTruncatedKeepsLastAdded();
  if (failures) { std::printf("%d falha(s)\n", failures); return 1; }
  std::printf("assistant_context_tests: OK\n");
  return 0;
}
