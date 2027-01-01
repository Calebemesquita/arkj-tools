#include "estudos/database.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <stdexcept>
#include <system_error>
#include <string_view>

namespace estudos {
namespace {

[[noreturn]] void fail(sqlite3* db, const std::string& context) {
    throw std::runtime_error(context + ": " + sqlite3_errmsg(db));
}

void execute(sqlite3* db, const char* sql) {
    char* message = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &message) != SQLITE_OK) {
        const std::string detail = message ? message : sqlite3_errmsg(db);
        sqlite3_free(message);
        throw std::runtime_error("SQLite: " + detail);
    }
}

class Statement {
public:
    Statement(sqlite3* db, const char* sql) : db_(db) {
        if (sqlite3_prepare_v2(db_, sql, -1, &statement_, nullptr) != SQLITE_OK) {
            fail(db_, "Não foi possível preparar consulta");
        }
    }
    ~Statement() { sqlite3_finalize(statement_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    sqlite3_stmt* get() const noexcept { return statement_; }
    void bind(int index, long long value) {
        if (sqlite3_bind_int64(statement_, index, static_cast<sqlite3_int64>(value)) != SQLITE_OK) {
            fail(db_, "Não foi possível vincular número à consulta");
        }
    }
    void bind(int index, const std::string& value) {
        if (sqlite3_bind_text(statement_, index, value.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK) {
            fail(db_, "Não foi possível vincular texto à consulta");
        }
    }
    int step() {
        const int result = sqlite3_step(statement_);
        if (result != SQLITE_ROW && result != SQLITE_DONE) fail(db_, "Consulta SQLite falhou");
        return result;
    }

private:
    sqlite3* db_{};
    sqlite3_stmt* statement_{};
};

std::optional<long long> columnInteger(sqlite3_stmt* statement, int column) {
    if (sqlite3_column_type(statement, column) == SQLITE_NULL) return std::nullopt;
    return static_cast<long long>(sqlite3_column_int64(statement, column));
}

long long boundedSeconds(sqlite3* db, Date first, Date last,
                         long long clipStart, long long clipEnd) {
    const long long start = std::max<long long>(
        static_cast<long long>(localDayStart(first)), clipStart);
    const long long end = std::min<long long>(
        static_cast<long long>(localDayStart(addDays(last, 1))), clipEnd);
    if (end <= start) return 0;

    Statement query(db,
        "SELECT COALESCE(SUM(MAX(0, MIN(COALESCE(fim, ?), ?) - "
        "MAX(inicio, ?))), 0) FROM intervalos "
        "WHERE inicio < ? AND COALESCE(fim, ?) > ?");
    const long long now = static_cast<long long>(std::time(nullptr));
    query.bind(1, now);
    query.bind(2, end);
    query.bind(3, start);
    query.bind(4, end);
    query.bind(5, now);
    query.bind(6, start);
    query.step();
    return static_cast<long long>(sqlite3_column_int64(query.get(), 0));
}

}  // namespace

Database::Database(std::filesystem::path path) : path_(std::move(path)) {
    std::error_code error;
    if (!path_.parent_path().empty()) {
        std::filesystem::create_directories(path_.parent_path(), error);
    }
    if (error) throw std::runtime_error("Não foi possível criar a pasta do banco: " + error.message());
    const int result = sqlite3_open_v2(path_.c_str(), &connection_,
                                       SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                                       nullptr);
    if (result != SQLITE_OK) {
        const std::string message = connection_ ? sqlite3_errmsg(connection_) : "sem detalhes";
        if (connection_) sqlite3_close(connection_);
        connection_ = nullptr;
        throw std::runtime_error("Não foi possível abrir o banco: " + message);
    }
    sqlite3_busy_timeout(connection_, 5000);
    initialize();
}

Database::~Database() {
    if (connection_) sqlite3_close(connection_);
}

std::filesystem::path Database::defaultPath() {
    if (const char* overridePath = std::getenv("ESTUDOS_DB"); overridePath && *overridePath) {
        return overridePath;
    }
    if (const char* dataDirectory = std::getenv("ESTUDOS_DATA_DIR");
        dataDirectory && *dataDirectory) {
        return std::filesystem::path(dataDirectory) / "estudos.db";
    }
    const char* home = std::getenv("HOME");
    if (!home || !*home) throw std::runtime_error("A variável HOME não está definida.");
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / "estudos" / "estudos.db";
    }
    return std::filesystem::path(home) / ".local" / "share" / "estudos" / "estudos.db";
}

void Database::initialize() {
    execute(connection_, "PRAGMA foreign_keys = ON;");
    execute(connection_, "PRAGMA journal_mode = WAL;");
    execute(connection_,
        "CREATE TABLE IF NOT EXISTS intervalos ("
        "id INTEGER PRIMARY KEY, inicio INTEGER NOT NULL, fim INTEGER,"
        "CHECK (fim IS NULL OR fim >= inicio));"
        "CREATE INDEX IF NOT EXISTS idx_intervalos_inicio ON intervalos(inicio);"
        "CREATE TABLE IF NOT EXISTS estado ("
        "id INTEGER PRIMARY KEY CHECK (id = 1), intervalo_id INTEGER, ultimo_heartbeat INTEGER,"
        "pausado INTEGER NOT NULL DEFAULT 0,"
        "FOREIGN KEY (intervalo_id) REFERENCES intervalos(id));"
        "CREATE TABLE IF NOT EXISTS tarefas_diarias ("
        "id INTEGER PRIMARY KEY, nome TEXT NOT NULL, ordem INTEGER NOT NULL,"
        "criada_em TEXT NOT NULL, arquivada_em TEXT);"
        "CREATE INDEX IF NOT EXISTS idx_tarefas_diarias_datas "
        "ON tarefas_diarias(criada_em, arquivada_em, ordem);"
        "CREATE TABLE IF NOT EXISTS marcacoes_diarias ("
        "tarefa_id INTEGER NOT NULL, dia TEXT NOT NULL, marcado_em INTEGER NOT NULL,"
        "PRIMARY KEY(tarefa_id, dia),"
        "FOREIGN KEY (tarefa_id) REFERENCES tarefas_diarias(id));"
        "CREATE INDEX IF NOT EXISTS idx_marcacoes_diarias_dia "
        "ON marcacoes_diarias(dia);"
    );

    // Keep existing study history while opening databases created by the first version.
    struct Column { const char* name; const char* declaration; };
    constexpr Column required[] = {
        {"intervalo_id", "INTEGER"},
        {"ultimo_heartbeat", "INTEGER"}, {"pausado", "INTEGER NOT NULL DEFAULT 0"}};
    for (const auto& column : required) {
        const std::string sql = "PRAGMA table_info(estado)";
        Statement info(connection_, sql.c_str());
        bool exists = false;
        while (info.step() == SQLITE_ROW) {
            const auto* name = sqlite3_column_text(info.get(), 1);
            if (name && std::string_view(column.name) ==
                            reinterpret_cast<const char*>(name)) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            const std::string alter = std::string("ALTER TABLE estado ADD COLUMN ") +
                column.name + " " + column.declaration;
            execute(connection_, alter.c_str());
        }
    }
    execute(connection_,
        "INSERT OR IGNORE INTO estado(id, intervalo_id, ultimo_heartbeat, pausado) "
        "VALUES (1, NULL, NULL, 0);");

    bool needsDefaults = false;
    {
        Statement count(connection_, "SELECT COUNT(*) FROM tarefas_diarias");
        count.step();
        needsDefaults = sqlite3_column_int(count.get(), 0) == 0;
    }
    if (needsDefaults) {
        static constexpr std::array<std::string_view, 6> defaults{
            "Ano bíblico", "LeetCode", "Hack The Box", "Treino PHP",
            "Mínimo 1 commit", "Duolingo"};
        const std::string today = isoDate(localDateNow());
        for (std::size_t index = 0; index < defaults.size(); ++index) {
            Statement insert(connection_,
                "INSERT INTO tarefas_diarias(nome, ordem, criada_em) VALUES (?, ?, ?)");
            insert.bind(1, std::string(defaults[index]));
            insert.bind(2, static_cast<long long>(index));
            insert.bind(3, today);
            insert.step();
        }
    }
}

TrackerState Database::state() const {
    Statement query(connection_,
        "SELECT intervalo_id, ultimo_heartbeat, pausado "
        "FROM estado WHERE id = 1");
    if (query.step() != SQLITE_ROW) return {};
    return {columnInteger(query.get(), 0), columnInteger(query.get(), 1),
            sqlite3_column_int(query.get(), 2) != 0};
}

long long Database::secondsOn(Date day) const {
    return boundedSeconds(connection_, day, day, 0,
                          static_cast<long long>(std::time(nullptr)));
}

long long Database::secondsBetween(Date first, Date last) const {
    if (last < first) return 0;
    return boundedSeconds(connection_, first, last, 0,
                          static_cast<long long>(std::time(nullptr)));
}

std::map<Date, long long> Database::studyHistory(Date first, Date last) const {
    std::map<Date, long long> history;
    if (last < first) return history;

    const long long rangeStart = static_cast<long long>(localDayStart(first));
    const long long now = static_cast<long long>(std::time(nullptr));
    const long long rangeEnd = std::min<long long>(
        static_cast<long long>(localDayStart(addDays(last, 1))), now);
    if (rangeEnd <= rangeStart) return history;

    Statement query(connection_,
        "SELECT inicio, fim FROM intervalos "
        "WHERE inicio < ? AND COALESCE(fim, ?) > ? ORDER BY inicio");
    query.bind(1, rangeEnd);
    query.bind(2, now);
    query.bind(3, rangeStart);
    while (query.step() == SQLITE_ROW) {
        long long cursor = std::max<long long>(
            sqlite3_column_int64(query.get(), 0), rangeStart);
        const long long finish = std::min<long long>(
            sqlite3_column_type(query.get(), 1) == SQLITE_NULL
                ? now : sqlite3_column_int64(query.get(), 1),
            rangeEnd);
        while (cursor < finish) {
            const Date day = localDateFromTimestamp(static_cast<std::time_t>(cursor));
            const long long nextDay = static_cast<long long>(localDayStart(addDays(day, 1)));
            const long long segmentEnd = std::min(finish, nextDay);
            history[day] += segmentEnd - cursor;
            cursor = segmentEnd;
        }
    }
    return history;
}

std::optional<Date> Database::firstRecordedDay() const {
    Statement query(connection_, "SELECT MIN(inicio) FROM intervalos");
    query.step();
    if (sqlite3_column_type(query.get(), 0) == SQLITE_NULL) return std::nullopt;
    const auto timestamp = static_cast<std::time_t>(sqlite3_column_int64(query.get(), 0));
    return localDateFromTimestamp(timestamp);
}

std::vector<DailyTask> Database::tasksOn(Date day) const {
    std::vector<DailyTask> tasks;
    const std::string date = isoDate(day);
    Statement query(connection_,
        "SELECT t.id, t.nome, t.ordem, c.tarefa_id IS NOT NULL "
        "FROM tarefas_diarias t LEFT JOIN marcacoes_diarias c "
        "ON c.tarefa_id = t.id AND c.dia = ? "
        "WHERE t.criada_em <= ? AND (t.arquivada_em IS NULL OR t.arquivada_em > ?) "
        "ORDER BY t.ordem, t.id");
    query.bind(1, date);
    query.bind(2, date);
    query.bind(3, date);
    while (query.step() == SQLITE_ROW) {
        const auto* text = sqlite3_column_text(query.get(), 1);
        tasks.push_back({sqlite3_column_int(query.get(), 0),
                         text ? reinterpret_cast<const char*>(text) : "",
                         sqlite3_column_int(query.get(), 2),
                         sqlite3_column_int(query.get(), 3) != 0});
    }
    return tasks;
}

DailyProgress Database::taskProgress(Date day) const {
    const std::string date = isoDate(day);
    Statement query(connection_,
        "SELECT COUNT(t.id), COUNT(c.tarefa_id) FROM tarefas_diarias t "
        "LEFT JOIN marcacoes_diarias c ON c.tarefa_id = t.id AND c.dia = ? "
        "WHERE t.criada_em <= ? AND (t.arquivada_em IS NULL OR t.arquivada_em > ?)");
    query.bind(1, date);
    query.bind(2, date);
    query.bind(3, date);
    query.step();
    return {day, sqlite3_column_int(query.get(), 1), sqlite3_column_int(query.get(), 0)};
}

std::vector<DailyProgress> Database::taskProgressBetween(Date first, Date last) const {
    std::vector<DailyProgress> history;
    if (last < first) return history;

    struct ActivePeriod {
        std::string starts;
        std::optional<std::string> ends;
    };
    std::vector<ActivePeriod> periods;
    const std::string firstDate = isoDate(first);
    const std::string lastDate = isoDate(last);
    {
        Statement query(connection_,
            "SELECT criada_em, arquivada_em FROM tarefas_diarias "
            "WHERE criada_em <= ? AND (arquivada_em IS NULL OR arquivada_em > ?)");
        query.bind(1, lastDate);
        query.bind(2, firstDate);
        while (query.step() == SQLITE_ROW) {
            const auto* startText = sqlite3_column_text(query.get(), 0);
            if (!startText) continue;
            ActivePeriod period;
            period.starts = reinterpret_cast<const char*>(startText);
            if (sqlite3_column_type(query.get(), 1) != SQLITE_NULL) {
                const auto* endText = sqlite3_column_text(query.get(), 1);
                if (endText) period.ends = reinterpret_cast<const char*>(endText);
            }
            periods.push_back(std::move(period));
        }
    }

    std::map<std::string, int> completedByDay;
    {
        Statement query(connection_,
            "SELECT c.dia, COUNT(*) FROM marcacoes_diarias c "
            "JOIN tarefas_diarias t ON t.id = c.tarefa_id "
            "WHERE c.dia >= ? AND c.dia <= ? AND t.criada_em <= c.dia "
            "AND (t.arquivada_em IS NULL OR t.arquivada_em > c.dia) "
            "GROUP BY c.dia");
        query.bind(1, firstDate);
        query.bind(2, lastDate);
        while (query.step() == SQLITE_ROW) {
            const auto* dayText = sqlite3_column_text(query.get(), 0);
            if (dayText) {
                completedByDay.emplace(reinterpret_cast<const char*>(dayText),
                                       sqlite3_column_int(query.get(), 1));
            }
        }
    }

    for (Date day = first; !(last < day); day = addDays(day, 1)) {
        const std::string date = isoDate(day);
        const int total = static_cast<int>(std::count_if(
            periods.begin(), periods.end(), [&date](const ActivePeriod& period) {
                return period.starts <= date && (!period.ends || *period.ends > date);
            }));
        const auto completed = completedByDay.find(date);
        history.push_back({day, completed == completedByDay.end() ? 0 : completed->second,
                           total});
    }
    return history;
}

bool Database::toggleTask(int taskId, Date day) {
    const std::string date = isoDate(day);
    execute(connection_, "BEGIN IMMEDIATE");
    try {
        {
            Statement active(connection_,
                "SELECT 1 FROM tarefas_diarias WHERE id = ? AND criada_em <= ? "
                "AND (arquivada_em IS NULL OR arquivada_em > ?)");
            active.bind(1, taskId);
            active.bind(2, date);
            active.bind(3, date);
            if (active.step() != SQLITE_ROW) {
                throw std::invalid_argument("Tarefa não existe ou não está ativa hoje.");
            }
        }

        bool wasComplete = false;
        {
            Statement existing(connection_,
                "SELECT 1 FROM marcacoes_diarias WHERE tarefa_id = ? AND dia = ?");
            existing.bind(1, taskId);
            existing.bind(2, date);
            wasComplete = existing.step() == SQLITE_ROW;
        }
        if (wasComplete) {
            Statement remove(connection_,
                "DELETE FROM marcacoes_diarias WHERE tarefa_id = ? AND dia = ?");
            remove.bind(1, taskId);
            remove.bind(2, date);
            remove.step();
        } else {
            Statement insert(connection_,
                "INSERT INTO marcacoes_diarias(tarefa_id, dia, marcado_em) VALUES (?, ?, ?)");
            insert.bind(1, taskId);
            insert.bind(2, date);
            insert.bind(3, static_cast<long long>(std::time(nullptr)));
            insert.step();
        }
        execute(connection_, "COMMIT");
        return !wasComplete;
    } catch (...) {
        sqlite3_exec(connection_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

int Database::addTask(const std::string& name) {
    const bool blank = std::all_of(name.begin(), name.end(), [](unsigned char character) {
        return std::isspace(character) != 0;
    });
    if (blank || name.size() > 80) {
        throw std::invalid_argument("Use um nome de tarefa entre 1 e 80 bytes.");
    }
    Statement insert(connection_,
        "INSERT INTO tarefas_diarias(nome, ordem, criada_em) "
        "VALUES (?, COALESCE((SELECT MAX(ordem) + 1 FROM tarefas_diarias), 0), ?)");
    insert.bind(1, name);
    insert.bind(2, isoDate(localDateNow()));
    insert.step();
    return static_cast<int>(sqlite3_last_insert_rowid(connection_));
}

void Database::archiveTask(int taskId, Date day) {
    Statement update(connection_,
        "UPDATE tarefas_diarias SET arquivada_em = ? "
        "WHERE id = ? AND arquivada_em IS NULL AND criada_em <= ?");
    const std::string date = isoDate(day);
    update.bind(1, date);
    update.bind(2, taskId);
    update.bind(3, date);
    update.step();
    if (sqlite3_changes(connection_) == 0) {
        throw std::invalid_argument("Tarefa não encontrada ou já removida.");
    }
}

void Database::startCollectorSession() {
    const long long now = static_cast<long long>(std::time(nullptr));
    execute(connection_, "BEGIN IMMEDIATE");
    try {
        const TrackerState previous = state();
        if (previous.intervalId) {
            const long long recoveryTime = previous.lastHeartbeat.value_or(now);
            Statement recover(connection_,
                "UPDATE intervalos SET fim = MAX(inicio, ?) "
                "WHERE id = ? AND fim IS NULL");
            recover.bind(1, recoveryTime);
            recover.bind(2, *previous.intervalId);
            recover.step();
        }

        Statement reset(connection_,
            "UPDATE estado SET intervalo_id = NULL, ultimo_heartbeat = ?, "
            "pausado = 0 WHERE id = 1");
        reset.bind(1, now);
        reset.step();

        Statement open(connection_,
            "INSERT INTO intervalos(inicio, fim) VALUES (?, NULL)");
        open.bind(1, now);
        open.step();
        const long long intervalId = static_cast<long long>(sqlite3_last_insert_rowid(connection_));
        Statement stateUpdate(connection_,
            "UPDATE estado SET intervalo_id = ?, ultimo_heartbeat = ? WHERE id = 1");
        stateUpdate.bind(1, intervalId);
        stateUpdate.bind(2, now);
        stateUpdate.step();
        execute(connection_, "COMMIT");
    } catch (...) {
        sqlite3_exec(connection_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

void Database::setCollectorPaused(bool paused, long long transitionTime,
                                  long long heartbeatTime) {
    execute(connection_, "BEGIN IMMEDIATE");
    try {
        const TrackerState current = state();
        if (paused && !current.paused) {
            if (current.intervalId) {
                Statement close(connection_,
                    "UPDATE intervalos SET fim = MAX(inicio, ?) "
                    "WHERE id = ? AND fim IS NULL");
                close.bind(1, transitionTime);
                close.bind(2, *current.intervalId);
                close.step();
            }
            Statement update(connection_,
                "UPDATE estado SET intervalo_id = NULL, pausado = 1, "
                "ultimo_heartbeat = ? WHERE id = 1");
            update.bind(1, heartbeatTime);
            update.step();
        } else if (!paused && current.paused) {
            Statement open(connection_,
                "INSERT INTO intervalos(inicio, fim) VALUES (?, NULL)");
            open.bind(1, transitionTime);
            open.step();
            const long long intervalId = static_cast<long long>(sqlite3_last_insert_rowid(connection_));
            Statement update(connection_,
                "UPDATE estado SET intervalo_id = ?, pausado = 0, "
                "ultimo_heartbeat = ? WHERE id = 1");
            update.bind(1, intervalId);
            update.bind(2, heartbeatTime);
            update.step();
        } else {
            Statement update(connection_,
                "UPDATE estado SET ultimo_heartbeat = ? WHERE id = 1");
            update.bind(1, heartbeatTime);
            update.step();
        }
        execute(connection_, "COMMIT");
    } catch (...) {
        sqlite3_exec(connection_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

void Database::collectorHeartbeat(long long timestamp) {
    Statement update(connection_,
        "UPDATE estado SET ultimo_heartbeat = ? WHERE id = 1");
    update.bind(1, timestamp);
    update.step();
}

void Database::stopCollectorSession(long long timestamp) {
    execute(connection_, "BEGIN IMMEDIATE");
    try {
        const TrackerState current = state();
        if (current.intervalId) {
            Statement close(connection_,
                "UPDATE intervalos SET fim = MAX(inicio, ?) "
                "WHERE id = ? AND fim IS NULL");
            close.bind(1, timestamp);
            close.bind(2, *current.intervalId);
            close.step();
        }
        Statement update(connection_,
            "UPDATE estado SET intervalo_id = NULL, ultimo_heartbeat = ?, "
            "pausado = 0 WHERE id = 1");
        update.bind(1, timestamp);
        update.step();
        execute(connection_, "COMMIT");
    } catch (...) {
        sqlite3_exec(connection_, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

}  // namespace estudos
