#include "estudos/terminal_ui.hpp"

#include "estudos/dashboard.hpp"

#include <ncurses.h>

#include <algorithm>
#include <array>
#include <csignal>
#include <clocale>
#include <cstdio>
#include <ctime>
#include <cwchar>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace estudos {
namespace {

constexpr int COLOR_ACCENT = 1;
constexpr int COLOR_GOOD = 2;
constexpr int COLOR_MUTED = 3;
constexpr int COLOR_WARN = 4;
constexpr int COLOR_BAR = 5;
constexpr int COLOR_TRACK = 6;
volatile std::sig_atomic_t stopUi = 0;

void requestUiStop(int) {
    stopUi = 1;
}

class SignalGuard {
public:
    SignalGuard() {
        stopUi = 0;
        struct sigaction action{};
        action.sa_handler = requestUiStop;
        sigemptyset(&action.sa_mask);
        sigaction(SIGINT, &action, &oldInterrupt_);
        sigaction(SIGTERM, &action, &oldTerminate_);
        sigaction(SIGQUIT, &action, &oldQuit_);
        sigaction(SIGTSTP, &action, &oldSuspend_);
    }
    ~SignalGuard() {
        sigaction(SIGINT, &oldInterrupt_, nullptr);
        sigaction(SIGTERM, &oldTerminate_, nullptr);
        sigaction(SIGQUIT, &oldQuit_, nullptr);
        sigaction(SIGTSTP, &oldSuspend_, nullptr);
    }
    SignalGuard(const SignalGuard&) = delete;
    SignalGuard& operator=(const SignalGuard&) = delete;

private:
    struct sigaction oldInterrupt_{};
    struct sigaction oldTerminate_{};
    struct sigaction oldQuit_{};
    struct sigaction oldSuspend_{};
};

class TerminalSession {
public:
    TerminalSession() {
        if (!initscr()) throw std::runtime_error("Não foi possível inicializar o terminal.");
        active_ = true;
        cbreak();
        noecho();
        keypad(stdscr, TRUE);
        nodelay(stdscr, TRUE);
        curs_set(0);
        if (has_colors()) {
            start_color();
            use_default_colors();
            init_pair(COLOR_ACCENT, COLOR_CYAN, -1);
            init_pair(COLOR_GOOD, COLOR_GREEN, -1);
            init_pair(COLOR_MUTED, COLOR_WHITE, -1);
            init_pair(COLOR_WARN, COLOR_YELLOW, -1);
            init_pair(COLOR_BAR, COLOR_BLACK, COLOR_CYAN);
            init_pair(COLOR_TRACK, COLOR_BLACK, COLOR_BLUE);
        }
    }
    ~TerminalSession() {
        if (active_) {
            curs_set(1);
            endwin();
        }
    }
    TerminalSession(const TerminalSession&) = delete;
    TerminalSession& operator=(const TerminalSession&) = delete;

private:
    bool active_{};
};

std::string asciiText(std::string_view text) {
    std::string output;
    std::mbstate_t state{};
    std::size_t offset = 0;
    while (offset < text.size()) {
        wchar_t value{};
        const std::size_t count = std::mbrtowc(
            &value, text.data() + offset, text.size() - offset, &state);
        if (count == static_cast<std::size_t>(-1) ||
            count == static_cast<std::size_t>(-2)) {
            output.push_back('?');
            state = {};
            ++offset;
            continue;
        }
        if (count == 0) break;
        offset += count;
        if (value >= 0 && value < 0x80) {
            output.push_back(static_cast<char>(value));
            continue;
        }
        switch (value) {
            case L'á': case L'à': case L'â': case L'ã': case L'ä': case L'Á': case L'À':
            case L'Â': case L'Ã': case L'Ä': output.push_back('a'); break;
            case L'é': case L'è': case L'ê': case L'ë': case L'É': case L'È':
            case L'Ê': case L'Ë': output.push_back('e'); break;
            case L'í': case L'ì': case L'î': case L'ï': case L'Í': case L'Ì':
            case L'Î': case L'Ï': output.push_back('i'); break;
            case L'ó': case L'ò': case L'ô': case L'õ': case L'ö': case L'Ó': case L'Ò':
            case L'Ô': case L'Õ': case L'Ö': output.push_back('o'); break;
            case L'ú': case L'ù': case L'û': case L'ü': case L'Ú': case L'Ù':
            case L'Û': case L'Ü': output.push_back('u'); break;
            case L'ç': case L'Ç': output.push_back('c'); break;
            case L'ñ': case L'Ñ': output.push_back('n'); break;
            case L'ý': case L'ÿ': case L'Ý': output.push_back('y'); break;
            case L'ß': output += "ss"; break;
            case L'●': output.push_back('*'); break;
            case L'○': output.push_back('o'); break;
            case L'▸': output.push_back('>'); break;
            case L'▲': output.push_back('^'); break;
            case L'▼': output.push_back('v'); break;
            case L'✓': output.push_back('+'); break;
            case L'·': output.push_back('|'); break;
            case L'—': case L'–': output.push_back('-'); break;
            default: output.push_back('?'); break;
        }
    }
    return output;
}

std::string cellClip(const std::string& text, int maximumCells) {
    if (maximumCells <= 0) return {};
    std::mbstate_t state{};
    const char* cursor = text.c_str();
    std::size_t remaining = text.size();
    int cells = 0;
    std::size_t used = 0;
    while (remaining > 0) {
        wchar_t value{};
        const std::size_t count = std::mbrtowc(&value, cursor, remaining, &state);
        if (count == static_cast<std::size_t>(-1) || count == static_cast<std::size_t>(-2)) {
            if (cells + 1 > maximumCells) break;
            ++cells;
            ++cursor;
            --remaining;
            ++used;
            state = {};
            continue;
        }
        if (count == 0) break;
        const int width = std::max(0, ::wcwidth(value));
        if (cells + width > maximumCells) break;
        cells += width;
        cursor += count;
        remaining -= count;
        used += count;
    }
    return text.substr(0, used);
}

void put(int y, int x, const std::string& value, int attr = A_NORMAL,
         int maximumCells = -1) {
    if (y < 0 || y >= LINES || x < 0 || x >= COLS) return;
    const int available = COLS - x - 1;
    const int limit = maximumCells < 0 ? available : std::min(available, maximumCells);
    const std::string clipped = cellClip(asciiText(value), limit);
    attron(attr);
    mvaddstr(y, x, clipped.c_str());
    attroff(attr);
}

void line(int y, int x, int width, int attr = A_NORMAL) {
    if (y < 0 || y >= LINES || x < 0 || x >= COLS) return;
    attron(attr);
    mvhline(y, x, ACS_HLINE, std::min(width, COLS - x - 1));
    attroff(attr);
}

void panel(int y, int x, int height, int width, const std::string& title) {
    if (height < 3 || width < 4) return;
    const int right = x + width - 1;
    attron(COLOR_PAIR(COLOR_ACCENT));
    mvaddch(y, x, ACS_ULCORNER);
    mvhline(y, x + 1, ACS_HLINE, width - 2);
    mvaddch(y, right, ACS_URCORNER);
    for (int row = y + 1; row < y + height - 1 && row < LINES; ++row) {
        mvaddch(row, x, ACS_VLINE);
        mvaddch(row, right, ACS_VLINE);
    }
    mvaddch(y + height - 1, x, ACS_LLCORNER);
    mvhline(y + height - 1, x + 1, ACS_HLINE, width - 2);
    mvaddch(y + height - 1, right, ACS_LRCORNER);
    attroff(COLOR_PAIR(COLOR_ACCENT));
    put(y, x + 2, " " + title + " ", A_BOLD | COLOR_PAIR(COLOR_ACCENT), width - 4);
}

void drawBar(int y, int x, int width, long long value, long long maximum) {
    if (width <= 0 || y < 0 || y >= LINES) return;
    const double ratio = maximum <= 0 ? 0.0 : std::clamp(
        static_cast<double>(value) / static_cast<double>(maximum), 0.0, 1.0);
    const int filled = static_cast<int>(ratio * static_cast<double>(width));
    if (has_colors()) {
        attron(COLOR_PAIR(COLOR_BAR));
        mvhline(y, x, ' ', filled);
        attroff(COLOR_PAIR(COLOR_BAR));
        attron(COLOR_PAIR(COLOR_TRACK));
        mvhline(y, x + filled, ' ', width - filled);
        attroff(COLOR_PAIR(COLOR_TRACK));
    } else {
        mvhline(y, x, '#', filled);
        mvhline(y, x + filled, '.', width - filled);
    }
}

std::string dateHeading(Date date) {
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%s, %02d %s %04d",
                  weekdayShort(date).c_str(), date.day, monthShort(date.month).c_str(), date.year);
    return buffer;
}

std::string timerText(long long seconds) {
    char buffer[32]{};
    const long long hours = std::max(0LL, seconds) / 3600;
    const long long minutes = (std::max(0LL, seconds) / 60) % 60;
    const long long rest = std::max(0LL, seconds) % 60;
    std::snprintf(buffer, sizeof(buffer), "%02lld:%02lld:%02lld", hours, minutes, rest);
    return buffer;
}

void drawRecentDays(const DashboardData& data, int y, int x, int width, bool monthly) {
    if (monthly) {
        std::tm date{};
        date.tm_year = data.today.year - 1900;
        date.tm_mon = data.today.month - 1;
        date.tm_mday = 1;
        date.tm_hour = 12;
        date.tm_isdst = -1;
        std::mktime(&date);
        const int offset = (date.tm_wday + 6) % 7;
        const int columns = (offset + data.today.day + 6) / 7;
        static constexpr std::array<const char*, 7> week{"seg", "ter", "qua", "qui", "sex", "sab", "dom"};
        for (int row = 0; row < 7; ++row) {
            put(y + row, x, week[static_cast<std::size_t>(row)], COLOR_PAIR(COLOR_MUTED), 4);
            for (int column = 0; column < columns; ++column) {
                const int dayNumber = column * 7 + row - offset + 1;
                if (dayNumber < 1 || dayNumber > data.today.day) continue;
                const Date day{data.today.year, data.today.month, dayNumber};
                const auto found = data.history.find(day);
                const long long seconds = found == data.history.end() ? 0 : found->second;
                const int cellX = x + 5 + column * 3;
                const char marker = seconds == 0 ? '.' : seconds < 3600 ? '+' : '#';
                const int attr = seconds == 0 ? COLOR_PAIR(COLOR_MUTED) :
                    seconds >= static_cast<long long>(data.settings.dailyGoalMinutes) * 60
                        ? COLOR_PAIR(COLOR_GOOD) : COLOR_PAIR(COLOR_ACCENT);
                put(y + row, cellX, std::string(1, marker), attr, 1);
            }
        }
        return;
    }

    const long long goal = static_cast<long long>(data.settings.dailyGoalMinutes) * 60;
    const int barWidth = std::max(5, std::min(15, width - 22));
    for (int index = 0; index < 7; ++index) {
        const Date day = addDays(data.today, index - 6);
        const auto found = data.history.find(day);
        const long long seconds = found == data.history.end() ? 0 : found->second;
        const bool isToday = day == data.today;
        put(y + index, x, isToday ? ">" : " ",
            isToday ? A_BOLD | COLOR_PAIR(COLOR_ACCENT) : A_NORMAL, 1);
        put(y + index, x + 1, weekdayShort(day),
            isToday ? A_BOLD | COLOR_PAIR(COLOR_ACCENT) : COLOR_PAIR(COLOR_MUTED), 4);
        drawBar(y + index, x + 6, barWidth, seconds, goal);
        put(y + index, x + 7 + barWidth, formatDuration(seconds, true), A_NORMAL, 10);
    }
}

void drawSummary(const DashboardData& data, int y, int x, int width) {
    const std::array<std::pair<std::string, std::string>, 8> rows{{
        {"Hoje", formatDuration(data.todaySeconds)},
        {"Semana", formatDuration(data.weekSeconds)},
        {"Anterior", formatDuration(data.previousWeekSeconds)},
        {"Mes", formatDuration(data.monthSeconds)},
        {"Sequencia", std::to_string(data.currentStreak) + " dias"},
        {"Recorde", std::to_string(data.bestStreak) + " dias"},
        {"Acumulado", formatDuration(data.allTimeSeconds)},
        {"Dias estudados", std::to_string(data.studyDays)},
    }};
    for (std::size_t index = 0; index < rows.size(); ++index) {
        const int row = y + static_cast<int>(index);
        if (row >= LINES - 1) break;
        put(row, x, rows[index].first, COLOR_PAIR(COLOR_MUTED), width / 2 - 1);
        put(row, x + width / 2, rows[index].second,
            index == 4 ? A_BOLD | COLOR_PAIR(COLOR_GOOD) : A_BOLD,
            width - width / 2 - 2);
    }
}

void drawRoutine(const DashboardData& data, int y, int x, int width,
                 int maximumRows, int selectedTask) {
    const int leftWidth = (width - 2) / 2;
    const int rightX = x + leftWidth + 2;
    const int rightWidth = width - leftWidth - 2;
    const int rowCapacity = std::max(0, maximumRows - 1);
    const int visibleTasks = std::min(rowCapacity, static_cast<int>(data.tasks.size()));
    const int firstTask = std::max(0, std::min(
        selectedTask - visibleTasks + 1,
        static_cast<int>(data.tasks.size()) - visibleTasks));

    put(y, x, "TAREFAS DE HOJE", A_BOLD | COLOR_PAIR(COLOR_MUTED), leftWidth);
    if (data.tasks.empty()) {
        put(y + 1, x, "Nenhuma tarefa ativa.", COLOR_PAIR(COLOR_MUTED), leftWidth);
    }
    for (int index = 0; index < visibleTasks; ++index) {
        const auto& task = data.tasks[static_cast<std::size_t>(firstTask + index)];
        const int row = y + 1 + index;
        const bool selected = firstTask + index == selectedTask;
        const int baseAttr = selected ? A_REVERSE : A_NORMAL;
        const int checkAttr = task.complete
            ? A_BOLD | COLOR_PAIR(COLOR_GOOD) | baseAttr : baseAttr;
        put(row, x, selected ? ">" : " ", checkAttr, 1);
        put(row, x + 2, task.complete ? "[x]" : "[ ]", checkAttr, 3);
        put(row, x + 7, task.name, baseAttr, leftWidth - 8);
    }

    put(y, rightX, "PROGRESSO / 7 DIAS", A_BOLD | COLOR_PAIR(COLOR_MUTED), rightWidth);
    const int dateWidth = std::min(9, std::max(5, rightWidth / 3));
    const int valueWidth = 11;
    const int barWidth = std::max(3, rightWidth - dateWidth - valueWidth - 2);
    for (std::size_t index = 0; index < data.taskHistory.size() &&
         static_cast<int>(index) < rowCapacity; ++index) {
        const auto& day = data.taskHistory[index];
        const int row = y + 1 + static_cast<int>(index);
        std::string label = weekdayShort(day.day) + " " +
            (day.day.day < 10 ? "0" : "") + std::to_string(day.day.day) + "/" +
            (day.day.month < 10 ? "0" : "") + std::to_string(day.day.month);
        const int percent = day.total > 0 ? day.completed * 100 / day.total : 0;
        put(row, rightX, label, day.day == data.today
            ? A_BOLD | COLOR_PAIR(COLOR_ACCENT) : COLOR_PAIR(COLOR_MUTED), dateWidth);
        drawBar(row, rightX + dateWidth + 1, barWidth, day.completed, day.total);
        const std::string count = std::to_string(day.completed) + "/" +
            std::to_string(day.total) + (day.total > 0 ? " " + std::to_string(percent) + "%" : " --");
        put(row, rightX + dateWidth + barWidth + 2, count,
            day.day == data.today ? A_BOLD : A_NORMAL, valueWidth);
    }
}

void drawHelp() {
    const int width = std::min(56, std::max(30, COLS - 4));
    const int height = 13;
    const int x = (COLS - width) / 2;
    const int y = std::max(1, (LINES - height) / 2);
    attron(A_REVERSE);
    for (int row = y; row < y + height; ++row) mvhline(row, x, ' ', width);
    attroff(A_REVERSE);
    panel(y, x, height, width, "TECLAS");
    put(y + 2, x + 3, "q   sair do painel", A_BOLD, width - 6);
    put(y + 3, x + 3, "j/k ou setas   selecionar tarefa", A_BOLD, width - 6);
    put(y + 4, x + 3, "espaco         marcar ou desmarcar", A_BOLD, width - 6);
    put(y + 5, x + 3, "m              alternar semana e calendario mensal", A_BOLD, width - 6);
    put(y + 6, x + 3, "r              atualizar os dados agora", A_BOLD, width - 6);
    put(y + 7, x + 3, "?              fechar esta ajuda", A_BOLD, width - 6);
    put(y + 9, x + 3, "estudos tarefa adicionar \"Nome\"", COLOR_PAIR(COLOR_MUTED), width - 6);
    put(y + 10, x + 3, "estudos tarefa remover ID", COLOR_PAIR(COLOR_MUTED), width - 6);
    put(y + 11, x + 3, "estudos rotina historico [dias]", COLOR_PAIR(COLOR_MUTED), width - 6);
}

void draw(const DashboardData& data, bool monthly, bool help, int selectedTask) {
    erase();
    if (LINES < 29 || COLS < 68) {
        put(1, 2, "Aumente o terminal para pelo menos 68x29.", A_BOLD | COLOR_PAIR(COLOR_WARN));
        put(3, 2, "q sai | ? mostra ajuda", COLOR_PAIR(COLOR_MUTED));
        refresh();
        return;
    }

    const int width = std::min(COLS - 1, 112);
    const int left = (COLS - width) / 2;
    const long long now = static_cast<long long>(std::time(nullptr));
    const long long heartbeatAge = data.state.lastHeartbeat
        ? std::max(0LL, now - *data.state.lastHeartbeat) : 999999;
    const bool collectorActive = heartbeatAge <= 45;
    const std::string title = "ESTUDOS  /  FOCO E ROTINA";
    put(0, left + 1, title, A_BOLD | COLOR_PAIR(COLOR_ACCENT), width / 2);
    put(0, left + width - 22, dateHeading(data.today), COLOR_PAIR(COLOR_MUTED), 21);
    line(1, left, width, COLOR_PAIR(COLOR_ACCENT));

    put(2, left + 2, "TEMPO DE ESTUDO", A_BOLD | COLOR_PAIR(COLOR_ACCENT), width - 28);
    const std::string collectorLabel = collectorActive ? "COLETOR ATIVO" : "COLETOR PARADO";
    put(2, left + width - 23, collectorLabel,
        collectorActive ? COLOR_PAIR(COLOR_GOOD) : COLOR_PAIR(COLOR_WARN), 21);
    put(3, left + 2, timerText(data.todaySeconds), A_BOLD | COLOR_PAIR(COLOR_ACCENT), 18);
    put(3, left + 22, "tempo estudado hoje", COLOR_PAIR(COLOR_MUTED), width - 26);

    const long long goal = static_cast<long long>(data.settings.dailyGoalMinutes) * 60;
    const int percent = goal > 0 ? static_cast<int>(std::min<long long>(
        100, data.todaySeconds * 100 / goal)) : 0;
    put(4, left + 2, "META DIARIA", A_BOLD | COLOR_PAIR(COLOR_MUTED), 12);
    const int goalBarWidth = std::max(8, std::min(30, width - 50));
    drawBar(4, left + 15, goalBarWidth, data.todaySeconds, goal);
    put(4, left + 17 + goalBarWidth,
        std::to_string(percent) + "%  " + formatDuration(data.todaySeconds) + " / " +
        formatDuration(goal), percent >= 100 ? A_BOLD | COLOR_PAIR(COLOR_GOOD) : A_BOLD,
        width - goalBarWidth - 18);
    line(5, left, width, COLOR_PAIR(COLOR_ACCENT));

    const int panelY = 6;
    const int panelHeight = 10;
    const int gap = 2;
    const int panelWidth = (width - gap) / 2;
    panel(panelY, left, panelHeight, panelWidth, monthly ? "CALENDARIO DO MES" : "ULTIMOS 7 DIAS");
    panel(panelY, left + panelWidth + gap, panelHeight, width - panelWidth - gap,
          "RESUMO");
    drawRecentDays(data, panelY + 1, left + 2, panelWidth - 4, monthly);
    drawSummary(data, panelY + 1, left + panelWidth + gap + 2,
                width - panelWidth - gap - 4);

    const int routineY = panelY + panelHeight + 1;
    const int routineHeight = LINES - routineY - 2;
    if (routineHeight >= 4) {
        const int completed = static_cast<int>(std::count_if(
            data.tasks.begin(), data.tasks.end(), [](const DailyTask& task) { return task.complete; }));
        panel(routineY, left, routineHeight, width,
              "ROTINA / HOJE  " + std::to_string(completed) + "/" +
              std::to_string(data.tasks.size()) + "  |  ULTIMOS 7 DIAS");
        drawRoutine(data, routineY + 1, left + 2, width - 4,
                    routineHeight - 2, selectedTask);
    }
    const int footer = LINES - 1;
    put(footer, left + 1, "j/k mover   espaco marcar   m calendario   ? ajuda   q sair",
        COLOR_PAIR(COLOR_MUTED), width - 2);
    if (help) drawHelp();
    refresh();
}

}  // namespace

int runDashboard(Database& database) {
    std::setlocale(LC_ALL, "");
    TerminalSession terminal;
    SignalGuard signalGuard;
    bool monthly = false;
    bool help = false;
    int selectedTask = 0;
    DashboardData data = buildDashboard(database);
    auto lastRefresh = std::time(nullptr);
    while (!stopUi) {
        const int key = getch();
        if (key == 'q' || key == 'Q') return 0;
        if (key == 'm' || key == 'M') monthly = !monthly;
        if (key == 'r' || key == 'R') lastRefresh = 0;
        if (key == '?') help = !help;
        if (!help && (key == KEY_UP || key == 'k') && selectedTask > 0) --selectedTask;
        if (!help && (key == KEY_DOWN || key == 'j') &&
            selectedTask + 1 < static_cast<int>(data.tasks.size())) ++selectedTask;
        if (!help && key == ' ' && !data.tasks.empty()) {
            database.toggleTask(data.tasks[static_cast<std::size_t>(selectedTask)].id,
                                localDateNow());
            data = buildDashboard(database);
            lastRefresh = std::time(nullptr);
        }
        if (key == KEY_RESIZE) clear();

        const auto now = std::time(nullptr);
        if (now != lastRefresh) {
            data = buildDashboard(database);
            selectedTask = std::clamp(selectedTask, 0,
                std::max(0, static_cast<int>(data.tasks.size()) - 1));
            lastRefresh = now;
        }
        draw(data, monthly, help, selectedTask);
        napms(100);
    }
    return 0;
}

}  // namespace estudos
