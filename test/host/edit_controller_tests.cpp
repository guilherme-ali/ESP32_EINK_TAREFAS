#include "todo/edit_controller.h"
#include <cstdio>
#include <string>

static int failures = 0;
#define CHECK(cond)                                                              \
  do {                                                                           \
    if (!(cond)) {                                                               \
      std::printf("FALHOU %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
      ++failures;                                                                \
    }                                                                            \
  } while (0)

using namespace Todo;
using Kind = EditAction::Kind;

static Entry entry(const char *text, uint8_t section, bool done) {
  Entry e;
  e.text = text;
  e.section = section;
  e.done = done;
  return e;
}

static Snapshot sample() {
  Snapshot s;
  s.entries.push_back(entry("A", 0, false));
  s.entries.push_back(entry("Regar plantas", 0, true));
  s.entries.push_back(entry("B", 1, false));
  s.entries.push_back(entry("C", 2, false));
  s.openCount = 3;
  return s;
}

static void testNavigation() {
  EditController c;
  c.begin(sample());
  CHECK(c.screen() == EditScreen::List);
  CHECK(c.count() == 3);
  CHECK(c.selected() == 0 && c.selectedText() == "A" && c.selectedSection() == 0);
  CHECK(c.openText(0) == "A" && c.openText(1) == "B" && c.openText(2) == "C" && c.openText(3).empty());
  c.next(); c.next();
  CHECK(c.selected() == 2 && c.selectedText() == "C" && c.selectedSection() == 2);
  c.back(); // List -> Exit: next() fora da lista nao faz nada
  c.begin(sample());
  c.next(); c.next();
  c.next();
  CHECK(c.selected() == 0);
}

static void testActionsAndSaving() {
  EditController c;
  c.begin(sample());
  c.next(); // B
  CHECK(c.selectedSection() == 1);
  c.choose();
  CHECK(c.screen() == EditScreen::Actions);
  CHECK(c.actions().size() == 4 && c.actionSelected() == 0);
  if (c.actions().size() == 4) {
    CHECK(c.actions()[0].kind == Kind::Done);
    CHECK(c.actions()[1].kind == Kind::Move && c.actions()[1].section == 0);
    CHECK(c.actions()[2].kind == Kind::Move && c.actions()[2].section == 2);
    CHECK(c.actions()[3].kind == Kind::Back);
  }
  Kind kind = Kind::Back;
  std::string text;
  uint8_t section = 9;
  CHECK(!c.pending(kind, text, section));
  c.choose();
  CHECK(c.screen() == EditScreen::Saving);
  CHECK(c.pending(kind, text, section) && kind == Kind::Done && text == "B" && section == 1);
}

static void testActionOrderSectionZero() {
  EditController c;
  c.begin(sample()); // A, em Casa
  c.choose();
  CHECK(c.actions().size() == 4);
  if (c.actions().size() == 4) {
    CHECK(c.actions()[0].kind == Kind::Done);
    CHECK(c.actions()[1].kind == Kind::Move && c.actions()[1].section == 1);
    CHECK(c.actions()[2].kind == Kind::Move && c.actions()[2].section == 2);
    CHECK(c.actions()[3].kind == Kind::Back);
  }
}

static void testMoveAndBack() {
  EditController c;
  c.begin(sample());
  c.next();
  c.choose();
  c.next(); c.next(); // Move(2)
  c.choose();
  Kind kind = Kind::Back;
  std::string text;
  uint8_t section = 9;
  CHECK(c.screen() == EditScreen::Saving);
  CHECK(c.pending(kind, text, section) && kind == Kind::Move && text == "B" && section == 2);

  EditController d;
  d.begin(sample());
  d.choose();
  d.next(); d.next(); d.next(); // Back
  CHECK(d.actionSelected() == 3);
  d.next();
  CHECK(d.actionSelected() == 0);
  d.next(); d.next(); d.next();
  d.choose();
  CHECK(d.screen() == EditScreen::List);
}

static void testOutcomes() {
  EditController c;
  c.begin(sample());
  c.choose(); c.choose();
  c.finish(EditOutcome::NotFound, 1000);
  CHECK(c.screen() == EditScreen::Message);
  CHECK(std::string(c.message()) == "Tarefa n\xC3\xA3o encontrada");
  c.tick(3999);
  CHECK(c.screen() == EditScreen::Message);
  c.tick(4000);
  CHECK(c.screen() == EditScreen::List);
  CHECK(c.selected() == 0);

  // A selecao sobrevive a Message.
  EditController k;
  k.begin(sample());
  k.next();
  k.choose(); k.choose();
  k.finish(EditOutcome::NotFound, 0);
  k.tick(3000);
  CHECK(k.screen() == EditScreen::List && k.selected() == 1 && k.selectedText() == "B");

  c.choose(); c.choose();
  c.finish(EditOutcome::Conflict, 10);
  CHECK(std::string(c.message()) == "Conflito no vault: resolva no PC");
  c.tick(10 + 3000);
  CHECK(c.screen() == EditScreen::List);
  c.choose(); c.choose();
  c.finish(EditOutcome::Failed, 20);
  CHECK(std::string(c.message()) == "Sem conex\xC3\xA3o. Tente de novo.");
  c.choose(); // botao durante a mensagem volta a lista
  CHECK(c.screen() == EditScreen::List);

  c.choose(); c.choose();
  c.finish(EditOutcome::Saved, 30);
  CHECK(c.screen() == EditScreen::Exit);
}

static void testBackAndEmpty() {
  EditController c;
  c.begin(sample());
  c.choose();
  c.back();
  CHECK(c.screen() == EditScreen::List);
  c.back();
  CHECK(c.screen() == EditScreen::Exit);

  Snapshot s;
  s.entries.push_back(entry("Feita", 0, true));
  EditController e;
  e.begin(s);
  CHECK(e.screen() == EditScreen::Exit);
  e.begin(Snapshot());
  CHECK(e.screen() == EditScreen::Exit);

  // Saving ignora botoes.
  EditController f;
  f.begin(sample());
  f.choose(); f.choose();
  f.next(); f.choose(); f.back();
  CHECK(f.screen() == EditScreen::Saving);
}

int main() {
  testNavigation();
  testActionsAndSaving();
  testActionOrderSectionZero();
  testMoveAndBack();
  testOutcomes();
  testBackAndEmpty();
  if (failures) {
    std::printf("%d falha(s)\n", failures);
    return 1;
  }
  std::printf("edit_controller_tests: ok\n");
  return 0;
}
