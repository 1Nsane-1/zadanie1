#pragma once

#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>

namespace pw {

enum class LogLevel { Debug, Info, Warn, Error };

class Logger {
 public:
  static Logger& instance() {
    static Logger inst;
    return inst;
  }

  void set_log_file(const std::string& path) {
    std::lock_guard<std::mutex> lock(mu_);
    file_.open(path, std::ios::app);
  }

  void set_quiet(bool q) {
    std::lock_guard<std::mutex> lock(mu_);
    quiet_ = q;
  }

  void log(LogLevel lvl, std::string_view component, std::string_view msg) {
    std::lock_guard<std::mutex> lock(mu_);
    auto now = std::chrono::system_clock::now();
    auto tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_val{};
#ifdef _WIN32
    localtime_s(&tm_val, &tt);
#else
    localtime_r(&tt, &tm_val);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm_val, "%Y-%m-%d %H:%M:%S") << " [" << level_str(lvl) << "] [" << component << "] " << msg
        << '\n';
    const std::string line = oss.str();
    if (!quiet_) {
      std::cerr << line;
    }
    if (file_.is_open()) {
      file_ << line;
      file_.flush();
    }
  }

 private:
  Logger() = default;

  [[nodiscard]] static const char* level_str(LogLevel lvl) noexcept {
    switch (lvl) {
      case LogLevel::Debug: return "DEBUG";
      case LogLevel::Info: return "INFO";
      case LogLevel::Warn: return "WARN";
      case LogLevel::Error: return "ERROR";
    }
    return "INFO";
  }

  std::mutex mu_;
  std::ofstream file_;
  bool quiet_{true};
};

}  // namespace pw
