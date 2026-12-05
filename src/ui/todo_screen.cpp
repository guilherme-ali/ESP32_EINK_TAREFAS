#include "todo_screen.h"
#include <math.h>
#include <stdio.h>

namespace {
const char *const kDays[7] = {"dom", "seg", "ter", "qua", "qui", "sex", "sáb"};
const char *const kMonths[12] = {"jan", "fev", "mar", "abr", "mai", "jun",
                                 "jul", "ago", "set", "out", "nov", "dez"};

int weekday(int year, int month, int day) { // Sakamoto, 0 = domingo
  static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (month < 3) year -= 1;
  return (year + year / 4 - year / 100 + year / 400 + t[month - 1] + day) % 7;
}

std::string dateText(const RtcDateTime &now) {
  if (now.month < 1 || now.month > 12 || now.day < 1 || now.day > 31) return std::string();
  char buf[32];
  snprintf(buf, sizeof(buf), "%s, %d %s", kDays[weekday(now.year, now.month, now.day)], (int)now.day,
           kMonths[now.month - 1]);
  return buf;
}
} // namespace

std::string fitText(const char *text, const Font &font, int maxWidth) {
  std::string out;
  if (!text) return out;
  if (Canvas::textWidth(text, font) <= maxWidth) {
    for (const char *p = text; *p; ++p)
      if (*p != '\r' && *p != '\n') out += *p;
    return out;
  }
  const int ellipsis = Canvas::textWidth("...", font);
  int width = 0;
  const char *p = text;
  while (*p) {
    const char *start = p;
    if (*p == '\r' || *p == '\n') {
      ++p;
      continue;
    }
    const uint16_t cp = Canvas::nextUtf8(p);
    const int w = Canvas::charWidth(cp, font);
    if (width + w + ellipsis > maxWidth) break;
    out.append(start, p - start);
    width += w;
  }
  out += "...";
  return out;
}

TodoView buildTodoView(const ScreenInputs &in) {
  TodoView view;
  const Todo::Cache *cache = in.configured ? in.cache : nullptr;
  const Todo::FetchStatus status = in.cache ? in.cache->status : Todo::FetchStatus::Never;

  if (in.timeValid) view.dateText = dateText(in.now);
  char buf[48];
  if (status == Todo::FetchStatus::Conflict) {
    view.statusText = "conflito";
  } else if (status == Todo::FetchStatus::Offline) {
    view.statusText = "offline";
  } else if (in.staleLowBattery) {
    view.statusText = "bat. baixa";
  } else if (in.timeValid) {
    snprintf(buf, sizeof(buf), "atualiz. %02d:%02d", (int)in.now.hour, (int)in.now.minute);
    view.statusText = buf;
  } else {
    view.statusText = "--:--";
  }

  if (!in.configured) {
    view.emptyText = "Configure Wi-Fi e gateway: segure PWR para o menu";
  } else if (!cache || status == Todo::FetchStatus::Never ||
             (cache->fetchedAt == 0 && cache->list.entries.empty())) {
    view.emptyText = "Sem lista ainda: BOOT atualiza";
  } else if (cache->list.entries.empty()) {
    view.emptyText = "Nada pendente hoje";
  }

  if (cache && status != Todo::FetchStatus::Never) {
    std::vector<const Todo::Entry *> ordered;
    const std::vector<Todo::Entry> &entries = cache->list.entries;
    for (size_t i = 0; i < entries.size(); ++i)
      if (!entries[i].done) ordered.push_back(&entries[i]);
    for (size_t i = 0; i < entries.size(); ++i)
      if (entries[i].done) ordered.push_back(&entries[i]);
    const size_t shown = ordered.size() > (size_t)kRows ? (size_t)kRows - 1 : ordered.size();
    for (size_t i = 0; i < shown; ++i) {
      TodoRow row;
      row.text = fitText(ordered[i]->text.c_str(), FONT_BODY, kTextMaxW);
      row.kind = ordered[i]->done ? TodoRow::Kind::Done : TodoRow::Kind::Open;
      view.rows.push_back(row);
    }
    if (ordered.size() > (size_t)kRows) {
      TodoRow more;
      snprintf(buf, sizeof(buf), "+%d tarefas", (int)(ordered.size() - shown));
      more.text = buf;
      more.kind = TodoRow::Kind::More;
      view.rows.push_back(more);
    }
  }

  if (in.showClimate && in.hasClimate) {
    snprintf(buf, sizeof(buf), "%.1f", (double)in.tempC);
    std::string temp = buf;
    for (size_t i = 0; i < temp.size(); ++i)
      if (temp[i] == '.') temp[i] = ',';
    snprintf(buf, sizeof(buf), "%s°C · %ld%%", temp.c_str(), lroundf(in.humidity));
    view.footerLeft = buf;
  }

  if (in.cache) {
    const Todo::Snapshot &list = in.cache->list;
    snprintf(buf, sizeof(buf), "%d/%d", list.doneTodayCount, list.openCount + list.doneTodayCount);
    view.footerRight = buf;
    if (in.batteryPercent >= 0) {
      snprintf(buf, sizeof(buf), " · %d%%", in.batteryPercent);
      view.footerRight += buf;
    }
  }
  return view;
}

void drawTodoScreen(Canvas &canvas, const TodoView &view) {
  canvas.clear();
  const int dateW = Canvas::textWidth(view.dateText.c_str(), FONT_EMPHASIS);
  canvas.drawText(10, 10, view.dateText.c_str(), EPD_BLACK, FONT_EMPHASIS);
  const std::string status = fitText(view.statusText.c_str(), FONT_BODY, 180 - dateW - 6);
  canvas.drawText(190 - Canvas::textWidth(status.c_str(), FONT_BODY), 10, status.c_str(), EPD_BLACK, FONT_BODY);
  canvas.drawFastHLine(10, 32, 180, EPD_BLACK);

  for (size_t i = 0; i < view.rows.size() && i < (size_t)kRows; ++i) {
    const TodoRow &row = view.rows[i];
    const int y = kListTop + (int)i * kRowStep;
    if (row.kind != TodoRow::Kind::More) {
      canvas.drawRect(10, y + 4, 9, 9, EPD_BLACK);
      if (row.kind == TodoRow::Kind::Done) canvas.fillRect(10, y + 4, 9, 9, EPD_BLACK);
    }
    canvas.drawText(kTextX, y + 2, row.text.c_str(), EPD_BLACK, FONT_BODY);
    if (row.kind == TodoRow::Kind::Done)
      canvas.drawFastHLine(kTextX, y + 9, Canvas::textWidth(row.text.c_str(), FONT_BODY), EPD_BLACK);
  }

  if (!view.emptyText.empty()) {
    int total = 0;
    canvas.drawWrappedText(10, 0, view.emptyText.c_str(), EPD_BLACK, FONT_BODY, 180, kRowStep, 1000, 0, &total);
    const int lines = total < 1 ? 1 : (total > 3 ? 3 : total);
    const int top = kListTop + (kRows * kRowStep - lines * kRowStep) / 2;
    canvas.drawWrappedText(10, top, view.emptyText.c_str(), EPD_BLACK, FONT_BODY, 180, kRowStep, 0, 3);
  }

  canvas.drawFastHLine(10, 178, 180, EPD_BLACK);
  canvas.drawText(10, 181, view.footerLeft.c_str(), EPD_BLACK, FONT_BODY);
  canvas.drawText(190 - Canvas::textWidth(view.footerRight.c_str(), FONT_BODY), 181, view.footerRight.c_str(),
                  EPD_BLACK, FONT_BODY);
}
