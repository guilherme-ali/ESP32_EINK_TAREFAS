#pragma once
#include "todo_client.h"
#include <atomic>

// Trabalho em segundo plano (tarefa FreeRTOS) para atualizar ou editar a lista.
// O job copia Settings, Cache e textos para um contexto proprio: o worker nunca toca nos
// objetos do chamador. start/active/take sao chamados somente pelo loop principal.
//
// Resultado em take():
//  - Done/Move: conecta, chama a mutacao e, se Saved, faz refreshTodo. Qualquer outro
//    resultado deixa o cache igual ao atual (sem refresh).
//  - Refresh: conecta e chama refreshTodo; outcome = Saved se o status for Ok, Failed senao.
//  - Sem conexao (qualquer Kind): outcome = Failed e cache atual com status = Offline e
//    attemptAt = agora; lista e fetchedAt intactos.
namespace Todo {

class TodoJob {
public:
  TodoJob() = default;
  TodoJob(const TodoJob &) = delete;
  TodoJob &operator=(const TodoJob &) = delete;

  using ConnectFn = bool (*)();
  enum class Kind { Refresh, Done, Move };

  // Falso se ja ha um job em andamento, connect/secao/URL/token do gateway sao invalidos ou faltou
  // memoria/tarefa. Um start rejeitado nunca descarta um resultado ja pronto.
  bool start(Kind kind, const Settings &settings, const Todo::Cache &current, const std::string &text,
             const char *section, ConnectFn connect, int64_t nowEpoch);
  bool active() const;
  // Devolve true uma unica vez, depois que o job terminou.
  bool take(Todo::EditOutcome &outcome, Todo::Cache &updated);

private:
  struct Context;
  Context *context_ = nullptr;
  static void worker(void *arg);
  bool reap() const;
};

} // namespace Todo
