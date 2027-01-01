#pragma once

#include <ctime>
#include <string>

namespace estudos {

struct Date {
    int year{};
    int month{};
    int day{};

    friend bool operator==(const Date&, const Date&) = default;
    friend bool operator<(const Date& left, const Date& right) noexcept;
};

Date localDateNow();
Date localDateFromTimestamp(std::time_t timestamp);
Date addDays(Date date, int days);
std::time_t localDayStart(Date date);
std::string isoDate(Date date);
std::string weekdayShort(Date date);
std::string monthShort(int month);
std::string formatDuration(long long seconds, bool padded = false);

}  // namespace estudos
