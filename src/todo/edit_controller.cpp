#include "edit_controller.h"

namespace Todo {

namespace {
const std::string kEmpty;
}

void EditController::begin(const Snapshot &snapshot) {
  open_.clear();
  for (size_t i = 0; i < snapshot.entries.size(); i++)
    if (!snapshot.entries[i].done) open_.push_back(snapshot.entries[i]);
  selected_ = 0;
  actionSelected_ = 0;
  actions_.clear();
  message_ = "";
  screen_ = open_.empty() ? EditScreen::Exit : EditScreen::List;
}

const std::string &EditController::selectedText() const {
  if (selected_ < 0 || selected_ >= count()) return kEmpty;
  return open_[selected_].text;
}

const std::string &EditController::openText(int i) const {
  if (i < 0 || i >= count()) return kEmpty;
  return open_[i].text;
}

uint8_t EditController::selectedSection() const {
  if (selected_ < 0 || selected_ >= count()) return 0;
  return open_[selected_].section;
}

void EditController::next() {
  if (screen_ == EditScreen::List) {
    if (count() > 0) selected_ = (selected_ + 1) % count();
  } else if (screen_ == EditScreen::Actions) {
    actionSelected_ = (actionSelected_ + 1) % static_cast<int>(actions_.size());
  } else if (screen_ == EditScreen::Message) {
    screen_ = EditScreen::List;
  }
}

void EditController::choose() {
  if (screen_ == EditScreen::List) {
    const uint8_t own = selectedSection();
    actions_.clear();
    actions_.push_back(EditAction{EditAction::Kind::Done, own});
    for (uint8_t s = 0; s < 3; s++)
      if (s != own) actions_.push_back(EditAction{EditAction::Kind::Move, s});
    actions_.push_back(EditAction{EditAction::Kind::Back, own});
    actionSelected_ = 0;
    screen_ = EditScreen::Actions;
  } else if (screen_ == EditScreen::Actions) {
    const EditAction &action = actions_[actionSelected_];
    if (action.kind == EditAction::Kind::Back) {
      screen_ = EditScreen::List;
    } else {
      pending_ = action;
      screen_ = EditScreen::Saving;
    }
  } else if (screen_ == EditScreen::Message) {
    screen_ = EditScreen::List;
  }
}

void EditController::back() {
  if (screen_ == EditScreen::Actions || screen_ == EditScreen::Message) screen_ = EditScreen::List;
  else if (screen_ == EditScreen::List) screen_ = EditScreen::Exit;
}

bool EditController::pending(EditAction::Kind &kind, std::string &text, uint8_t &section) const {
  if (screen_ != EditScreen::Saving) return false;
  kind = pending_.kind;
  text = selectedText();
  section = pending_.section;
  return true;
}

void EditController::finish(EditOutcome outcome, uint32_t nowMs) {
  if (screen_ != EditScreen::Saving) return;
  if (outcome == EditOutcome::Saved) {
    screen_ = EditScreen::Exit;
    return;
  }
  message_ = outcome == EditOutcome::NotFound   ? "Tarefa n\xC3\xA3o encontrada"
             : outcome == EditOutcome::Conflict ? "Conflito no vault: resolva no PC"
                                                : "Sem conex\xC3\xA3o. Tente de novo.";
  messageAtMs_ = nowMs;
  screen_ = EditScreen::Message;
}

void EditController::tick(uint32_t nowMs) {
  if (screen_ == EditScreen::Message && nowMs - messageAtMs_ >= kMessageMs) screen_ = EditScreen::List;
}

} // namespace Todo
