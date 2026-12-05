#include "todo/assistant_context.h"
#include <string.h>

namespace Todo {

namespace {

const char *kHeader =
    "TAREFAS: para tarefas e compras use só todo_list, todo_add, todo_done, todo_move e shopping_add; "
    "nunca vault_* em Tarefas.md ou Compras.md. Seções: Casa, Trabalho, Mestrado. "
    "Não faça perguntas de volta: escolha a seção pelo conteúdo e diga onde colocou. "
    "Em todo_done e todo_move, passe o texto exatamente como na lista. "
    "Se vier notFound ou ambiguous, diga quais itens não casaram e peça para repetir com mais detalhe. "
    "Só confirme com ok=true.";
const char *kSuffix = " (lista truncada)";

std::string openLine(const Cache &cache, size_t budget) {
  const std::string prefix = "Abertas — ";
  std::string line = prefix;
  bool truncated = false;
  for (uint8_t s = 0; s < 3 && !truncated; ++s) {
    const std::string label = std::string(s ? " | " : "") + sectionName(s) + ": ";
    const size_t before = line.size();
    line += label;
    bool any = false;
    for (const Entry &e : cache.list.entries) {
      if (e.done || e.section != s) continue;
      const std::string piece = (any ? "; " : "") + e.text;
      if (line.size() + piece.size() + strlen(kSuffix) > budget) { truncated = true; break; }
      line += piece;
      any = true;
    }
    if (truncated) {
      if (!any) line.resize(before); // rotulo sem nenhuma tarefa: nao deixa separador solto
      break;
    }
    if (!any) line += "(nenhuma)";
  }
  if (truncated) {
    if (line.size() && line[line.size() - 1] == ' ') line.resize(line.size() - 1);
    line += kSuffix;
  }
  return line;
}

} // namespace

std::string assistantContext(const Cache &cache) {
  std::string tail;
  if (!cache.lastAddedText.empty())
    tail = "\nÚltima tarefa adicionada: «" + cache.lastAddedText + "» em " + cache.lastAddedSection + ".";
  std::string out = kHeader;
  out += '\n';
  if (cache.status == FetchStatus::Never) {
    out += "Lista indisponível: chame todo_list antes de concluir ou mover.";
  } else {
    const size_t used = out.size() + tail.size();
    out += openLine(cache, used < kAssistantContextMax ? kAssistantContextMax - used : 0);
  }
  out += tail;
  return out;
}

} // namespace Todo
