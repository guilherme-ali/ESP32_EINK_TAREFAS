#pragma once
#include "todo_store.h"
#include "../assistant/platform.h"
#include <stdint.h>
#include <string>

namespace Todo {

enum class EditOutcome : uint8_t { Saved, NotFound, Conflict, Failed };

// URL do gateway com origem valida e token de pelo menos 32 caracteres: o mesmo criterio de
// call() e de TodoJob::start.
bool gatewayConfigured(const Settings &settings);

// "t_" + tool + "_" + 8 hex minusculos, ate 80 caracteres, so [A-Za-z0-9_-].
std::string requestId(const char *tool, uint32_t nonce);

// Faz o pedido ao gateway e repete UMA vez, com o mesmo id e corpo, em OUTCOME_UNKNOWN
// ou REMOTE_UNCERTAIN. Devolve o envelope (ou um envelope de erro local).
std::string call(const Settings &settings, const char *tool, const std::string &argsJson, const std::string &id);

// Sempre atualiza attemptAt. Ok: troca a lista e fetchedAt. Conflict/Offline: lista intacta.
// Um result mal formado conta como Offline.
FetchStatus refreshTodo(const Settings &settings, Cache &cache, int64_t nowEpoch);

// Um item por chamada. O gateway devolve o texto do arquivo, que pode diferir do enviado.
EditOutcome doneTask(const Settings &settings, const std::string &text);
EditOutcome moveTask(const Settings &settings, const std::string &text, const char *section);

} // namespace Todo
