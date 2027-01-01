#include "estudos/collector.hpp"
#include "estudos/dashboard.hpp"
#include "estudos/terminal_ui.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <ctime>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

std::string executableName(const char* path) {
    const std::string value = path ? path : "estudos";
    const auto slash = value.find_last_of('/');
    return slash == std::string::npos ? value : value.substr(slash + 1);
}

std::string normalizeTaskName(std::string value) {
    std::string normalized;
    bool pendingSpace = false;
    for (const unsigned char character : value) {
        if (std::isspace(character)) {
            pendingSpace = !normalized.empty();
            continue;
        }
        if (pendingSpace) normalized.push_back(' ');
        pendingSpace = false;
        normalized.push_back(static_cast<char>(character));
    }
    if (normalized.empty()) throw std::invalid_argument("Informe o nome da tarefa.");
    if (normalized.size() > 80) {
        throw std::invalid_argument("Use um nome com até 80 bytes.");
    }
    return normalized;
}

int positiveInteger(std::string_view value, const std::string& description,
                    int maximum) {
    int parsed{};
    const char* first = value.data();
    const char* last = first + value.size();
    const auto [end, error] = std::from_chars(first, last, parsed);
    if (error != std::errc{} || end != last || parsed < 1 || parsed > maximum) {
        throw std::invalid_argument(description);
    }
    return parsed;
}

void printHelp(const std::string& command) {
    if (command == "estudar") {
        std::cout <<
            "Uso: estudar [--compacto]\n\n"
            "Abre o painel de estudo e da rotina diaria.\n"
            "  --compacto  imprime um resumo de uma tela e encerra.\n"
            "  --help      mostra esta ajuda.\n";
        return;
    }
    std::cout <<
        "Uso: estudos [status|painel|rotina|tarefa|daemon]\n\n"
        "  sem argumento  mostra o estado do coletor e a rotina de hoje.\n"
        "  painel         abre o painel interativo.\n"
        "  rotina         mostra tarefas de hoje e progresso da semana.\n"
        "  tarefa listar  mostra as tarefas ativas.\n"
        "  tarefa adicionar NOME  inclui uma tarefa diaria.\n"
        "  tarefa remover ID      arquiva uma tarefa sem apagar o historico.\n"
        "  rotina historico [DIAS] mostra a progressao diaria (padrao: 30 dias).\n"
        "  daemon         executa o coletor C++ em primeiro plano.\n"
        "  --help         mostra esta ajuda.\n";
}

int showStatus(estudos::Database& database) {
    const auto data = estudos::buildDashboard(database);
    const long long age = data.state.lastHeartbeat
        ? std::max(0LL, static_cast<long long>(std::time(nullptr)) -
                           *data.state.lastHeartbeat)
        : 999999;
    const auto progress = database.taskProgress(data.today);
    std::cout << "Coletor: " << (age <= 45 ? "ativo" : "sem heartbeat recente") << '\n';
    std::cout << "Estudo hoje: " << estudos::formatDuration(data.todaySeconds) << '\n';
    std::cout << "Rotina hoje: " << progress.completed << "/" << progress.total
              << " tarefas\n";
    std::cout << "Geral da semana: " << estudos::formatDuration(data.weekSeconds) << '\n';
    std::cout << "Banco: " << database.path() << '\n';
    return 0;
}

int showTasks(estudos::Database& database) {
    const auto tasks = database.tasksOn(estudos::localDateNow());
    if (tasks.empty()) {
        std::cout << "Nenhuma tarefa ativa.\n";
        return 0;
    }
    for (const auto& task : tasks) {
        std::cout << "  " << (task.complete ? "[x]" : "[ ]") << "  "
                  << task.id << "  " << task.name << '\n';
    }
    return 0;
}

int showRoutine(estudos::Database& database) {
    const auto today = estudos::localDateNow();
    const auto tasks = database.tasksOn(today);
    const auto todayProgress = database.taskProgress(today);
    const auto week = database.taskProgressBetween(estudos::addDays(today, -6), today);
    int completed = 0;
    int total = 0;
    for (const auto& day : week) {
        completed += day.completed;
        total += day.total;
    }
    std::cout << "Rotina de hoje: " << todayProgress.completed << "/"
              << todayProgress.total << "\n";
    for (const auto& task : tasks) {
        std::cout << "  " << (task.complete ? "[x]" : "[ ]") << "  "
                  << task.name << '\n';
    }
    const int percent = total > 0 ? completed * 100 / total : 0;
    std::cout << "Ultimos 7 dias: " << completed << "/" << total
              << " tarefas concluídas (" << percent << "%)\n";
    return 0;
}

int showRoutineHistory(estudos::Database& database, int days) {
    const auto today = estudos::localDateNow();
    const auto history = database.taskProgressBetween(
        estudos::addDays(today, 1 - days), today);
    std::cout << "Progresso da rotina · ultimos " << days << " dias\n";
    for (const auto& day : history) {
        const int percent = day.total > 0 ? day.completed * 100 / day.total : 0;
        std::cout << "  " << estudos::isoDate(day.day) << "  " << day.completed << "/"
                  << day.total << "  " << percent << "%\n";
    }
    return 0;
}

int runTaskCommand(estudos::Database& database, int argc, char** argv) {
    if (argc == 2 || (argc == 3 && std::string_view(argv[2]) == "listar")) {
        return showTasks(database);
    }
    if (argc >= 4 && std::string_view(argv[2]) == "adicionar") {
        std::string name;
        for (int index = 3; index < argc; ++index) {
            if (!name.empty()) name.push_back(' ');
            name += argv[index];
        }
        const int id = database.addTask(normalizeTaskName(name));
        std::cout << "Tarefa diaria adicionada com ID " << id << ".\n";
        return 0;
    }
    if (argc == 4 && std::string_view(argv[2]) == "remover") {
        const int id = positiveInteger(argv[3], "Informe um ID de tarefa válido.",
                                       2147483647);
        database.archiveTask(id, estudos::localDateNow());
        std::cout << "Tarefa arquivada; o historico foi preservado.\n";
        return 0;
    }
    std::cerr << "Uso: estudos tarefa [listar|adicionar NOME|remover ID]\n";
    return 2;
}

int runRoutineCommand(estudos::Database& database, int argc, char** argv) {
    if (argc == 2) return showRoutine(database);
    if ((argc == 3 || argc == 4) && std::string_view(argv[2]) == "historico") {
        const int days = argc == 4
            ? positiveInteger(argv[3], "Use entre 1 e 3650 dias.", 3650) : 30;
        return showRoutineHistory(database, days);
    }
    std::cerr << "Uso: estudos rotina [historico [DIAS]]\n";
    return 2;
}

int runStudyCommand(estudos::Database& database, int argc, char** argv) {
    if (argc == 1) return estudos::runDashboard(database);
    if (argc == 2 && (std::string_view(argv[1]) == "--help" ||
                      std::string_view(argv[1]) == "-h")) {
        printHelp("estudar");
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--compacto") {
        std::cout << estudos::renderCompact(estudos::buildDashboard(database)) << '\n';
        return 0;
    }
    std::cerr << "Uso: estudar [--compacto]\n";
    return 2;
}

int runControlCommand(estudos::Database& database, int argc, char** argv) {
    if (argc == 1) return showStatus(database);
    const std::string_view argument(argv[1]);
    if (argument == "--help" || argument == "-h") {
        printHelp("estudos");
        return 0;
    }
    if (argument == "status" && argc == 2) return showStatus(database);
    if (argument == "painel" && argc == 2) return estudos::runDashboard(database);
    if (argument == "daemon" && argc == 2) return estudos::runCollector(database);
    if (argument == "tarefa") return runTaskCommand(database, argc, argv);
    if (argument == "rotina") return runRoutineCommand(database, argc, argv);
    std::cerr << "Uso: estudos [status|painel|rotina|tarefa|daemon]\n";
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string command = executableName(argc > 0 ? argv[0] : "estudos");
    try {
        estudos::Database database(estudos::Database::defaultPath());
        if (command == "estudar") {
            return runStudyCommand(database, argc, argv);
        }
        if (argc > 1 && std::string_view(argv[1]) == "--compacto") {
            std::cout << estudos::renderCompact(estudos::buildDashboard(database)) << '\n';
            return 0;
        }
        if (argc > 1 && std::string_view(argv[1]) == "--help") {
            printHelp("estudos");
            return 0;
        }
        return runControlCommand(database, argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "estudos: " << error.what() << '\n';
        return 1;
    }
}
