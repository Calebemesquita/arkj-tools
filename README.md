# Ferramentas

Atalhos de uso dos três projetos deste repositório:

| Ferramenta | Para usar |
|---|---|
| [Estudos](tools/estudos/README.md) | `estudar` abre o painel; espaço marca a tarefa selecionada. |
| [maph](tools/maph/README.md) | `maph ~/Pictures` abre as fotos; `maph --help` mostra as opções. |
| [SecTop](tools/sectop/README.md) | Ainda está em desenvolvimento e não tem comando executável. |

## Estudos

O coletor registra o tempo de estudo em segundo plano. Abra o painel com:

```sh
estudar
```

Use as setas ou `j`/`k` para escolher uma tarefa e espaço para marcar ou
desmarcar o que foi feito hoje. A rotina começa com Ano bíblico, LeetCode,
Hack The Box, Treino PHP, Mínimo 1 commit e Duolingo.

```sh
estudos rotina                  # tarefas de hoje e resumo da semana
estudos rotina historico 30     # progresso diário dos últimos 30 dias
estudos tarefa adicionar "Ler"  # cria uma tarefa diária
estudos tarefa remover 3        # arquiva a tarefa pelo ID
```

Veja o [guia de Estudos](tools/estudos/README.md) para instalação, teclas e
configuração do coletor.
