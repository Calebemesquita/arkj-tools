#pragma once

#include "estudos/date.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

struct sqlite3;

namespace estudos {

struct TrackerState {
    std::optional<long long> intervalId;
    std::optional<long long> lastHeartbeat;
    bool paused{};
};

struct DailyTask {
    int id{};
    std::string name;
    int order{};
    bool complete{};
};

struct DailyProgress {
    Date day;
    int completed{};
    int total{};
};

class Database {
public:
    explicit Database(std::filesystem::path path);
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    static std::filesystem::path defaultPath();
    const std::filesystem::path& path() const noexcept { return path_; }

    TrackerState state() const;
    long long secondsOn(Date day) const;
    long long secondsBetween(Date first, Date last) const;
    std::map<Date, long long> studyHistory(Date first, Date last) const;
    std::optional<Date> firstRecordedDay() const;
    std::vector<DailyTask> tasksOn(Date day) const;
    DailyProgress taskProgress(Date day) const;
    std::vector<DailyProgress> taskProgressBetween(Date first, Date last) const;
    bool toggleTask(int taskId, Date day);
    int addTask(const std::string& name);
    void archiveTask(int taskId, Date day);
    void startCollectorSession();
    void setCollectorPaused(bool paused, long long transitionTime,
                            long long heartbeatTime);
    void collectorHeartbeat(long long timestamp);
    void stopCollectorSession(long long timestamp);

private:
    std::filesystem::path path_;
    sqlite3* connection_{};

    void initialize();
};

}  // namespace estudos
