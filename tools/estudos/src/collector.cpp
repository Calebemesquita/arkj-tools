#include "estudos/collector.hpp"

#include "estudos/dashboard.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>
#include <thread>

#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace estudos {
namespace {

volatile std::sig_atomic_t stopRequested = 0;

void requestStop(int) {
    stopRequested = 1;
}

long long unixSeconds(std::chrono::system_clock::time_point value) {
    return std::chrono::duration_cast<std::chrono::seconds>(
        value.time_since_epoch()).count();
}

std::optional<long long> x11IdleMilliseconds() {
    const char* display = std::getenv("DISPLAY");
    if (!display || !*display) return std::nullopt;

    int descriptors[2]{};
    if (pipe(descriptors) != 0) return std::nullopt;
    const pid_t child = fork();
    if (child < 0) {
        close(descriptors[0]);
        close(descriptors[1]);
        return std::nullopt;
    }
    if (child == 0) {
        close(descriptors[0]);
        if (dup2(descriptors[1], STDOUT_FILENO) < 0) _exit(127);
        close(descriptors[1]);
        execlp("xprintidle", "xprintidle", static_cast<char*>(nullptr));
        _exit(127);
    }

    close(descriptors[1]);
    pollfd descriptor{descriptors[0], POLLIN | POLLHUP, 0};
    const int ready = poll(&descriptor, 1, 1500);
    char output[64]{};
    ssize_t count = 0;
    if (ready > 0) count = read(descriptors[0], output, sizeof(output) - 1);
    close(descriptors[0]);
    if (ready <= 0) kill(child, SIGKILL);

    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    if (ready <= 0 || count <= 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return std::nullopt;
    }
    output[count] = '\0';
    char* end = nullptr;
    errno = 0;
    const long long result = std::strtoll(output, &end, 10);
    if (errno != 0 || end == output || result < 0) return std::nullopt;
    return result;
}

}  // namespace

int runCollector(Database& database) {
    const auto lockPath = database.path().parent_path() / "daemon.lock";
    const int lock = open(lockPath.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lock < 0) {
        std::cerr << "Não foi possível abrir o bloqueio do coletor: "
                  << std::strerror(errno) << '\n';
        return 1;
    }
    if (flock(lock, LOCK_EX | LOCK_NB) != 0) {
        std::cerr << "Outro coletor já está usando este banco.\n";
        close(lock);
        return 1;
    }

    const auto settings = loadSettings();
    const long long idleThreshold = static_cast<long long>(settings.idleMinutes) * 60'000;
    const bool hasDisplay = std::getenv("DISPLAY") && *std::getenv("DISPLAY");
    if (!hasDisplay) {
        std::cerr << "DISPLAY indisponível; pausa por ociosidade desativada.\n";
    }

    struct sigaction action{};
    action.sa_handler = requestStop;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);

    database.startCollectorSession();
    std::cout << "Coletor C++ iniciado; heartbeat a cada 15 segundos.\n" << std::flush;

    auto previousWall = std::chrono::system_clock::now();
    auto previousMonotonic = std::chrono::steady_clock::now();
    bool idleWarningShown = false;
    while (!stopRequested) {
        for (int second = 0; second < 15 && !stopRequested; ++second) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        if (stopRequested) break;

        const auto wall = std::chrono::system_clock::now();
        const auto monotonic = std::chrono::steady_clock::now();
        const long long now = unixSeconds(wall);
        const double wallElapsed = std::chrono::duration<double>(wall - previousWall).count();
        const double monotonicElapsed =
            std::chrono::duration<double>(monotonic - previousMonotonic).count();
        const auto idle = x11IdleMilliseconds();

        if (wallElapsed - monotonicElapsed > 2.0) {
            const auto current = database.state();
            const long long recoveryTime = current.lastHeartbeat.value_or(unixSeconds(previousWall));
            database.setCollectorPaused(true, recoveryTime, now);
            if (!idle || *idle < idleThreshold) {
                database.setCollectorPaused(false, now, now);
            }
        } else if (idle) {
            idleWarningShown = false;
            if (*idle >= idleThreshold) {
                const long long pauseAt = std::max(
                    unixSeconds(previousWall), now - (*idle - idleThreshold) / 1000);
                database.setCollectorPaused(true, pauseAt, now);
            } else {
                database.setCollectorPaused(false, now, now);
            }
        } else {
            database.collectorHeartbeat(now);
            if (hasDisplay && !idleWarningShown) {
                std::cerr << "xprintidle indisponível; pausa por ociosidade desativada.\n";
                idleWarningShown = true;
            }
        }

        previousWall = wall;
        previousMonotonic = monotonic;
    }

    database.stopCollectorSession(unixSeconds(std::chrono::system_clock::now()));
    close(lock);
    std::cout << "Coletor C++ encerrado.\n";
    return 0;
}

}  // namespace estudos
