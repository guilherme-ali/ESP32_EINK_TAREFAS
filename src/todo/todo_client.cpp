#include "todo_client.h"
#include "../assistant/live_protocol.h"
#include "../assistant/transport.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Todo {
namespace {

constexpr uint32_t kBudgetMs = 25000;

bool neverStop(void *) { return false; }

std::string errorEnvelope(const char *code) {
  return std::string("{\"version\":1,\"id\":null,\"ok\":false,\"error\":{\"code\":\"") + code + "\",\"message\":\"\"}}";
}

uint32_t randomNonce() {
  uint32_t nonce = 0;
  esp_fill_random(&nonce, sizeof(nonce));
  return nonce;
}

struct Envelope {
  Assistant::Json root{nullptr, cJSON_Delete};
  bool ok = false;
  std::string code;
  const cJSON *result = nullptr;
};

Envelope parseEnvelope(const std::string &response) {
  Envelope e;
  e.root = Assistant::parseJson(response.data(), response.size(), Assistant::kGatewayLimit);
  if (!e.root) return e;
  e.ok = Assistant::trueField(e.root.get(), "ok");
  e.result = Assistant::field(e.root.get(), "result");
  const char *code = Assistant::stringField(Assistant::field(e.root.get(), "error"), "code");
  e.code = code ? code : "";
  return e;
}

// Tamanho de um array; -1 se o campo falta ou nao e array.
int arraySize(const cJSON *result, const char *key) {
  const cJSON *item = Assistant::field(result, key);
  return cJSON_IsArray(item) ? cJSON_GetArraySize(item) : -1;
}

EditOutcome failure(const Envelope &e) {
  return e.code == "FILE_CONFLICTED" ? EditOutcome::Conflict : EditOutcome::Failed;
}

EditOutcome classifyDone(const Envelope &e) {
  if (!e.ok || !e.result) return failure(e);
  if (arraySize(e.result, "done") > 0) return EditOutcome::Saved;
  if (arraySize(e.result, "notFound") > 0 || arraySize(e.result, "ambiguous") > 0) return EditOutcome::NotFound;
  // Reenvio cujo commit ja entrou: so {commit, reconciled:true}, sem listas.
  const bool noLists = arraySize(e.result, "done") < 0 && arraySize(e.result, "notFound") < 0 &&
                       arraySize(e.result, "ambiguous") < 0;
  if (noLists && Assistant::trueField(e.result, "reconciled")) return EditOutcome::Saved;
  return EditOutcome::Failed;
}

EditOutcome classifyMove(const Envelope &e) {
  if (!e.ok || !e.result) return failure(e);
  if (cJSON_IsObject(Assistant::field(e.result, "moved"))) return EditOutcome::Saved;
  if (arraySize(e.result, "alreadyThere") > 0) return EditOutcome::Saved;
  if (arraySize(e.result, "notFound") > 0 || arraySize(e.result, "ambiguous") > 0) return EditOutcome::NotFound;
  const bool noLists = !Assistant::field(e.result, "moved") && arraySize(e.result, "alreadyThere") < 0 &&
                       arraySize(e.result, "notFound") < 0 && arraySize(e.result, "ambiguous") < 0;
  if (noLists && Assistant::trueField(e.result, "reconciled")) return EditOutcome::Saved;
  return EditOutcome::Failed;
}

} // namespace

std::string requestId(const char *tool, uint32_t nonce) {
  std::string id("t_");
  for (const char *p = tool ? tool : ""; *p && id.size() < 80 - 9; ++p) {
    const char c = *p;
    const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    id += safe ? c : '_';
  }
  char hex[12];
  std::snprintf(hex, sizeof(hex), "_%08x", static_cast<unsigned>(nonce));
  return id + hex;
}

bool gatewayConfigured(const Settings &settings) {
  std::string path;
  return Assistant::gatewayOrigin(settings.assistantGatewayUrl, path) && std::strlen(settings.assistantGatewayToken) >= 32;
}

std::string call(const Settings &settings, const char *tool, const std::string &argsJson, const std::string &id) {
  if (!gatewayConfigured(settings)) return errorEnvelope("NOT_CONFIGURED");
  std::string payload = Assistant::gatewayRequest(settings.assistantGatewayToken, id, tool, argsJson);
  if (payload.empty()) return errorEnvelope("REQUEST_TOO_LARGE");
  std::string response;
  for (unsigned attempt = 0; attempt < 2; ++attempt) {
    response = Assistant::ToolGateway::execute(settings.assistantGatewayUrl, payload, id, neverStop, nullptr, kBudgetMs);
    const Envelope e = parseEnvelope(response);
    if (e.ok) break;
    if (e.code != "OUTCOME_UNKNOWN" && e.code != "REMOTE_UNCERTAIN") break;
    // Resposta perdida: repete EXATAMENTE o mesmo id e corpo.
  }
  std::fill(payload.begin(), payload.end(), '\0');
  return response;
}

FetchStatus refreshTodo(const Settings &settings, Cache &cache, int64_t nowEpoch) {
  cache.attemptAt = nowEpoch;
  const std::string response = call(settings, "todo_list", "{}", requestId("todo_list", randomNonce()));
  const Envelope e = parseEnvelope(response);
  FetchStatus status = FetchStatus::Offline;
  if (e.ok && e.result) {
    const std::string result = Assistant::printJson(e.result);
    if (parseTodoList(result.data(), result.size(), cache.list)) {
      cache.fetchedAt = nowEpoch;
      status = FetchStatus::Ok;
    }
  } else if (e.code == "FILE_CONFLICTED") {
    status = FetchStatus::Conflict;
  }
  cache.status = status;
  return status;
}

EditOutcome doneTask(const Settings &settings, const std::string &text) {
  Assistant::Json args(cJSON_CreateObject(), cJSON_Delete);
  cJSON *items = cJSON_CreateArray();
  if (!args || !items || !cJSON_AddItemToObject(args.get(), "items", items)) {
    if (items && !args) cJSON_Delete(items);
    return EditOutcome::Failed;
  }
  cJSON *item = cJSON_CreateString(text.c_str());
  if (!item) return EditOutcome::Failed;
  cJSON_AddItemToArray(items, item);
  const std::string id = requestId("todo_done", randomNonce());
  return classifyDone(parseEnvelope(call(settings, "todo_done", Assistant::printJson(args.get()), id)));
}

EditOutcome moveTask(const Settings &settings, const std::string &text, const char *section) {
  if (sectionIndex(section) < 0) return EditOutcome::Failed;
  Assistant::Json args(cJSON_CreateObject(), cJSON_Delete);
  if (!args || !cJSON_AddStringToObject(args.get(), "item", text.c_str()) ||
      !cJSON_AddStringToObject(args.get(), "section", section))
    return EditOutcome::Failed;
  const std::string id = requestId("todo_move", randomNonce());
  return classifyMove(parseEnvelope(call(settings, "todo_move", Assistant::printJson(args.get()), id)));
}

} // namespace Todo
