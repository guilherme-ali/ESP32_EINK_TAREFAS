#include "screens.h"

namespace Screens {

namespace {
constexpr int kMarginX = 10;
constexpr int kContentW = 200 - 2 * kMarginX;
constexpr int kHeaderY = 10;
constexpr int kHeaderRuleY = 32;
constexpr int kFooterHlineY = 178;
constexpr int kFooterTextY = 181;

void drawHeader(Canvas &canvas, const char *title) {
  canvas.drawText(kMarginX, kHeaderY, title, EPD_BLACK, FONT_EMPHASIS);
  canvas.drawFastHLine(kMarginX, kHeaderRuleY, kContentW, EPD_BLACK);
}

void drawFooter(Canvas &canvas, const char *hint) {
  canvas.drawFastHLine(kMarginX, kFooterHlineY, kContentW, EPD_BLACK);
  if (hint) canvas.drawText(kMarginX, kFooterTextY, hint, EPD_BLACK, FONT_BODY);
}

void centerText(Canvas &canvas, int y, const char *text, uint8_t color, const Font &font) {
  int w = Canvas::textWidth(text, font);
  canvas.drawText((200 - w) / 2, y, text, color, font);
}

// Uma linha limitada a 180px, sem buffer de texto nem quebra invadindo a dica.
void voiceLine(Canvas &canvas, int y, const char *text, const Font &font) {
  if (!text) return;
  const char *end = text;
  int width = 0;
  while (*end && *end != '\r' && *end != '\n') {
    const char *next = end;
    const int advance = Canvas::charWidth(Canvas::nextUtf8(next), font);
    if (width + advance > kContentW) break;
    width += advance;
    end = next;
  }
  int x = (200 - width) / 2;
  while (text < end) {
    const uint16_t cp = Canvas::nextUtf8(text);
    canvas.drawChar(x, y, cp, EPD_BLACK, font);
    x += Canvas::charWidth(cp, font);
  }
}

// Sakamoto - dia da semana sem precisar de RTC com registrador proprio.
int dayOfWeek(int y, int m, int d) {
  static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) y -= 1;
  return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7; // 0=domingo
}

const char *kWeekdays[] = {"domingo",   "segunda-feira", "terca-feira", "quarta-feira",
                            "quinta-feira", "sexta-feira", "sabado"};
const char *kMonths[] = {"janeiro",   "fevereiro", "marco",    "abril",   "maio",     "junho",
                          "julho",     "agosto",    "setembro", "outubro", "novembro", "dezembro"};

void formatFullDate(const RtcDateTime &now, char *out, size_t outLen) {
  int dow = dayOfWeek(now.year, now.month, now.day);
  snprintf(out, outLen, "%s, %u de %s", kWeekdays[dow], now.day, kMonths[now.month - 1]);
}
} // namespace

void paintVoiceState(Canvas &canvas, const char *title, const char *hint, bool listening) {
  canvas.clear(EPD_WHITE);
  if (listening) {
    // Microfone vetorial estatico, sem fonte de simbolos/emoji ou animacao.
    canvas.drawRoundRect(89, 38, 22, 34, 10, EPD_BLACK);
    canvas.drawRoundRect(90, 39, 20, 32, 9, EPD_BLACK);
    canvas.drawLine(82, 59, 82, 68, EPD_BLACK);
    canvas.drawLine(82, 68, 89, 79, EPD_BLACK);
    canvas.drawLine(89, 79, 111, 79, EPD_BLACK);
    canvas.drawLine(111, 79, 118, 68, EPD_BLACK);
    canvas.drawLine(118, 68, 118, 59, EPD_BLACK);
    canvas.drawFastVLine(100, 79, 10, EPD_BLACK);
    canvas.drawFastHLine(91, 89, 19, EPD_BLACK);
  } else {
    canvas.fillCircle(82, 64, 3, EPD_BLACK);
    canvas.fillCircle(100, 64, 3, EPD_BLACK);
    canvas.fillCircle(118, 64, 3, EPD_BLACK);
  }
  voiceLine(canvas, 104, title, FONT_CLOCK);
  voiceLine(canvas, 157, hint, FONT_BODY);
}

void drawHome(Canvas &canvas, EPaperDisplay &epd, const RtcDateTime &now, bool timeValid,
              int batteryPercent, bool showTempHumidity, bool hasTempHumidity, float tempC,
              float humidity) {
  canvas.clear(EPD_WHITE);

  char clock[8];
  snprintf(clock, sizeof(clock), timeValid ? "%02u:%02u" : "--:--", now.hour, now.minute);
  centerText(canvas, 16, clock, EPD_BLACK, FONT_CLOCK);

  if (timeValid) {
    char dateLine[40];
    formatFullDate(now, dateLine, sizeof(dateLine));
    centerText(canvas, 64, dateLine, EPD_BLACK, FONT_BODY);
  }

  canvas.drawFastHLine(kMarginX, 84, kContentW, EPD_BLACK);

  int y = 98;
  char line[40];
  snprintf(line, sizeof(line), "bateria: %d%%", batteryPercent);
  canvas.drawText(kMarginX + 4, y, line, EPD_BLACK, FONT_BODY);
  y += 18;

  if (showTempHumidity && hasTempHumidity) {
    snprintf(line, sizeof(line), "%.1fC  %.0f%% umidade", tempC, humidity);
    canvas.drawText(kMarginX + 4, y, line, EPD_BLACK, FONT_BODY);
  }

  drawFooter(canvas, "PWR menu");
  epd.displayPart();
}

void drawText(Canvas &canvas, EPaperDisplay &epd, const char *title, const char *body,
              const char *footerHint) {
  canvas.clear(EPD_WHITE);
  drawHeader(canvas, title);
  canvas.drawWrappedText(kMarginX, 42, body, EPD_BLACK, FONT_BODY, kContentW, 18);
  drawFooter(canvas, footerHint);
  epd.displayPart();
}

void drawAbout(Canvas &canvas, EPaperDisplay &epd) {
  canvas.clear(EPD_WHITE);
  drawHeader(canvas, "sobre");
  canvas.drawText(kMarginX + 4, 44, "Painel de Tarefas", EPD_BLACK, FONT_BODY);
  canvas.drawText(kMarginX + 4, 68, "assistente por voz", EPD_BLACK, FONT_BODY);
  drawFooter(canvas, "PWR volta");
  epd.displayPart();
}

void drawState(Canvas &canvas, EPaperDisplay &epd, StateIcon icon, const char *label,
               const char *detail, int value, int maxValue) {
  canvas.clear(EPD_WHITE);

  constexpr int kIconCx = 100;
  constexpr int kIconCy = 66;
  if (icon == StateIcon::Activity) {
    canvas.fillCircle(kIconCx - 22, kIconCy, 5, EPD_BLACK);
    canvas.fillCircle(kIconCx, kIconCy, 5, EPD_BLACK);
    canvas.fillCircle(kIconCx + 22, kIconCy, 5, EPD_BLACK);
  } else { // Wifi
    canvas.fillCircle(kIconCx, kIconCy + 14, 4, EPD_BLACK);
    canvas.drawArcTopHalf(kIconCx, kIconCy + 14, 14, EPD_BLACK);
    canvas.drawArcTopHalf(kIconCx, kIconCy + 14, 24, EPD_BLACK);
    canvas.drawArcTopHalf(kIconCx, kIconCy + 14, 34, EPD_BLACK);
  }

  centerText(canvas, 110, label, EPD_BLACK, FONT_EMPHASIS);

  if (detail && detail[0]) {
    canvas.drawWrappedText(kMarginX, 132, detail, EPD_BLACK, FONT_BODY, kContentW, 18);
  }

  if (maxValue > 0) {
    int barW = 160;
    int barY = 158;
    canvas.drawProgressBar((200 - barW) / 2, barY, barW, 14, value, maxValue, EPD_BLACK);
    char counter[16];
    snprintf(counter, sizeof(counter), "%d / %d", value, maxValue);
    centerText(canvas, barY + 22, counter, EPD_BLACK, FONT_BODY);
  }

  epd.displayPart();
}

} // namespace Screens
