#include "todo_job.h"
#include <cstring>
#include <utility>
#include <new>

namespace Todo {

struct TodoJob::Context {
  Kind kind = Kind::Refresh;
  Settings settings; // minimo: so URL e token do gateway (sem Wi-Fi/chaves do usuario)
  Todo::Cache cache;
  std::string text, section;
  ConnectFn connect = nullptr;
  int64_t now = 0;
  std::atomic<bool> launched{false};
  // Publicado (release) pelo worker logo antes do vTaskSuspend. No IDF 4.4 (FreeRTOS 10.2.1)
  // eTaskGetState tambem devolve eSuspended para uma tarefa bloqueada sem prazo (ex.: espera
  // de notificacao com portMAX_DELAY dentro do connect ou do TLS): so eSuspended nao prova o fim.
  std::atomic<bool> finished{false};
  TaskHandle_t handle = nullptr;
  Todo::EditOutcome outcome = Todo::EditOutcome::Failed;
  Todo::Cache updated;
  ~Context() { std::memset(settings.assistantGatewayToken, 0, sizeof(settings.assistantGatewayToken)); }

  void execute() {
    updated = std::move(cache);
    if (!connect || !connect()) {
      updated.status = Todo::FetchStatus::Offline;
      updated.attemptAt = now;
      outcome = Todo::EditOutcome::Failed;
      return;
    }
    if (kind == Kind::Refresh) {
      outcome = Todo::refreshTodo(settings, updated, now) == Todo::FetchStatus::Ok ? Todo::EditOutcome::Saved
                                                                                    : Todo::EditOutcome::Failed;
      return;
    }
    outcome = kind == Kind::Done ? Todo::doneTask(settings, text) : Todo::moveTask(settings, text, section.c_str());
    if (outcome == Todo::EditOutcome::Saved) Todo::refreshTodo(settings, updated, now);
  }
};

bool TodoJob::start(Kind kind, const Settings &settings, const Todo::Cache &current, const std::string &text,
                    const char *section, ConnectFn connect, int64_t nowEpoch) {
  if (!connect || (kind == Kind::Move && Todo::sectionIndex(section) < 0) || !Todo::gatewayConfigured(settings))
    return false;
  if (context_) {
    if (!reap()) return false; // em andamento
    delete context_;           // resultado anterior nunca retirado: descartado
    context_ = nullptr;
  }
  Context *context = new (std::nothrow) Context;
  if (!context) return false;
  context->kind = kind;
  std::strncpy(context->settings.assistantGatewayUrl, settings.assistantGatewayUrl, sizeof(context->settings.assistantGatewayUrl) - 1);
  std::strncpy(context->settings.assistantGatewayToken, settings.assistantGatewayToken, sizeof(context->settings.assistantGatewayToken) - 1);
  context->cache = current;
  context->text = text;
  context->section = section ? section : "";
  context->connect = connect;
  context->now = nowEpoch;
  if (xTaskCreatePinnedToCore(worker, "todo_job", 16384, context, 2, &context->handle, 0) != pdPASS) {
    delete context;
    return false;
  }
  context_ = context;
  context->launched.store(true, std::memory_order_release);
  return true;
}

void TodoJob::worker(void *arg) {
  auto *context = static_cast<Context *>(arg);
  while (!context->launched.load(std::memory_order_acquire)) vTaskDelay(1);
  context->execute();
  context->finished.store(true, std::memory_order_release);
  vTaskSuspend(nullptr);
}

// Remove a tarefa ja suspensa (fim do trabalho). Devolve true se o resultado esta pronto.
// Exige finished (acquire) alem de eSuspended: active() e take() passam sempre por aqui.
bool TodoJob::reap() const {
  if (!context_) return false;
  if (context_->handle) {
    if (!context_->finished.load(std::memory_order_acquire) || eTaskGetState(context_->handle) != eSuspended)
      return false;
    vTaskDelete(context_->handle);
    context_->handle = nullptr;
  }
  return true;
}

bool TodoJob::active() const { return context_ && !reap(); }

bool TodoJob::take(Todo::EditOutcome &outcome, Todo::Cache &updated) {
  if (!context_ || !reap()) return false;
  outcome = context_->outcome;
  updated = std::move(context_->updated);
  delete context_;
  context_ = nullptr;
  return true;
}

} // namespace Todo
