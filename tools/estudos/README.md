# Estudos

O Estudos acompanha o tempo que você passa estudando e uma lista diária de
tarefas. As marcações ficam salvas no computador e podem ser consultadas depois.

## Abrir o painel

```sh
estudar
```

No painel:

| Tecla | Ação |
|---|---|
| `↑` / `↓` ou `k` / `j` | Seleciona uma tarefa |
| `espaço` | Marca ou desmarca a tarefa de hoje |
| `m` | Alterna entre os últimos sete dias e o calendário mensal de estudo |
| `r` | Atualiza os dados |
| `?` | Mostra a ajuda |
| `q` | Fecha o painel |

O painel abre na tarefa selecionada da lista diária. Você pode marcar as tarefas
durante o dia; apertar espaço outra vez desfaz a marcação.

## Tarefas diárias

A lista inicial contém:

- Ano bíblico
- LeetCode
- Hack The Box
- Treino PHP
- Mínimo 1 commit
- Duolingo

Para ver as tarefas e seus IDs:

```sh
estudos tarefa listar
```

Para incluir uma tarefa:

```sh
estudos tarefa adicionar "Revisar anotações"
```

Para parar de exibir uma tarefa, arquive-a pelo ID. As marcações anteriores
continuam no histórico:

```sh
estudos tarefa remover 3
```

## Consultar o progresso

```sh
estudos status                 # coletor, tempo de hoje e rotina
estudos rotina                 # tarefas de hoje e resumo dos últimos sete dias
estudos rotina historico       # progresso diário dos últimos 30 dias
estudos rotina historico 90    # progresso diário dos últimos 90 dias
estudar --compacto             # resumo curto para o terminal
```

O painel mostra a conclusão de cada dia na última semana. O histórico aceita
de 1 a 3650 dias.

## Instalar

É necessário Linux, CMake, um compilador C++20 e os pacotes de desenvolvimento
de ncursesw e SQLite. Na pasta deste projeto, rode:

```sh
./install.sh
```

O binário será instalado em
`~/.local/opt/estudos-cpp/bin/estudos`. Neste ambiente, os comandos `estudos` e
`estudar` já apontam para ele. Em outra instalação, use o caminho completo do
binário ou adicione essa pasta ao `PATH`.

Para iniciar o coletor automaticamente no login do usuário, instale a unidade
do projeto:

```sh
mkdir -p ~/.config/systemd/user
cp packaging/estudos.service ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now estudos.service
```

Confira se está ativo com `systemctl --user status estudos.service`.

Neste computador, uma janela Alacritty com o painel também abre no login gráfico
por meio de `~/.config/autostart/estudos.desktop`. Para desativar somente a
abertura da janela, remova esse arquivo; o coletor continua funcionando.

## Dados e preferências

O banco fica em `~/.local/share/estudos/estudos.db`. O histórico anterior de
tempo de estudo é mantido.

As opções são lidas de `~/.config/estudos/config.toml`:

```toml
meta_diaria_min = 180
ociosidade_min = 5
minimo_streak_min = 10
```

`meta_diaria_min` define a meta mostrada no painel. `ociosidade_min` controla a
pausa por inatividade em sessões X11 quando `xprintidle` está instalado e
disponível para o serviço. `minimo_streak_min` define quantos minutos contam
como um dia estudado para as sequências.
