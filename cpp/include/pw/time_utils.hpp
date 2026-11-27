#pragma once

#include <chrono>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>

#include "pw/result.hpp"
#include "pw/types.hpp"

namespace pw::time_utils {

[[nodiscard]] inline Result<TimePoint> parse_iso8601(std::string_view sv) {
  if (sv.size() < 19) {
    return Result<TimePoint>::fail(ErrorCode::ParseError, "Invalid ISO-8601 timestamp: " + std::string(sv));
  }
  int year = 0, mon = 0, day = 0, hour = 0, min = 0, sec = 0;
  try {
    year = std::stoi(std::string(sv.substr(0, 4)));
    mon = std::stoi(std::string(sv.substr(5, 2)));
    day = std::stoi(std::string(sv.substr(8, 2)));
    hour = std::stoi(std::string(sv.substr(11, 2)));
    min = std::stoi(std::string(sv.substr(14, 2)));
    sec = std::stoi(std::string(sv.substr(17, 2)));
  } catch (...) {
    return Result<TimePoint>::fail(ErrorCode::ParseError, "Malformed date components: " + std::string(sv));
  }

  std::tm tm_val{};
  tm_val.tm_year = year - 1900;
  tm_val.tm_mon = mon - 1;
  tm_val.tm_mday = day;
  tm_val.tm_hour = hour;
  tm_val.tm_min = min;
  tm_val.tm_sec = sec;
  tm_val.tm_isdst = 0;

#ifdef _WIN32
  std::time_t utc_t = _mkgmtime(&tm_val);
#else
  std::time_t utc_t = timegm(&tm_val);
#endif
  if (utc_t == static_cast<std::time_t>(-1)) {
    return Result<TimePoint>::fail(ErrorCode::ParseError, "Out-of-range ISO-8601 timestamp: " + std::string(sv));
  }

  // Parse timezone offset if present (e.g. +03:00 or -05:00 or Z)
  int tz_offset_sec = 0;
  size_t tz_pos = sv.find_first_of("+-Z", 19);
  if (tz_pos != std::string_view::npos && sv[tz_pos] != 'Z') {
    char sign = sv[tz_pos];
    if (tz_pos + 6 <= sv.size()) {
      int oh = std::stoi(std::string(sv.substr(tz_pos + 1, 2)));
      int om = std::stoi(std::string(sv.substr(tz_pos + 4, 2)));
      tz_offset_sec = (oh * 3600 + om * 60) * (sign == '+' ? 1 : -1);
    }
  }
  utc_t -= tz_offset_sec;
  return Result<TimePoint>::ok(std::chrono::system_clock::from_time_t(utc_t));
}

[[nodiscard]] inline std::string to_iso8601_utc(TimePoint tp) {
  std::time_t tt = std::chrono::system_clock::to_time_t(tp);
  std::tm tm_val{};
#ifdef _WIN32
  gmtime_s(&tm_val, &tt);
#else
  gmtime_r(&tt, &tm_val);
#endif
  std::ostringstream oss;
  oss << std::put_time(&tm_val, "%Y-%m-%dT%H:%M:%SZ");
  return oss.str();
}

[[nodiscard]] inline double hours_between(TimePoint a, TimePoint b) noexcept {
  return std::chrono::duration<double, std::ratio<3600>>(b - a).count();
}

}  // namespace pw::time_utils
