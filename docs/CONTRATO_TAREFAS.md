# Contrato de tarefas

Este documento é o contrato entre o vault Obsidian e o painel de tarefas. O gateway
(`gateway/src/todo.js`) é o único código que lê e escreve estes arquivos; o firmware só
recebe o resultado já interpretado. Mudar o formato aqui exige mudar o gateway e os testes.

Todos os caminhos são fixos, na raiz do repositório do vault, e não dependem de
`VAULT_PREFIX`:

| Arquivo | Conteúdo |
|---|---|
| `Tarefas.md` | tarefas abertas e concluídas recentes, por seção |
| `Compras.md` | lista de compras |
| `90_Arquivo/Tarefas concluídas.md` | arquivo morto das tarefas concluídas |

"Hoje" é sempre a data no `TIME_ZONE` do gateway.

## `Tarefas.md`

- Frontmatter YAML opcional no topo, ignorado pela leitura.
- Três seções com títulos literais, nesta ordem canônica: `## Casa`, `## Trabalho` e
  `## Mestrado`. Uma seção ausente é tratada como vazia.
- Tarefa aberta: `- [ ] texto`.
- Tarefa concluída: `- [x] texto ✅ AAAA-MM-DD`.
- Linhas fora das três seções, ou fora desses dois formatos, são ignoradas e preservadas.

Exemplo:

```markdown
---
tipo: tarefas
tags: [tarefas]
---
# Tarefas

## Casa
- [ ] Trocar lâmpada da cozinha
- [x] Regar as plantas ✅ 2026-12-04

## Trabalho
- [ ] Revisar relatório mensal

## Mestrado
```

### Regras de leitura

- `- [x] texto` **sem** `✅ data` conta como concluída **hoje**. É o que o Obsidian grava
  quando a caixa é marcada no PC.
- `- [ ] texto ✅ data` é uma tarefa reaberta no PC: conta como **aberta**, e o sufixo é
  ignorado na exibição e no casamento.
- "Concluídas hoje" são as `- [x]` com `✅` de hoje mais as `- [x]` sem data. Uma `- [x]` com
  `✅` de outro dia não aparece no painel.
- O texto exibido não tem o marcador nem o sufixo `✅ data`.

### Item

- Uma linha só, não vazia depois de `trim`, com até 120 caracteres (code points), sem caracteres de controle.
- Um prefixo `- [ ] ` no início do texto recebido é removido.

### Inserção

Uma tarefa nova entra como `- [ ] item` ao fim da sua seção, **antes das linhas em branco que
precedem o próximo título**, para a lista continuar contínua no Obsidian. Um item equivalente a
uma tarefa aberta de qualquer seção (mesmo texto ignorando maiúsculas, acentos e espaços
repetidos) não é inserido de novo.

### Conclusão

Ao concluir, `- [ ] texto` vira `- [x] texto ✅ AAAA-MM-DD`, com o texto original preservado.
Um sufixo `✅` antigo de tarefa reaberta é substituído, nunca duplicado.

O casamento do texto falado com a tarefa é, nesta ordem:

1. igualdade exata depois de `trim`;
2. igualdade ignorando maiúsculas, acentos e espaços repetidos, desde que única. Se casar com
   mais de uma tarefa, nada é alterado.

`todo_move` move uma tarefa aberta para o fim de outra seção sem alterar o texto dela, com as
mesmas regras de casamento (exato; depois sem diferença de maiúsculas, acentos e espaços, e
único) e a mesma regra de inserção.

## `Compras.md`

- Itens como `- [ ] item`, acrescentados ao fim do arquivo, com as mesmas regras de item.
- Um item equivalente a outro ainda aberto (ignorando maiúsculas, acentos e espaços repetidos) não é inserido de novo.
- As linhas `- [x]` são removidas na manutenção diária.

## `90_Arquivo/Tarefas concluídas.md`

- Títulos `## AAAA-MM`, em ordem cronológica, criados quando faltam.
- A manutenção diária (03:00 no `TIME_ZONE`) move para cá as linhas `- [x] … ✅ D` com `D`
  anterior a hoje, sob o título do mês de `D`.
- As `- [x]` sem data também são movidas, com `✅ <ontem>`.
- Nas tarefas reabertas (`- [ ] … ✅ D`) que ficam em `Tarefas.md`, o sufixo é removido.
- Primeiro a linha é acrescentada aqui, depois removida de `Tarefas.md`. Uma falha no meio pode
  duplicar, nunca perder, e a reexecução não duplica uma linha que já está no mesmo mês.

## Conflito do Obsidian Git

Se `Tarefas.md` ou `Compras.md` tiver uma linha que começa com `<<<<<<<`, `=======` ou
`>>>>>>>`, a leitura, todas as mutações e a manutenção recusam com `FILE_CONFLICTED` e não
escrevem nada. A resolução é manual, no PC.

## Escrita por outras ferramentas

`vault_create`, `vault_append` e `vault_replace` recusam `Tarefas.md` e `Compras.md` (em
qualquer caixa) com `USE_TODO_TOOLS`. `vault_read` e `vault_search` continuam permitidos.
