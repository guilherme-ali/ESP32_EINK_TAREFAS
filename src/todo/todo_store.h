#pragma once
#include <FS.h>
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

namespace Todo {

constexpr size_t kMaxEntries = 64;
constexpr size_t kMaxTextBytes = 480;
constexpr const char *kCachePath = "/todo_cache.json";
constexpr const char *kCacheTmpPath = "/todo_cache.tmp";

enum class FetchStatus : uint8_t { Never, Ok, Offline, Conflict };

struct Entry {
  std::string text;
  uint8_t section = 0;
  bool done = false;
};

struct Snapshot {
  std::string date;
  std::vector<Entry> entries;
  int openCount = 0;
  int doneTodayCount = 0;
};

struct Cache {
  Snapshot list;
  int64_t fetchedAt = 0;
  int64_t attemptAt = 0;
  FetchStatus status = FetchStatus::Never;
  std::string lastAddedText;
  std::string lastAddedSection;
};

// Casa = 0, Trabalho = 1, Mestrado = 2; qualquer outro nome = -1.
int sectionIndex(const char *name);
const char *sectionName(uint8_t index);

// Recebe o objeto "result" do todo_list. Em JSON invalido devolve false sem tocar em out.
bool parseTodoList(const char *resultJson, size_t len, Snapshot &out);

std::string serializeCache(const Cache &cache);
bool parseCache(const char *json, size_t len, Cache &out);

// loadCache devolve false com out padrao se o arquivo faltar ou estiver invalido.
bool loadCache(fs::FS &fs, Cache &out);
// Grava /todo_cache.tmp e renomeia para /todo_cache.json.
bool saveCache(fs::FS &fs, const Cache &cache);

} // namespace Todo
