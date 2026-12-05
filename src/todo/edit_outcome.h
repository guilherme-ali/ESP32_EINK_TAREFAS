#pragma once
#include <stdint.h>

namespace Todo {

// Resultado de uma edicao (concluir/mover); separado de todo_client.h para o controlador de
// edicao nao depender da rede.
enum class EditOutcome : uint8_t { Saved, NotFound, Conflict, Failed };

} // namespace Todo
