#include "estudos/date.hpp"

#include <array>
#include <cstdio>
#include <tuple>

namespace estudos {

bool operator<(const Date& left, const Date& right) noexcept {
    return std::tie(left.year, left.month, left.day) <
           std::tie(right.year, right.month, right.day);
}

namespace {

std::tm localTime(std::time_t timestamp) {
    std::tm result{};
    localtime_r(&timestamp, &result);
    return result;
}

}  // namespace

Date localDateNow() {
    return localDateFromTimestamp(std::time(nullptr));
}

Date localDateFromTimestamp(std::time_t timestamp) {
    const std::tm value = localTime(timestamp);
    return {value.tm_year + 1900, value.tm_mon + 1, value.tm_mday};
}

Date addDays(Date date, int days) {
    std::tm value{};
    value.tm_year = date.year - 1900;
    value.tm_mon = date.month - 1;
    value.tm_mday = date.day + days;
    value.tm_hour = 12;
    value.tm_isdst = -1;
    const std::time_t timestamp = std::mktime(&value);
    return localDateFromTimestamp(timestamp);
}

std::time_t localDayStart(Date date) {
    std::tm value{};
    value.tm_year = date.year - 1900;
    value.tm_mon = date.month - 1;
    value.tm_mday = date.day;
    value.tm_isdst = -1;
    return std::mktime(&value);
}

std::string isoDate(Date date) {
    char buffer[16]{};
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d",
                  date.year, date.month, date.day);
    return buffer;
}

std::string weekdayShort(Date date) {
    static constexpr std::array<const char*, 7> names{
        "dom", "seg", "ter", "qua", "qui", "sex", "sab"};
    std::tm value{};
    value.tm_year = date.year - 1900;
    value.tm_mon = date.month - 1;
    value.tm_mday = date.day;
    value.tm_hour = 12;
    value.tm_isdst = -1;
    std::mktime(&value);
    return names[static_cast<std::size_t>(value.tm_wday)];
}

std::string monthShort(int month) {
    static constexpr std::array<const char*, 12> names{
        "jan", "fev", "mar", "abr", "mai", "jun",
        "jul", "ago", "set", "out", "nov", "dez"};
    if (month < 1 || month > 12) return "???";
    return names[static_cast<std::size_t>(month - 1)];
}

std::string formatDuration(long long seconds, bool padded) {
    seconds = seconds < 0 ? 0 : seconds;
    const long long hours = seconds / 3600;
    const long long minutes = (seconds / 60) % 60;
    char buffer[48]{};
    if (padded) {
        std::snprintf(buffer, sizeof(buffer), "%02lldh %02lldm", hours, minutes);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%lldh %02lldm", hours, minutes);
    }
    return buffer;
}

}  // namespace estudos
