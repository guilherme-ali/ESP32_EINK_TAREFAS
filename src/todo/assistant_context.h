#pragma once
#include "todo/todo_store.h"
#include <string>

namespace Todo {

constexpr size_t kAssistantContextMax = 4096;

// Texto de contexto das tarefas para a instrucao do assistente (no maximo 4096 bytes).
// A linha "Abertas" e cortada por tarefa inteira e termina com "(lista truncada)".
std::string assistantContext(const Cache &cache);

} // namespace Todo
