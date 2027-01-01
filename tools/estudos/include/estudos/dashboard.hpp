#pragma once

#include "estudos/database.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace estudos {

struct Settings {
    int idleMinutes{5};
    int dailyGoalMinutes{180};
    int streakMinimumMinutes{10};
};

struct DashboardData {
    Date today;
    TrackerState state;
    Settings settings;
    long long todaySeconds{};
    long long weekSeconds{};
    long long previousWeekSeconds{};
    long long monthSeconds{};
    long long allTimeSeconds{};
    int studyDays{};
    int currentStreak{};
    int bestStreak{};
    std::optional<Date> firstDay;
    std::map<Date, long long> history;
    std::vector<DailyTask> tasks;
    std::vector<DailyProgress> taskHistory;
};

Settings loadSettings();
DashboardData buildDashboard(Database& database);
std::string renderCompact(const DashboardData& data);

}  // namespace estudos
