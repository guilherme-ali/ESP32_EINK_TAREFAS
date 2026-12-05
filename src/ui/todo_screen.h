#pragma once
#include "../board/rtc.h"
#include "../todo/todo_store.h"
#include "canvas.h"
#include <stdint.h>
#include <string>
#include <vector>

// Tela de tarefas: monta um TodoView a partir do cache + relogio/bateria/clima
// e desenha so no framebuffer (quem chama faz displayPart/display).

constexpr int kListTop = 36;
constexpr int kRowStep = 20;
constexpr int kRows = 7;
constexpr int kTextX = 24;
constexpr int kTextMaxW = 166;

struct TodoRow {
  enum class Kind : uint8_t { Open, Done, More };
  std::string text;
  Kind kind;
};

struct TodoView {
  std::string dateText, statusText, emptyText, footerLeft, footerRight;
  std::vector<TodoRow> rows;
};

struct ScreenInputs {
  const Todo::Cache *cache;
  RtcDateTime now;
  bool timeValid;
  bool configured;
  int batteryPercent; // < 0 = desconhecida
  bool staleLowBattery; // busca vencida pulada por bateria baixa: so em memoria, mostra "bat. baixa"
  bool showClimate;
  bool hasClimate;
  float tempC;
  float humidity;
};

TodoView buildTodoView(const ScreenInputs &in);

// Corta em fronteira de code point e acrescenta "..." so quando o texto
// passa de maxWidth (medido com Canvas::textWidth, o mesmo de drawText).
std::string fitText(const char *text, const Font &font, int maxWidth);

void drawTodoScreen(Canvas &canvas, const TodoView &view);
