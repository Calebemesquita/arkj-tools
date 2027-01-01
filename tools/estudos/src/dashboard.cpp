#include "estudos/dashboard.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

namespace estudos {
namespace {

std::optional<int> settingValue(const std::string& line, const std::string& key) {
    std::istringstream input(line);
    std::string found;
    char equals{};
    int value{};
    if (!(input >> found >> equals >> value) || equals != '=' || found != key) return std::nullopt;
    return value;
}

int weekdayIndex(Date date) {
    std::tm local{};
    local.tm_year = date.year - 1900;
    local.tm_mon = date.month - 1;
    local.tm_mday = date.day;
    local.tm_hour = 12;
    local.tm_isdst = -1;
    std::mktime(&local);
    return local.tm_wday;
}

std::string shortDate(Date date) {
    return std::to_string(date.day) + "/" + monthShort(date.month);
}

}  // namespace

Settings loadSettings() {
    Settings settings;
    std::filesystem::path path;
    if (const char* overridePath = std::getenv("ESTUDOS_CONFIG");
        overridePath && *overridePath) {
        path = overridePath;
    } else if (const char* home = std::getenv("HOME"); home && *home) {
        path = std::filesystem::path(home) / ".config" / "estudos" / "config.toml";
    } else {
        return settings;
    }

    std::ifstream input(path);
    for (std::string line; std::getline(input, line);) {
        if (const auto value = settingValue(line, "ociosidade_min");
            value && *value > 0) {
            settings.idleMinutes = std::clamp(*value, 1, 120);
        }
        if (const auto value = settingValue(line, "meta_diaria_min");
            value && *value > 0) {
            settings.dailyGoalMinutes = std::clamp(*value, 15, 1440);
        }
        if (const auto value = settingValue(line, "minimo_streak_min");
            value && *value > 0) {
            settings.streakMinimumMinutes = std::clamp(*value, 1, 1440);
        }
    }
    return settings;
}

DashboardData buildDashboard(Database& database) {
    DashboardData data;
    data.today = localDateNow();
    data.settings = loadSettings();
    data.state = database.state();
    data.todaySeconds = database.secondsOn(data.today);
    data.tasks = database.tasksOn(data.today);
    data.taskHistory = database.taskProgressBetween(addDays(data.today, -6), data.today);

    const int daysSinceMonday = (weekdayIndex(data.today) + 6) % 7;
    const Date monday = addDays(data.today, -daysSinceMonday);
    data.weekSeconds = database.secondsBetween(monday, data.today);
    data.previousWeekSeconds = database.secondsBetween(addDays(monday, -7), addDays(monday, -1));
    data.monthSeconds = database.secondsBetween({data.today.year, data.today.month, 1}, data.today);
    data.firstDay = database.firstRecordedDay();
    if (data.firstDay && ! (data.today < *data.firstDay)) {
        const auto recorded = database.studyHistory(*data.firstDay, data.today);
        for (Date day = *data.firstDay; !(data.today < day); day = addDays(day, 1)) {
            const auto found = recorded.find(day);
            const long long seconds = found == recorded.end() ? 0 : found->second;
            data.history.emplace(day, seconds);
            data.allTimeSeconds += seconds;
            if (seconds >= static_cast<long long>(data.settings.streakMinimumMinutes) * 60) {
                ++data.studyDays;
            }
        }
    }

    int run = 0;
    for (const auto& [day, seconds] : data.history) {
        (void)day;
        if (seconds >= static_cast<long long>(data.settings.streakMinimumMinutes) * 60) {
            ++run;
            data.bestStreak = std::max(data.bestStreak, run);
        } else {
            run = 0;
        }
    }

    Date cursor = data.today;
    auto todayIt = data.history.find(cursor);
    if (todayIt == data.history.end() ||
        todayIt->second < static_cast<long long>(data.settings.streakMinimumMinutes) * 60) {
        cursor = addDays(cursor, -1);
    }
    for (;;) {
        const auto entry = data.history.find(cursor);
        if (entry == data.history.end() ||
            entry->second < static_cast<long long>(data.settings.streakMinimumMinutes) * 60) {
            break;
        }
        ++data.currentStreak;
        cursor = addDays(cursor, -1);
    }
    return data;
}

std::string renderCompact(const DashboardData& data) {
    static constexpr std::array<const char*, 8> levels{".", ":", "-", "=", "+", "*", "#", "@"};
    const Date today = data.today;
    const long long goalSeconds = static_cast<long long>(data.settings.dailyGoalMinutes) * 60;
    const long long weekDifference = data.weekSeconds - data.previousWeekSeconds;
    const std::string direction = weekDifference >= 0 ? "UP +" : "DOWN -";
    std::string dailySpark;
    long long dailyPeak = 0;
    std::array<long long, 7> lastSeven{};
    for (int offset = 6; offset >= 0; --offset) {
        const auto found = data.history.find(addDays(today, -offset));
        const auto index = static_cast<std::size_t>(6 - offset);
        if (found != data.history.end()) lastSeven[index] = found->second;
        dailyPeak = std::max(dailyPeak, lastSeven[index]);
    }
    for (const long long value : lastSeven) {
        const auto level = dailyPeak == 0 ? 0 : std::min<std::size_t>(
            7, static_cast<std::size_t>(value * 7 / dailyPeak));
        dailySpark += levels[level];
    }

    std::string monthSpark;
    std::vector<long long> monthValues;
    for (int day = 1; day <= today.day; ++day) {
        const auto found = data.history.find({today.year, today.month, day});
        monthValues.push_back(found == data.history.end() ? 0 : found->second);
    }
    const long long monthPeak = monthValues.empty() ? 0 :
        *std::max_element(monthValues.begin(), monthValues.end());
    for (const long long value : monthValues) {
        const auto level = monthPeak == 0 ? 0 : std::min<std::size_t>(
            7, static_cast<std::size_t>(value * 7 / monthPeak));
        monthSpark += levels[level];
    }

    const int goalPercent = goalSeconds > 0
        ? static_cast<int>(std::min<long long>(100, data.todaySeconds * 100 / goalSeconds)) : 0;
    int completedThisWeek = 0;
    int tasksThisWeek = 0;
    for (const auto& day : data.taskHistory) {
        completedThisWeek += day.completed;
        tasksThisWeek += day.total;
    }
    const int routinePercent = tasksThisWeek > 0
        ? completedThisWeek * 100 / tasksThisWeek : 0;
    std::string first = data.firstDay ? shortDate(*data.firstDay) : "sem registros";
    std::ostringstream output;
    output << "PRODUTIVIDADE | " << weekdayShort(today) << ", " << today.day << " "
           << monthShort(today.month) << "          rotina "
           << data.tasks.size() << " tarefas\n";
    output << "hoje     " << formatDuration(data.todaySeconds, true) << " / "
           << formatDuration(goalSeconds, true) << "  " << goalPercent << "%\n";
    output << "semana   " << formatDuration(data.weekSeconds) << "  " << direction
           << formatDuration(std::llabs(weekDifference)) << '\n';
    output << "7 dias   " << dailySpark << '\n';
    output << "streak   " << data.currentStreak << " dias (recorde " << data.bestStreak << ")\n";
    output << "mes      " << monthSpark << '\n';
    output << "total    " << formatDuration(data.allTimeSeconds) << " | "
           << data.studyDays << " dias desde " << first << '\n';
    output << "rotina   " << (data.taskHistory.empty() ? 0 : data.taskHistory.back().completed)
           << "/" << (data.taskHistory.empty() ? 0 : data.taskHistory.back().total)
           << " hoje | semana " << completedThisWeek << "/" << tasksThisWeek
           << " (" << routinePercent << "%)";
    return output.str();
}

}  // namespace estudos
