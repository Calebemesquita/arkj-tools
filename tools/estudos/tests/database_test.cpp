#include "estudos/database.hpp"

#include <sqlite3.h>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using estudos::Date;

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
            ("estudos-tests-" + std::to_string(nonce));
        std::filesystem::create_directories(path_);
    }
    ~TemporaryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }
    const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Function>
void requireInvalidArgument(Function&& function, const std::string& message) {
    try {
        function();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error(message);
}

void execSql(sqlite3* db, const char* sql) {
    char* error = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &error) != SQLITE_OK) {
        const std::string message = error ? error : sqlite3_errmsg(db);
        sqlite3_free(error);
        throw std::runtime_error("SQLite test setup failed: " + message);
    }
}

void insertInterval(const std::filesystem::path& path, long long start,
                    long long finish) {
    sqlite3* db = nullptr;
    if (sqlite3_open(path.c_str(), &db) != SQLITE_OK) {
        const std::string message = db ? sqlite3_errmsg(db) : "unknown SQLite error";
        if (db) sqlite3_close(db);
        throw std::runtime_error("Could not open test database: " + message);
    }
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db,
            "INSERT INTO intervalos(inicio, fim) VALUES (?, ?)",
            -1, &statement, nullptr) != SQLITE_OK) {
        const std::string message = sqlite3_errmsg(db);
        sqlite3_close(db);
        throw std::runtime_error("Could not prepare test interval: " + message);
    }
    sqlite3_bind_int64(statement, 1, static_cast<sqlite3_int64>(start));
    sqlite3_bind_int64(statement, 2, static_cast<sqlite3_int64>(finish));
    if (sqlite3_step(statement) != SQLITE_DONE) {
        const std::string message = sqlite3_errmsg(db);
        sqlite3_finalize(statement);
        sqlite3_close(db);
        throw std::runtime_error("Could not insert test interval: " + message);
    }
    sqlite3_finalize(statement);
    sqlite3_close(db);
}

void testDailyTasksAndHistory(const std::filesystem::path& path) {
    const Date today = estudos::localDateNow();
    const Date tomorrow = estudos::addDays(today, 1);
    estudos::Database database(path);

    const auto initial = database.tasksOn(today);
    const std::vector<std::string> expected{
        "Ano bíblico", "LeetCode", "Hack The Box", "Treino PHP",
        "Mínimo 1 commit", "Duolingo"};
    require(initial.size() == expected.size(), "The default task count must be six.");
    for (std::size_t index = 0; index < expected.size(); ++index) {
        require(initial[index].name == expected[index], "Default task order changed.");
        require(!initial[index].complete, "Default tasks must start unchecked.");
    }

    const int firstTask = initial.front().id;
    require(database.toggleTask(firstTask, today), "First toggle must check the task.");
    require(database.taskProgress(today).completed == 1,
            "A checked task must count toward today's progress.");
    require(!database.toggleTask(firstTask, today), "Second toggle must uncheck the task.");
    require(database.taskProgress(today).completed == 0,
            "Unchecking a task must update today's progress.");
    require(database.toggleTask(firstTask, today), "Task can be checked again.");

    const auto tomorrowTasks = database.tasksOn(tomorrow);
    require(tomorrowTasks.size() == expected.size(), "Default tasks must repeat tomorrow.");
    for (const auto& task : tomorrowTasks) {
        require(!task.complete, "Today's check must not carry into tomorrow.");
    }

    const int customTask = database.addTask("Revisar anotações");
    require(database.toggleTask(customTask, today), "New tasks can be checked today.");
    database.archiveTask(customTask, tomorrow);
    require(database.tasksOn(tomorrow).size() == expected.size(),
            "Archived tasks must be hidden starting on their archive date.");
    require(database.taskProgress(today).completed == 2 &&
            database.taskProgress(today).total == 7,
            "Archiving must preserve the previous day's completion and denominator.");

    const auto history = database.taskProgressBetween(today, tomorrow);
    require(history.size() == 2, "A two day request must return two daily summaries.");
    require(history[0].completed == 2 && history[0].total == 7,
            "History must include completed tasks and tasks active that day.");
    require(history[1].completed == 0 && history[1].total == 6,
            "The next day must start unchecked with the archived task removed.");
}

void testStudyHistoryAcrossMidnight(const std::filesystem::path& path) {
    estudos::Database database(path);
    const Date first = estudos::addDays(estudos::localDateNow(), -3);
    const Date second = estudos::addDays(first, 1);
    const long long midnight = static_cast<long long>(estudos::localDayStart(second));
    insertInterval(path, midnight - 1800, midnight + 1800);

    const auto history = database.studyHistory(first, second);
    require(history.size() == 2, "A session spanning midnight must produce two days.");
    require(history.at(first) == 1800, "The first day must receive its half-hour.");
    require(history.at(second) == 1800, "The second day must receive its half-hour.");
}

void testLegacyDatabaseMigration(const std::filesystem::path& path) {
    sqlite3* db = nullptr;
    if (sqlite3_open(path.c_str(), &db) != SQLITE_OK) {
        const std::string message = db ? sqlite3_errmsg(db) : "unknown SQLite error";
        if (db) sqlite3_close(db);
        throw std::runtime_error("Could not create legacy database: " + message);
    }
    execSql(db,
        "CREATE TABLE intervalos (id INTEGER PRIMARY KEY, inicio INTEGER NOT NULL, "
        "fim INTEGER, conteudo TEXT, CHECK (fim IS NULL OR fim >= inicio));"
        "CREATE TABLE estado (id INTEGER PRIMARY KEY CHECK(id=1), conteudo_ativo TEXT, "
        "conteudo_desde INTEGER, intervalo_id INTEGER, ultimo_heartbeat INTEGER, "
        "pausado INTEGER NOT NULL DEFAULT 0, "
        "FOREIGN KEY(intervalo_id) REFERENCES intervalos(id));");
    sqlite3_close(db);

    const Date recordedDay = estudos::addDays(estudos::localDateNow(), -2);
    const long long recordedStart =
        static_cast<long long>(estudos::localDayStart(recordedDay)) + 3600;
    insertInterval(path, recordedStart, recordedStart + 1800);
    db = nullptr;
    if (sqlite3_open(path.c_str(), &db) != SQLITE_OK) {
        const std::string message = db ? sqlite3_errmsg(db) : "unknown SQLite error";
        if (db) sqlite3_close(db);
        throw std::runtime_error("Could not reopen legacy database: " + message);
    }
    execSql(db,
        "INSERT INTO estado(id, conteudo_ativo, conteudo_desde, intervalo_id, "
        "ultimo_heartbeat, pausado) VALUES (1, 'legacy-label', 123, 1, 456, 0);");
    sqlite3_close(db);

    estudos::Database migrated(path);
    const auto tasks = migrated.tasksOn(estudos::localDateNow());
    require(tasks.size() == 6, "Opening a legacy database must add the routine defaults.");
    require(migrated.state().intervalId == std::optional<long long>(1) &&
            migrated.state().lastHeartbeat == std::optional<long long>(456),
            "Migration must preserve the legacy collector's active interval.");
    require(migrated.secondsOn(recordedDay) == 1800,
            "Migration must preserve recorded study time from the old schema.");
}

void testTaskValidation(const std::filesystem::path& path) {
    estudos::Database database(path);
    const Date today = estudos::localDateNow();
    requireInvalidArgument(
        [&database, today] { database.toggleTask(9999, today); },
        "An unknown task must not be markable.");
    requireInvalidArgument(
        [&database, today] { database.archiveTask(9999, today); },
        "An unknown task must not be archivable.");
    requireInvalidArgument(
        [&database] { database.addTask("   "); },
        "A whitespace-only task name must be rejected.");
    requireInvalidArgument(
        [&database] { database.addTask(std::string(81, 'x')); },
        "Task names longer than the documented limit must be rejected.");
    require(database.tasksOn(today).size() == 6,
            "Rejected commands must leave the default task list unchanged.");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) {
            throw std::invalid_argument("Expected one named test case.");
        }
        const std::string_view name(argv[1]);
        TemporaryDirectory directory;
        if (name == "daily_tasks") {
            testDailyTasksAndHistory(directory.path() / "routine.db");
        } else if (name == "study_history") {
            testStudyHistoryAcrossMidnight(directory.path() / "study.db");
        } else if (name == "legacy_migration") {
            testLegacyDatabaseMigration(directory.path() / "legacy.db");
        } else if (name == "task_validation") {
            testTaskValidation(directory.path() / "validation.db");
        } else {
            throw std::invalid_argument("Unknown test case.");
        }
        std::cout << name << " passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Database test failed: " << error.what() << '\n';
        return 1;
    }
}
