#include "../../src/ui/todo_screen.h"
#include "esp_heap_caps.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define CHECK(value) do { if (!(value)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #value); std::abort(); } } while (0)

uint32_t millis() { return 0; }
void vTaskDelay(TickType_t) {}
void *heap_caps_malloc(size_t size, uint32_t) { return std::calloc(size, 1); }
void heap_caps_free(void *ptr) { std::free(ptr); }
esp_err_t gpio_config(const gpio_config_t *) { return ESP_OK; }
esp_err_t gpio_set_level(gpio_num_t, uint32_t) { return ESP_OK; }
int gpio_get_level(gpio_num_t) { return 0; }
esp_err_t spi_bus_initialize(spi_host_device_t, const spi_bus_config_t *, int) { return ESP_OK; }
esp_err_t spi_bus_add_device(spi_host_device_t, const spi_device_interface_config_t *, spi_device_handle_t *d) {
  *d = reinterpret_cast<spi_device_handle_t>(1);
  return ESP_OK;
}
esp_err_t spi_bus_free(spi_host_device_t) { return ESP_OK; }
esp_err_t spi_device_polling_transmit(spi_device_handle_t, spi_transaction_t *) { return ESP_OK; }

namespace {
const EPaperPins pins = {1, 2, 3, 4, 5, 6, 0};

Todo::Cache makeCache(int entries, int doneCount = 0) {
  Todo::Cache cache;
  cache.status = Todo::FetchStatus::Ok;
  cache.fetchedAt = 1;
  for (int i = 0; i < entries; ++i) {
    Todo::Entry e;
    e.text = "Trocar lâmpada " + std::to_string(i);
    e.section = 0;
    e.done = i >= entries - doneCount;
    cache.list.entries.push_back(e);
    if (e.done) ++cache.list.doneTodayCount; else ++cache.list.openCount;
  }
  return cache;
}

ScreenInputs inputs(const Todo::Cache *cache) {
  ScreenInputs in;
  in.cache = cache;
  in.now = RtcDateTime{2026, 12, 4, 14, 5, 0};
  in.timeValid = true;
  in.configured = true;
  in.batteryPercent = 82;
  in.staleLowBattery = false;
  in.showClimate = false;
  in.hasClimate = false;
  in.tempC = 0;
  in.humidity = 0;
  return in;
}

bool black(EPaperDisplay &epd, int x, int y) { return !(epd.buffer()[y * 25 + x / 8] & (0x80 >> (x % 8))); }

void rows() {
  Todo::Cache c8 = makeCache(8);
  TodoView v = buildTodoView(inputs(&c8));
  CHECK(v.rows.size() == 7);
  CHECK(v.rows[6].kind == TodoRow::Kind::More && v.rows[6].text == "+2 tarefas");
  CHECK(v.rows[5].kind == TodoRow::Kind::Open);
  Todo::Cache c7 = makeCache(7);
  v = buildTodoView(inputs(&c7));
  CHECK(v.rows.size() == 7 && v.rows[6].kind == TodoRow::Kind::Open);
  CHECK(v.emptyText.empty());

  Todo::Cache mixed = makeCache(0);
  Todo::Entry done; done.text = "Comprar pão"; done.section = 0; done.done = true;
  Todo::Entry open; open.text = "Revisar relatório"; open.section = 1; open.done = false;
  mixed.list.entries.push_back(done);
  mixed.list.entries.push_back(open);
  v = buildTodoView(inputs(&mixed));
  CHECK(v.rows.size() == 2 && v.rows[0].kind == TodoRow::Kind::Open && v.rows[0].text == "Revisar relatório");
  CHECK(v.rows[1].kind == TodoRow::Kind::Done);
}

bool wellFormed(const std::string &s) {
  const char *p = s.c_str();
  while (*p) {
    unsigned char c = (unsigned char)*p;
    int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
    if (n < 0) return false;
    ++p;
    for (int i = 0; i < n; ++i, ++p)
      if (((unsigned char)*p & 0xC0) != 0x80) return false;
  }
  return true;
}

void fit() {
  const char *shortText = "Comprar pão";
  CHECK(fitText(shortText, FONT_BODY, kTextMaxW) == shortText);
  std::string longText = "Revisar relatório trimestral com toda a equipe e enviar para aprovação final";
  std::string r = fitText(longText.c_str(), FONT_BODY, kTextMaxW);
  CHECK(Canvas::textWidth(r.c_str(), FONT_BODY) <= kTextMaxW);
  CHECK(r.size() > 3 && r.compare(r.size() - 3, 3, "...") == 0);
  for (const char *text : {"Café ☕ com Ana e o resto da conversa que passa do limite de largura",
                           "Café 😀 com Ana e o resto da conversa que passa do limite de largura",
                           "😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀😀"}) {
    r = fitText(text, FONT_BODY, kTextMaxW);
    CHECK(wellFormed(r));
    CHECK(Canvas::textWidth(r.c_str(), FONT_BODY) <= kTextMaxW);
    CHECK(r.compare(r.size() - 3, 3, "...") == 0);
  }
}

void status() {
  Todo::Cache c = makeCache(1);
  ScreenInputs in = inputs(&c);
  c.status = Todo::FetchStatus::Conflict;
  CHECK(buildTodoView(in).statusText == "conflito");
  c.status = Todo::FetchStatus::Offline;
  CHECK(buildTodoView(in).statusText == "offline");
  c.status = Todo::FetchStatus::Ok;
  CHECK(buildTodoView(in).statusText == "atualiz. 14:05");
  // Lista velha com bateria baixa: so em memoria; conflito e offline tem prioridade.
  in.staleLowBattery = true;
  CHECK(buildTodoView(in).statusText == "bat. baixa");
  c.status = Todo::FetchStatus::Offline;
  CHECK(buildTodoView(in).statusText == "offline");
  c.status = Todo::FetchStatus::Conflict;
  CHECK(buildTodoView(in).statusText == "conflito");
  c.status = Todo::FetchStatus::Ok;
  in.timeValid = false;
  CHECK(buildTodoView(in).statusText == "bat. baixa");
  in.staleLowBattery = false;
  TodoView v = buildTodoView(in);
  CHECK(v.statusText == "--:--" && v.dateText.empty());
  in = inputs(nullptr);
  v = buildTodoView(in);
  CHECK(v.rows.empty() && v.footerRight.empty() && v.emptyText == "Sem lista ainda: BOOT atualiza");
}

void keepsListWhenOffline() {
  const Todo::FetchStatus statuses[2] = {Todo::FetchStatus::Offline, Todo::FetchStatus::Conflict};
  const char *texts[2] = {"offline", "conflito"};
  for (int k = 0; k < 2; ++k) {
    Todo::Cache c = makeCache(3, 1);
    c.status = statuses[k];
    TodoView v = buildTodoView(inputs(&c));
    CHECK(v.rows.size() == 3 && v.emptyText.empty() && v.statusText == texts[k]);
    CHECK(v.rows[0].text == "Trocar lâmpada 0" && v.rows[2].kind == TodoRow::Kind::Done);
  }
  Todo::Cache first = makeCache(0);
  first.status = Todo::FetchStatus::Offline;
  first.fetchedAt = 0;
  CHECK(buildTodoView(inputs(&first)).emptyText == "Sem lista ainda: BOOT atualiza");
}

void unsyncedFetchKeepsRows() {
  Todo::Cache c = makeCache(2);
  c.fetchedAt = 0;
  TodoView v = buildTodoView(inputs(&c));
  CHECK(v.rows.size() == 2 && v.emptyText.empty());
}

void headerFits() {
  static const char *const days[7] = {"dom", "seg", "ter", "qua", "qui", "sex", "sáb"};
  static const char *const months[12] = {"jan", "fev", "mar", "abr", "mai", "jun",
                                         "jul", "ago", "set", "out", "nov", "dez"};
  int worstDate = 0, worstStatus = 0;
  std::string worstDateText, worstStatusText;
  for (int d = 0; d < 7; ++d) for (int day = 1; day <= 31; ++day) for (int m = 0; m < 12; ++m) {
    std::string s = std::string(days[d]) + ", " + std::to_string(day) + " " + months[m];
    int w = Canvas::textWidth(s.c_str(), FONT_EMPHASIS);
    if (w > worstDate) { worstDate = w; worstDateText = s; }
  }
  for (const char *s : {"conflito", "offline", "bat. baixa"}) {
    int w = Canvas::textWidth(s, FONT_BODY);
    if (w > worstStatus) { worstStatus = w; worstStatusText = s; }
  }
  for (int h = 0; h < 24; ++h) for (int mi = 0; mi < 60; ++mi) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "atualiz. %02d:%02d", h, mi);
    int w = Canvas::textWidth(buf, FONT_BODY);
    if (w > worstStatus) { worstStatus = w; worstStatusText = buf; }
  }
  std::printf("pior data '%s' = %d px; pior status '%s' = %d px; folga = %d\n", worstDateText.c_str(),
              worstDate, worstStatusText.c_str(), worstStatus, 180 - worstDate - 6 - worstStatus);
  CHECK(worstDate + 6 + worstStatus <= 180);
}

void date() {
  Todo::Cache c = makeCache(1);
  ScreenInputs in = inputs(&c);
  CHECK(buildTodoView(in).dateText == "sex, 4 dez");
  in.now.day = 5;
  CHECK(buildTodoView(in).dateText == "sáb, 5 dez");
}

void footer() {
  Todo::Cache c = makeCache(5, 1);
  c.list.openCount = 4;
  c.list.doneTodayCount = 1;
  ScreenInputs in = inputs(&c);
  in.showClimate = true;
  in.hasClimate = true;
  in.tempC = 23.46f;
  in.humidity = 57.6f;
  TodoView v = buildTodoView(in);
  CHECK(v.footerLeft == "23,5°C · 58%");
  CHECK(v.footerRight == "1/5 · 82%");
  in.batteryPercent = -1;
  CHECK(buildTodoView(in).footerRight == "1/5");
  in.hasClimate = false;
  CHECK(buildTodoView(in).footerLeft.empty());
}

void empty() {
  Todo::Cache c = makeCache(0);
  ScreenInputs in = inputs(&c);
  CHECK(buildTodoView(in).emptyText == "Nada pendente hoje");
  c.status = Todo::FetchStatus::Never;
  CHECK(buildTodoView(in).emptyText == "Sem lista ainda: BOOT atualiza");
  Todo::Cache full = makeCache(3);
  in = inputs(&full);
  in.configured = false;
  TodoView v = buildTodoView(in);
  CHECK(v.emptyText == "Configure Wi-Fi e gateway: segure PWR para o menu" && v.rows.empty());
}

void pixels() {
  EPaperDisplay epd(200, 200, pins);
  Canvas canvas(epd);
  CHECK(epd.init());
  Todo::Cache c = makeCache(3, 1); // 2 abertas, 1 feita
  drawTodoScreen(canvas, buildTodoView(inputs(&c)));
  int doneY = kListTop + 2 * kRowStep, openY = kListTop;
  CHECK(black(epd, 14, doneY + 8) && black(epd, 30, doneY + 9));
  CHECK(!black(epd, 14, openY + 8));
  CHECK(black(epd, 10, 32) && black(epd, 10, 178));
  bool ink = false;
  Todo::Cache none = makeCache(0);
  drawTodoScreen(canvas, buildTodoView(inputs(&none)));
  ink = false;
  for (int y = 90; y < 130; ++y) for (int x = 0; x < 200; ++x) ink = ink || black(epd, x, y);
  CHECK(ink);
  ScreenInputs unconf = inputs(&none);
  unconf.configured = false;
  drawTodoScreen(canvas, buildTodoView(unconf));
  ink = false;
  for (int y = 90; y < 130; ++y) for (int x = 0; x < 200; ++x) ink = ink || black(epd, x, y);
  CHECK(ink);
}
} // namespace

// Larguras de texto do modo de edicao contra o limite de desenho (largura util 180 px).
void editStrings() {
  const char *hints[] = {"PWR próxima · BOOT escolher", "em Casa", "em Trabalho", "em Mestrado"};
  for (const char *h : hints) {
    int w = Canvas::textWidth(h, FONT_BODY);
    std::printf("edicao dica '%s' = %d px (limite 180)\n", h, w);
    CHECK(w <= 180);
  }
  // Mensagens e "Salvando..." quebram em linhas de 180 px (drawWrappedText); a palavra mais longa cabe.
  const char *msgs[] = {"Salvando...", "Tarefa não encontrada", "Conflito no vault: resolva no PC",
                        "Sem conexão. Tente de novo."};
  for (const char *m : msgs) std::printf("edicao mensagem '%s' = %d px\n", m, Canvas::textWidth(m, FONT_BODY));
  const char *words[] = {"Salvando...", "encontrada", "Conflito", "resolva", "conexão."};
  for (const char *w : words) CHECK(Canvas::textWidth(w, FONT_BODY) <= 180);
  // Rotulos de acao na pilula (150 px).
  const char *labels[] = {"Concluir", "Mover para Casa", "Mover para Trabalho", "Mover para Mestrado", "Voltar"};
  for (const char *l : labels) {
    int w = Canvas::textWidth(l, FONT_BODY);
    std::printf("edicao acao '%s' = %d px (limite 150)\n", l, w);
    CHECK(w <= 150);
  }
  CHECK(Canvas::textWidth("Editar tarefas", FONT_EMPHASIS) <= 180);
}

int main() {
  editStrings();
  rows();
  fit();
  status();
  date();
  keepsListWhenOffline();
  unsyncedFetchKeepsRows();
  headerFits();
  footer();
  empty();
  pixels();
  std::puts("todo_screen OK");
}
