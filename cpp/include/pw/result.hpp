#pragma once

#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace pw {

enum class ErrorCode {
  Ok = 0,
  IoError,
  ParseError,
  DatabaseError,
  GitError,
  ValidationError,
  Cancelled
};

struct Error {
  ErrorCode code{ErrorCode::ValidationError};
  std::string message;
  int line{0};
  int column{0};

  [[nodiscard]] std::string formatted() const {
    if (line > 0) {
      return "[line " + std::to_string(line) + ":" + std::to_string(column) + "] " + message;
    }
    return message;
  }
};

template <typename T>
class [[nodiscard]] Result {
 public:
  Result(T val) : storage_(std::move(val)) {}
  Result(Error err) : storage_(std::move(err)) {}

  [[nodiscard]] static Result<T> ok(T val) { return Result<T>(std::move(val)); }
  [[nodiscard]] static Result<T> fail(ErrorCode code, std::string msg, int line = 0, int col = 0) {
    return Result<T>(Error{code, std::move(msg), line, col});
  }

  [[nodiscard]] bool has_value() const noexcept { return std::holds_alternative<T>(storage_); }
  [[nodiscard]] explicit operator bool() const noexcept { return has_value(); }

  [[nodiscard]] const T& value() const& { return std::get<T>(storage_); }
  [[nodiscard]] T& value() & { return std::get<T>(storage_); }
  [[nodiscard]] T&& value() && { return std::get<T>(std::move(storage_)); }

  [[nodiscard]] const Error& error() const& { return std::get<Error>(storage_); }

 private:
  std::variant<T, Error> storage_;
};

template <>
class [[nodiscard]] Result<void> {
 public:
  Result() : err_(std::nullopt) {}
  Result(Error err) : err_(std::move(err)) {}

  [[nodiscard]] static Result<void> ok() { return Result<void>(); }
  [[nodiscard]] static Result<void> fail(ErrorCode code, std::string msg, int line = 0, int col = 0) {
    return Result<void>(Error{code, std::move(msg), line, col});
  }

  [[nodiscard]] bool has_value() const noexcept { return !err_.has_value(); }
  [[nodiscard]] explicit operator bool() const noexcept { return has_value(); }
  [[nodiscard]] const Error& error() const& { return *err_; }

 private:
  std::optional<Error> err_;
};

}  // namespace pw
