#include "todo_store.h"
#include <cJSON.h>
#include <cstring>
#include <memory>

namespace Todo {
namespace {

constexpr size_t kMaxCacheFileBytes = 64 * 1024;
const char *const kSections[] = {"Casa", "Trabalho", "Mestrado"};

using JsonPtr = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

JsonPtr parseJson(const char *json, size_t len) {
  if (!json) return JsonPtr(nullptr, cJSON_Delete);
  return JsonPtr(cJSON_ParseWithLength(json, len), cJSON_Delete);
}

// Corta em kMaxTextBytes sem partir uma sequencia UTF-8.
std::string boundedText(const char *s) {
  size_t n = std::strlen(s);
  if (n <= kMaxTextBytes) return std::string(s, n);
  n = kMaxTextBytes;
  while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
  return std::string(s, n);
}

// Totais reais do gateway (nao o numero de entradas guardadas): iguais online e no cache.
// NaN, infinito e negativo viram 0; o teto evita UB no cast para int.
constexpr double kMaxCount = 100000;
int countField(const cJSON *obj, const char *key, int fallback) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
  if (!cJSON_IsNumber(v)) return fallback;
  double d = v->valuedouble;
  if (!(d >= 0) || d > kMaxCount) return d > kMaxCount ? static_cast<int>(kMaxCount) : 0;
  return static_cast<int>(d);
}

int64_t int64Field(const cJSON *obj, const char *key) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
  return cJSON_IsNumber(v) ? static_cast<int64_t>(v->valuedouble) : 0;
}

std::string stringField(const cJSON *obj, const char *key) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, key);
  return cJSON_IsString(v) && v->valuestring ? std::string(v->valuestring) : std::string();
}

} // namespace

int sectionIndex(const char *name) {
  if (!name) return -1;
  for (int i = 0; i < 3; ++i)
    if (std::strcmp(name, kSections[i]) == 0) return i;
  return -1;
}

const char *sectionName(uint8_t index) { return index < 3 ? kSections[index] : ""; }

bool parseTodoList(const char *resultJson, size_t len, Snapshot &out) {
  JsonPtr root = parseJson(resultJson, len);
  if (!root || !cJSON_IsObject(root.get())) return false;
  const cJSON *sections = cJSON_GetObjectItemCaseSensitive(root.get(), "sections");
  if (!cJSON_IsArray(sections)) return false;

  Snapshot tmp;
  tmp.date = stringField(root.get(), "date");
  // Abertas de todas as secoes primeiro, depois as concluidas hoje.
  for (int pass = 0; pass < 2; ++pass) {
    const char *key = pass == 0 ? "open" : "doneToday";
    for (const cJSON *sec = sections->child; sec; sec = sec->next) {
      if (!cJSON_IsObject(sec)) continue;
      const cJSON *name = cJSON_GetObjectItemCaseSensitive(sec, "name");
      int idx = cJSON_IsString(name) ? sectionIndex(name->valuestring) : -1;
      if (idx < 0) continue;
      const cJSON *items = cJSON_GetObjectItemCaseSensitive(sec, key);
      if (!cJSON_IsArray(items)) continue;
      for (const cJSON *item = items->child; item; item = item->next) {
        if (tmp.entries.size() >= kMaxEntries) break;
        if (!cJSON_IsString(item) || !item->valuestring) continue;
        Entry e;
        e.text = boundedText(item->valuestring);
        e.section = static_cast<uint8_t>(idx);
        e.done = pass == 1;
        tmp.entries.push_back(std::move(e));
      }
    }
  }
  int opens = 0;
  for (const Entry &e : tmp.entries) opens += e.done ? 0 : 1;
  tmp.openCount = countField(root.get(), "openCount", opens);
  tmp.doneTodayCount = countField(root.get(), "doneTodayCount", static_cast<int>(tmp.entries.size()) - opens);
  out = std::move(tmp);
  return true;
}

std::string serializeCache(const Cache &c) {
  JsonPtr root(cJSON_CreateObject(), cJSON_Delete);
  if (!root) return std::string();
  cJSON *r = root.get();
  if (!cJSON_AddNumberToObject(r, "v", 1) ||
      !cJSON_AddNumberToObject(r, "fetchedAt", static_cast<double>(c.fetchedAt)) ||
      !cJSON_AddNumberToObject(r, "attemptAt", static_cast<double>(c.attemptAt)) ||
      !cJSON_AddNumberToObject(r, "status", static_cast<double>(static_cast<uint8_t>(c.status))) ||
      !cJSON_AddStringToObject(r, "lastAddedText", c.lastAddedText.c_str()) ||
      !cJSON_AddStringToObject(r, "lastAddedSection", c.lastAddedSection.c_str()) ||
      !cJSON_AddStringToObject(r, "date", c.list.date.c_str()) ||
      !cJSON_AddNumberToObject(r, "openCount", c.list.openCount) ||
      !cJSON_AddNumberToObject(r, "doneTodayCount", c.list.doneTodayCount))
    return std::string();
  cJSON *entries = cJSON_AddArrayToObject(r, "entries");
  if (!entries) return std::string();
  for (const Entry &e : c.list.entries) {
    cJSON *o = cJSON_CreateObject();
    if (!o) return std::string();
    cJSON_AddItemToArray(entries, o);  // a arvore passa a ser dona de o
    if (!cJSON_AddStringToObject(o, "t", e.text.c_str()) || !cJSON_AddNumberToObject(o, "s", e.section) ||
        !cJSON_AddBoolToObject(o, "d", e.done))
      return std::string();
  }
  char *printed = cJSON_PrintUnformatted(r);
  if (!printed) return std::string();
  std::string result(printed);
  cJSON_free(printed);
  return result;
}

bool parseCache(const char *json, size_t len, Cache &out) {
  JsonPtr root = parseJson(json, len);
  if (!root || !cJSON_IsObject(root.get())) return false;
  const cJSON *entries = cJSON_GetObjectItemCaseSensitive(root.get(), "entries");
  if (!cJSON_IsArray(entries)) return false;
  const cJSON *statusItem = cJSON_GetObjectItemCaseSensitive(root.get(), "status");
  if (!cJSON_IsNumber(statusItem) || !(statusItem->valuedouble >= 0) ||
      statusItem->valuedouble > static_cast<double>(FetchStatus::Conflict))
    return false;
  int status = static_cast<int>(statusItem->valuedouble);

  Cache tmp;
  tmp.status = static_cast<FetchStatus>(status);
  tmp.fetchedAt = int64Field(root.get(), "fetchedAt");
  tmp.attemptAt = int64Field(root.get(), "attemptAt");
  tmp.lastAddedText = boundedText(stringField(root.get(), "lastAddedText").c_str());
  tmp.lastAddedSection = stringField(root.get(), "lastAddedSection");
  if (!tmp.lastAddedSection.empty() && sectionIndex(tmp.lastAddedSection.c_str()) < 0) tmp.lastAddedSection.clear();
  tmp.list.date = stringField(root.get(), "date");
  tmp.list.openCount = countField(root.get(), "openCount", 0);
  tmp.list.doneTodayCount = countField(root.get(), "doneTodayCount", 0);
  for (const cJSON *item = entries->child; item; item = item->next) {
    // Mesmo teto do parseTodoList: o excedente e descartado, nao rejeitado.
    if (tmp.list.entries.size() >= kMaxEntries) break;
    const cJSON *text = cJSON_GetObjectItemCaseSensitive(item, "t");
    const cJSON *sec = cJSON_GetObjectItemCaseSensitive(item, "s");
    const cJSON *done = cJSON_GetObjectItemCaseSensitive(item, "d");
    if (!cJSON_IsString(text) || !text->valuestring || !cJSON_IsNumber(sec) || !cJSON_IsBool(done)) return false;
    if (sec->valuedouble < 0 || sec->valuedouble > 2) return false;
    Entry e;
    e.text = boundedText(text->valuestring);
    e.section = static_cast<uint8_t>(sec->valuedouble);
    e.done = cJSON_IsTrue(done);
    tmp.list.entries.push_back(std::move(e));
  }
  out = std::move(tmp);
  return true;
}

bool loadCache(fs::FS &fs, Cache &out) {
  out = Cache();
  File f = fs.open(kCachePath, FILE_READ);
  if (!f) return false;
  size_t size = f.size();
  if (size == 0 || size > kMaxCacheFileBytes) { f.close(); return false; }
  std::string data(size, '\0');
  size_t got = f.readBytes(&data[0], size);
  f.close();
  if (got != size) return false;
  Cache tmp;
  if (!parseCache(data.data(), data.size(), tmp)) return false;
  out = std::move(tmp);
  return true;
}

bool saveCache(fs::FS &fs, const Cache &cache) {
  std::string data = serializeCache(cache);
  if (data.empty()) return false;
  {
    File f = fs.open(kCacheTmpPath, FILE_WRITE);
    if (!f) return false;
    size_t written = f.write(reinterpret_cast<const uint8_t *>(data.data()), data.size());
    f.flush();
    f.close();
    if (written != data.size()) {
      fs.remove(kCacheTmpPath);
      return false;
    }
  }
  // flush/close sao void: confere o que realmente ficou no tmp antes de substituir o cache bom.
  bool verified = false;
  {
    File f = fs.open(kCacheTmpPath, FILE_READ);
    if (f && f.size() == data.size()) {
      std::string back(data.size(), '\0');
      verified = f.readBytes(&back[0], back.size()) == back.size() && back == data;
    }
    f.close();
  }
  if (!verified || !fs.rename(kCacheTmpPath, kCachePath)) {
    fs.remove(kCacheTmpPath);
    return false;
  }
  return true;
}

} // namespace Todo
