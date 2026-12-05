#include "../../src/todo/todo_job.h"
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

static std::string lastPost() {
  std::string out;
  for (const auto &r : requests) if (r.compare(0, 5, "POST ") == 0) out = r;
  return out;
}
static unsigned countTool(const char *tool) {
  unsigned n = 0;
  const std::string needle = std::string("\"tool\":\"") + tool + "\"";
  for (const auto &r : requests) if (r.compare(0, 5, "POST ") == 0 && r.find(needle) != std::string::npos) ++n;
  return n;
}

static void ids() {
  CHECK(gatewayConfigured(configured()) && !gatewayConfigured(Settings()));
  Settings shortToken = configured(); shortToken.assistantGatewayToken[31] = 0;
  CHECK(!gatewayConfigured(shortToken));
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
  CHECK(lastPost().find("\"tool\":\"todo_done\"") != std::string::npos);
  CHECK(lastPost().find("\"args\":{\"items\":[\"Comprar pao\"]}") != std::string::npos);
  done(ok("{\"done\":[\"x\"]}"), "Tarefa \"q\" \\ fim");
  CHECK(lastPost().find("\"args\":{\"items\":[\"Tarefa \\\"q\\\" \\\\ fim\"]}") != std::string::npos);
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
  CHECK(lastPost().find("\"tool\":\"todo_move\"") != std::string::npos);
  CHECK(lastPost().find("\"args\":{\"item\":\"Revisar relatorio\",\"section\":\"Mestrado\"}") != std::string::npos);
  reset(); gatewayBody = ok("{\"moved\":{}}");
  moveTask(configured(), "A \"b\" \\", "Casa");
  CHECK(lastPost().find("\"args\":{\"item\":\"A \\\"b\\\" \\\\\",\"section\":\"Casa\"}") != std::string::npos);
}

static bool connectOk() { return true; }
static bool connectFail() { return false; }
static bool waitTake(TodoJob &job, EditOutcome &o, Cache &c) {
  for (int i = 0; i < 3000; ++i) { if (job.take(o, c)) return true; sleep(2); }
  return false;
}
static std::atomic<bool> holdConnect{false}, connectEntered{false};
// IDF 4.4: uma espera sem prazo dentro do connect aparece como eSuspended no eTaskGetState.
static bool connectBlockedLooksSuspended() {
  setCurrentTaskState(eSuspended);
  connectEntered = true;
  while (holdConnect.load()) sleep(1);
  setCurrentTaskState(eRunning);
  return true;
}
static void jobCases() {
  Settings s = configured();
  TodoJob job;
  EditOutcome o = EditOutcome::Saved; Cache c;
  // Refresh ok.
  reset(); gatewayBody = ok(kList);
  CHECK(job.start(TodoJob::Kind::Refresh, s, previous(), "", nullptr, connectOk, 500));
  CHECK(job.active());
  CHECK(!job.start(TodoJob::Kind::Refresh, s, previous(), "", nullptr, connectOk, 500)); // ja ativo
  CHECK(waitTake(job, o, c));
  CHECK(o == EditOutcome::Saved && c.status == FetchStatus::Ok && c.fetchedAt == 500 && c.list.entries.size() == 3);
  CHECK(!job.take(o, c) && !job.active()); // exatamente uma vez
  // Sem conexao: lista intacta, Offline, attemptAt = agora, nenhum pedido.
  reset();
  CHECK(job.start(TodoJob::Kind::Refresh, s, previous(), "", nullptr, connectFail, 600));
  CHECK(waitTake(job, o, c));
  CHECK(o == EditOutcome::Failed && c.status == FetchStatus::Offline && c.attemptAt == 600 && c.fetchedAt == 100);
  CHECK(c.list.entries.size() == 1 && c.list.entries[0].text == "Antiga" && requests.empty());
  // Done com notFound: cache intacto e sem todo_list.
  reset(); gatewayBody = ok("{\"done\":[],\"notFound\":[\"X\"],\"ambiguous\":[]}");
  Cache before = previous();
  CHECK(job.start(TodoJob::Kind::Done, s, before, "X", nullptr, connectOk, 700));
  CHECK(waitTake(job, o, c));
  CHECK(o == EditOutcome::NotFound && c.status == before.status && c.fetchedAt == 100 && c.attemptAt == 0);
  CHECK(c.list.entries.size() == 1 && countTool("todo_done") == 1 && countTool("todo_list") == 0);
  // Done Saved: segue um todo_list.
  reset(); gatewayBodies.push_back(ok("{\"done\":[\"X\"]}")); gatewayBodies.push_back(ok(kList));
  CHECK(job.start(TodoJob::Kind::Done, s, previous(), "X", nullptr, connectOk, 800));
  CHECK(waitTake(job, o, c));
  CHECK(o == EditOutcome::Saved && c.status == FetchStatus::Ok && c.fetchedAt == 800 && c.list.entries.size() == 3);
  CHECK(countTool("todo_done") == 1 && countTool("todo_list") == 1);
  // Move Saved + refresh.
  reset(); gatewayBodies.push_back(ok("{\"moved\":{}}")); gatewayBodies.push_back(ok(kList));
  CHECK(job.start(TodoJob::Kind::Move, s, previous(), "Revisar relatorio", "Casa", connectOk, 850));
  CHECK(waitTake(job, o, c));
  CHECK(o == EditOutcome::Saved && countTool("todo_move") == 1 && countTool("todo_list") == 1);
  // Argumentos invalidos: start recusa, sem tocar na rede, e nao perde resultado pronto.
  reset(); gatewayBody = ok(kList);
  CHECK(job.start(TodoJob::Kind::Refresh, s, previous(), "", nullptr, connectOk, 900));
  for (int i = 0; i < 3000 && job.active(); ++i) sleep(2);
  Settings none; Settings noToken = configured(); noToken.assistantGatewayToken[0] = 0;
  Settings badUrl = configured(); strcpy(badUrl.assistantGatewayUrl, "http://evil.example/x");
  CHECK(!job.start(TodoJob::Kind::Refresh, none, previous(), "", nullptr, connectOk, 1));
  CHECK(!job.start(TodoJob::Kind::Refresh, noToken, previous(), "", nullptr, connectOk, 1));
  CHECK(!job.start(TodoJob::Kind::Refresh, badUrl, previous(), "", nullptr, connectOk, 1));
  CHECK(!job.start(TodoJob::Kind::Refresh, s, previous(), "", nullptr, nullptr, 1));
  CHECK(!job.start(TodoJob::Kind::Move, s, previous(), "A", "Outra", connectOk, 1));
  CHECK(waitTake(job, o, c) && c.fetchedAt == 900 && c.status == FetchStatus::Ok);
  // eSuspended sem o fim do worker (finished) nao conta como resultado pronto.
  reset(); gatewayBody = ok(kList); holdConnect = true; connectEntered = false;
  CHECK(job.start(TodoJob::Kind::Refresh, s, previous(), "", nullptr, connectBlockedLooksSuspended, 950));
  for (int i = 0; i < 3000 && !connectEntered; ++i) sleep(1);
  CHECK(connectEntered);
  for (int i = 0; i < 20; ++i) { CHECK(job.active() && !job.take(o, c)); sleep(1); }
  holdConnect = false;
  CHECK(waitTake(job, o, c) && o == EditOutcome::Saved && c.fetchedAt == 950);
  reset(); // sem tarefas vivas
}

int main() {
  ids(); refresh(); retry(); doneCases(); moveCases(); jobCases();
  std::cout << "todo_client: " << checks << " verificacoes OK\n";
  return 0;
}
