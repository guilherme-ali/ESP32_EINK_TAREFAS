#include "../../src/todo/todo_client.h"
#include <iostream>
using namespace AssistantHost;
using namespace Todo;

static unsigned checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::cerr << "linha " << __LINE__ << ": " #x "\n"; std::abort(); } } while (0)

static Settings configured() {
  Settings s;
  strcpy(s.assistantGatewayUrl, "https://script.google.com/macros/s/test_deployment/exec");
  strcpy(s.assistantGatewayToken, "secret_gateway_token_0123456789abcdef");
  return s;
}
static std::string ok(const std::string &result) { return "{\"version\":1,\"id\":\"@ID@\",\"ok\":true,\"result\":" + result + "}"; }
static std::string fail(const char *code) {
  return std::string("{\"version\":1,\"id\":\"@ID@\",\"ok\":false,\"error\":{\"code\":\"") + code + "\",\"message\":\"m\"}}";
}
static const char *kList = "{\"date\":\"2026-12-04\",\"sections\":[{\"name\":\"Casa\",\"open\":[\"Trocar lampada\"],\"doneToday\":[]},"
  "{\"name\":\"Trabalho\",\"open\":[\"Revisar relatorio\"],\"doneToday\":[\"Comprar pao\"]},{\"name\":\"Mestrado\",\"open\":[],\"doneToday\":[]}],"
  "\"openCount\":2,\"doneTodayCount\":1}";

static Cache previous() {
  Cache c;
  c.list.date = "2026-12-03"; c.list.openCount = 1;
  Entry e; e.text = "Antiga"; c.list.entries.push_back(e);
  c.fetchedAt = 100; c.status = FetchStatus::Ok;
  return c;
}
static std::string idOf(const std::string &request) {
  const size_t p = request.find("\"id\":\"");
  CHECK(p != std::string::npos);
  const size_t b = p + 6;
  return request.substr(b, request.find('"', b) - b);
}

static void ids() {
  CHECK(requestId("todo_done", 0xABCDEF01) == "t_todo_done_abcdef01");
  const std::string id = requestId("todo.list/\"x", 1);
  CHECK(id.size() <= 80 && id == "t_todo_list__x_00000001");
  CHECK(requestId(std::string(200, 'a').c_str(), 2).size() <= 80);
}
static void refresh() {
  Settings s = configured();
  reset(); gatewayBody = ok(kList);
  Cache c = previous();
  CHECK(refreshTodo(s, c, 500) == FetchStatus::Ok);
  CHECK(c.status == FetchStatus::Ok && c.fetchedAt == 500 && c.attemptAt == 500);
  CHECK(c.list.date == "2026-12-04" && c.list.entries.size() == 3 && c.list.openCount == 2 && c.list.doneTodayCount == 1);

  reset(); gatewayBody = fail("FILE_CONFLICTED");
  c = previous();
  CHECK(refreshTodo(s, c, 600) == FetchStatus::Conflict);
  CHECK(c.status == FetchStatus::Conflict && c.fetchedAt == 100 && c.attemptAt == 600);
  CHECK(c.list.entries.size() == 1 && c.list.entries[0].text == "Antiga");

  // Wi-Fi cai no meio do todo_list: a lista anterior continua e o status vira Offline.
  reset(); gatewayFailAll = true;
  c = previous();
  CHECK(refreshTodo(s, c, 700) == FetchStatus::Offline);
  CHECK(c.status == FetchStatus::Offline && c.fetchedAt == 100 && c.attemptAt == 700);
  CHECK(c.list.entries.size() == 1 && c.list.entries[0].text == "Antiga" && c.list.date == "2026-12-03");

  // Envelope ok, mas result invalido: Offline com a lista intacta.
  reset(); gatewayBody = ok("{\"date\":5}");
  c = previous();
  CHECK(refreshTodo(s, c, 800) == FetchStatus::Offline);
  CHECK(c.fetchedAt == 100 && c.attemptAt == 800 && c.list.entries.size() == 1);

  // Sem configuracao: nenhum pedido sai.
  reset(); Settings empty; c = previous();
  CHECK(refreshTodo(empty, c, 900) == FetchStatus::Offline && requests.empty());
}
static void retry() {
  Settings s = configured();
  reset();
  gatewayBodies.push_back(fail("REMOTE_UNCERTAIN"));
  gatewayBodies.push_back(ok(kList));
  Cache c = previous();
  CHECK(refreshTodo(s, c, 500) == FetchStatus::Ok);
  std::vector<std::string> posts;
  for (const auto &r : requests) if (r.compare(0, 5, "POST ") == 0) posts.push_back(r);
  CHECK(posts.size() == 2 && idOf(posts[0]) == idOf(posts[1]) && posts[0] == posts[1]);
  CHECK(idOf(posts[0]).compare(0, 12, "t_todo_list_") == 0);

  reset();
  gatewayBodies.push_back(fail("OUTCOME_UNKNOWN"));
  gatewayBodies.push_back(fail("OUTCOME_UNKNOWN"));
  gatewayBodies.push_back(ok(kList));
  c = previous();
  CHECK(refreshTodo(s, c, 500) == FetchStatus::Offline); // so uma repeticao
  posts.clear();
  for (const auto &r : requests) if (r.compare(0, 5, "POST ") == 0) posts.push_back(r);
  CHECK(posts.size() == 2);
}
static EditOutcome done(const std::string &body, const char *text = "X") {
  reset(); gatewayBody = body;
  return doneTask(configured(), text);
}
static void doneCases() {
  CHECK(done(ok("{\"done\":[],\"notFound\":[\"X\"],\"ambiguous\":[],\"commit\":\"abc\"}")) == EditOutcome::NotFound);
  CHECK(done(ok("{\"done\":[],\"notFound\":[],\"ambiguous\":[\"X\"]}")) == EditOutcome::NotFound);
  CHECK(done(ok("{\"done\":[\"X\"],\"notFound\":[],\"ambiguous\":[]}")) == EditOutcome::Saved);
  // O gateway devolve o texto do arquivo, que pode diferir do enviado.
  CHECK(done(ok("{\"done\":[\"x normalized differently\"],\"notFound\":[],\"ambiguous\":[]}")) == EditOutcome::Saved);
  CHECK(done(ok("{\"commit\":\"abc\",\"reconciled\":true}")) == EditOutcome::Saved);
  CHECK(done(ok("{\"done\":[],\"notFound\":[],\"ambiguous\":[]}")) == EditOutcome::Failed);
  CHECK(done(ok("{}")) == EditOutcome::Failed);
  CHECK(done(fail("FILE_CONFLICTED")) == EditOutcome::Conflict);
  CHECK(done(fail("UNAUTHORIZED")) == EditOutcome::Failed);
  // Argumentos enviados: items com um texto.
  done(ok("{\"done\":[\"Comprar pao\"]}"), "Comprar pao");
  bool seen = false;
  for (const auto &r : requests) if (r.compare(0, 5, "POST ") == 0) {
    seen = r.find("todo_done") != std::string::npos && r.find("Comprar pao") != std::string::npos; }
  CHECK(seen);
  reset(); gatewayFailAll = true;
  CHECK(doneTask(configured(), "X") == EditOutcome::Failed);
}
static EditOutcome moveCase(const std::string &body, const char *section = "Trabalho") {
  reset(); gatewayBody = body;
  return moveTask(configured(), "Revisar relatorio", section);
}
static void moveCases() {
  CHECK(moveCase(ok("{\"moved\":{\"item\":\"Revisar relatorio\",\"from\":\"Casa\",\"to\":\"Trabalho\"},\"notFound\":[],\"ambiguous\":[],\"alreadyThere\":[]}")) == EditOutcome::Saved);
  CHECK(moveCase(ok("{\"moved\":null,\"notFound\":[],\"ambiguous\":[],\"alreadyThere\":[\"Revisar relatorio\"]}")) == EditOutcome::Saved);
  CHECK(moveCase(ok("{\"commit\":\"abc\",\"reconciled\":true}")) == EditOutcome::Saved);
  CHECK(moveCase(ok("{\"moved\":null,\"notFound\":[\"Revisar relatorio\"],\"ambiguous\":[],\"alreadyThere\":[]}")) == EditOutcome::NotFound);
  CHECK(moveCase(ok("{\"moved\":null,\"notFound\":[],\"ambiguous\":[\"a\"],\"alreadyThere\":[]}")) == EditOutcome::NotFound);
  CHECK(moveCase(ok("{\"moved\":null,\"notFound\":[],\"ambiguous\":[],\"alreadyThere\":[]}")) == EditOutcome::Failed);
  CHECK(moveCase(fail("FILE_CONFLICTED")) == EditOutcome::Conflict);
  CHECK(moveCase(fail("INTERNAL")) == EditOutcome::Failed);
  CHECK(moveCase(ok("{}"), "Outra") == EditOutcome::Failed && requests.empty());
  moveCase(ok("{\"moved\":{}}"), "Mestrado");
  bool seen = false;
  for (const auto &r : requests) if (r.compare(0, 5, "POST ") == 0) {
    seen = r.find("todo_move") != std::string::npos && r.find("Mestrado") != std::string::npos; }
  CHECK(seen);
}

int main() {
  ids(); refresh(); retry(); doneCases(); moveCases();
  std::cout << "todo_client: " << checks << " verificacoes OK\n";
  return 0;
}
