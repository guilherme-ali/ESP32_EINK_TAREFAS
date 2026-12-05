#pragma once
#include "edit_outcome.h"
#include "todo_store.h"
#include <stdint.h>
#include <string>
#include <vector>

// Maquina de estados do modo de edicao pelos botoes (so logica, sem desenho nem rede).
namespace Todo {

enum class EditScreen { List, Actions, Saving, Message, Exit };

struct EditAction {
  enum class Kind { Done, Move, Back } kind;
  uint8_t section; // destino do Move; nos demais, a secao da tarefa
};

class EditController {
public:
  static constexpr uint32_t kMessageMs = 3000;

  // So as tarefas abertas, na ordem da tela. Sem abertas: Exit.
  void begin(const Snapshot &snapshot);

  EditScreen screen() const { return screen_; }
  int selected() const { return selected_; }
  int count() const { return static_cast<int>(open_.size()); }
  // Texto completo (nunca truncado); vazio sem selecao valida.
  const std::string &selectedText() const;
  uint8_t selectedSection() const;
  // Texto completo da i-esima tarefa aberta (fonte unica dos rotulos da lista).
  const std::string &openText(int i) const;
  const std::vector<EditAction> &actions() const { return actions_; }
  int actionSelected() const { return actionSelected_; }

  void next();   // PWR curto, circular
  void choose(); // BOOT curto
  void back();   // PWR longo: Actions -> List, List -> Exit
  void exit() { if (screen_ != EditScreen::Saving) screen_ = EditScreen::Exit; } // inatividade

  // Verdadeiro em Saving.
  bool pending(EditAction::Kind &kind, std::string &text, uint8_t &section) const;
  void finish(EditOutcome outcome, uint32_t nowMs);
  void tick(uint32_t nowMs);
  const char *message() const { return message_; }

private:
  std::vector<Entry> open_;
  EditScreen screen_ = EditScreen::Exit;
  int selected_ = 0;
  int actionSelected_ = 0;
  std::vector<EditAction> actions_;
  EditAction pending_{EditAction::Kind::Back, 0};
  const char *message_ = "";
  uint32_t messageAtMs_ = 0;
};

} // namespace Todo
