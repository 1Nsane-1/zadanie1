#pragma once

#include <cctype>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "pw/result.hpp"

namespace pw::json {

struct Value;
using Object = std::map<std::string, Value>;
using Array = std::vector<Value>;

struct Value {
  using Variant = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
  Variant data{nullptr};

  Value() : data(nullptr) {}
  Value(std::nullptr_t) : data(nullptr) {}
  Value(bool b) : data(b) {}
  Value(int i) : data(static_cast<double>(i)) {}
  Value(int64_t i) : data(static_cast<double>(i)) {}
  Value(size_t i) : data(static_cast<double>(i)) {}
  Value(double d) : data(d) {}
  Value(const char* s) : data(std::string(s ? s : "")) {}
  Value(std::string s) : data(std::move(s)) {}
  Value(Array a) : data(std::move(a)) {}
  Value(Object o) : data(std::move(o)) {}

  [[nodiscard]] bool is_null() const noexcept { return std::holds_alternative<std::nullptr_t>(data); }
  [[nodiscard]] bool is_bool() const noexcept { return std::holds_alternative<bool>(data); }
  [[nodiscard]] bool is_number() const noexcept { return std::holds_alternative<double>(data); }
  [[nodiscard]] bool is_string() const noexcept { return std::holds_alternative<std::string>(data); }
  [[nodiscard]] bool is_array() const noexcept { return std::holds_alternative<Array>(data); }
  [[nodiscard]] bool is_object() const noexcept { return std::holds_alternative<Object>(data); }

  [[nodiscard]] std::string as_string(const std::string& def = "") const {
    return is_string() ? std::get<std::string>(data) : def;
  }
  [[nodiscard]] double as_double(double def = 0.0) const {
    return is_number() ? std::get<double>(data) : def;
  }
  [[nodiscard]] int64_t as_int(int64_t def = 0) const {
    return is_number() ? static_cast<int64_t>(std::get<double>(data)) : def;
  }
  [[nodiscard]] bool as_bool(bool def = false) const {
    return is_bool() ? std::get<bool>(data) : def;
  }
  [[nodiscard]] const Array& as_array() const {
    static const Array empty;
    return is_array() ? std::get<Array>(data) : empty;
  }
  [[nodiscard]] const Object& as_object() const {
    static const Object empty;
    return is_object() ? std::get<Object>(data) : empty;
  }

  [[nodiscard]] const Value* find(std::string_view key) const {
    if (!is_object()) return nullptr;
    const auto& obj = std::get<Object>(data);
    auto it = obj.find(std::string(key));
    return it == obj.end() ? nullptr : &it->second;
  }

  [[nodiscard]] std::string get_string(std::string_view key, const std::string& def = "") const {
    if (const auto* v = find(key)) return v->as_string(def);
    return def;
  }

  [[nodiscard]] double get_double(std::string_view key, double def = 0.0) const {
    if (const auto* v = find(key)) return v->as_double(def);
    return def;
  }

  [[nodiscard]] bool get_bool(std::string_view key, bool def = false) const {
    if (const auto* v = find(key)) return v->as_bool(def);
    return def;
  }

  static void escape_str(std::ostringstream& oss, std::string_view s) {
    oss << '"';
    for (unsigned char c : s) {
      switch (c) {
        case '"': oss << "\\\""; break;
        case '\\': oss << "\\\\"; break;
        case '\b': oss << "\\b"; break;
        case '\f': oss << "\\f"; break;
        case '\n': oss << "\\n"; break;
        case '\r': oss << "\\r"; break;
        case '\t': oss << "\\t"; break;
        default:
          if (c < 0x20) {
            oss << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c) << std::dec;
          } else {
            oss << static_cast<char>(c);
          }
      }
    }
    oss << '"';
  }

  [[nodiscard]] std::string dump(int indent = -1, int level = 0) const {
    std::ostringstream oss;
    dump_impl(oss, indent, level);
    return oss.str();
  }

 private:
  void dump_impl(std::ostringstream& oss, int indent, int level) const {
    if (is_null()) {
      oss << "null";
    } else if (is_bool()) {
      oss << (std::get<bool>(data) ? "true" : "false");
    } else if (is_number()) {
      double d = std::get<double>(data);
      if (std::isnan(d) || std::isinf(d)) {
        oss << "null";
      } else if (std::floor(d) == d && std::abs(d) < 1e15) {
        oss << static_cast<int64_t>(d);
      } else {
        oss << std::setprecision(10) << d;
      }
    } else if (is_string()) {
      escape_str(oss, std::get<std::string>(data));
    } else if (is_array()) {
      const auto& arr = std::get<Array>(data);
      if (arr.empty()) {
        oss << "[]";
        return;
      }
      oss << '[';
      for (size_t i = 0; i < arr.size(); ++i) {
        if (i > 0) oss << ',';
        if (indent >= 0) oss << '\n' << std::string(static_cast<size_t>((level + 1) * indent), ' ');
        arr[i].dump_impl(oss, indent, level + 1);
      }
      if (indent >= 0) oss << '\n' << std::string(static_cast<size_t>(level * indent), ' ');
      oss << ']';
    } else if (is_object()) {
      const auto& obj = std::get<Object>(data);
      if (obj.empty()) {
        oss << "{}";
        return;
      }
      oss << '{';
      size_t i = 0;
      for (const auto& [k, v] : obj) {
        if (i++ > 0) oss << ',';
        if (indent >= 0) oss << '\n' << std::string(static_cast<size_t>((level + 1) * indent), ' ');
        escape_str(oss, k);
        oss << (indent >= 0 ? ": " : ":");
        v.dump_impl(oss, indent, level + 1);
      }
      if (indent >= 0) oss << '\n' << std::string(static_cast<size_t>(level * indent), ' ');
      oss << '}';
    }
  }
};

class Parser {
 public:
  explicit Parser(std::string_view input) : src_(input) {}

  [[nodiscard]] Result<Value> parse() {
    skip_ws();
    auto res = parse_value();
    if (!res) return res;
    skip_ws();
    if (pos_ < src_.size()) {
      return Result<Value>::fail(ErrorCode::ParseError, "Trailing characters after JSON value", line_, col_);
    }
    return res;
  }

 private:
  void skip_ws() noexcept {
    while (pos_ < src_.size()) {
      char c = src_[pos_];
      if (c == ' ' || c == '\t' || c == '\r') {
        advance();
      } else if (c == '\n') {
        ++pos_;
        ++line_;
        col_ = 1;
      } else {
        break;
      }
    }
  }

  char advance() noexcept {
    char c = src_[pos_++];
    if (c == '\n') {
      ++line_;
      col_ = 1;
    } else {
      ++col_;
    }
    return c;
  }

  [[nodiscard]] char peek() const noexcept { return pos_ < src_.size() ? src_[pos_] : '\0'; }

  [[nodiscard]] Result<Value> parse_value() {
    skip_ws();
    if (pos_ >= src_.size()) {
      return Result<Value>::fail(ErrorCode::ParseError, "Unexpected end of JSON input", line_, col_);
    }
    char c = peek();
    if (c == '{') return parse_object();
    if (c == '[') return parse_array();
    if (c == '"') {
      auto s = parse_string();
      if (!s) return Result<Value>::fail(s.error().code, s.error().message, s.error().line, s.error().column);
      return Value(std::move(s.value()));
    }
    if (c == 't' && src_.substr(pos_, 4) == "true") {
      for (int i = 0; i < 4; ++i) advance();
      return Value(true);
    }
    if (c == 'f' && src_.substr(pos_, 5) == "false") {
      for (int i = 0; i < 5; ++i) advance();
      return Value(false);
    }
    if (c == 'n' && src_.substr(pos_, 4) == "null") {
      for (int i = 0; i < 4; ++i) advance();
      return Value(nullptr);
    }
    if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
      return parse_number();
    }
    return Result<Value>::fail(ErrorCode::ParseError, std::string("Unexpected token '") + c + "' in JSON", line_, col_);
  }

  [[nodiscard]] Result<std::string> parse_string() {
    int start_line = line_;
    int start_col = col_;
    if (advance() != '"') {
      return Result<std::string>::fail(ErrorCode::ParseError, "Expected '\"'", start_line, start_col);
    }
    std::string out;
    while (pos_ < src_.size()) {
      char c = advance();
      if (c == '"') return out;
      if (c == '\\') {
        if (pos_ >= src_.size()) {
          return Result<std::string>::fail(ErrorCode::ParseError, "Unterminated escape sequence", line_, col_);
        }
        char esc = advance();
        switch (esc) {
          case '"': out.push_back('"'); break;
          case '\\': out.push_back('\\'); break;
          case '/': out.push_back('/'); break;
          case 'b': out.push_back('\b'); break;
          case 'f': out.push_back('\f'); break;
          case 'n': out.push_back('\n'); break;
          case 'r': out.push_back('\r'); break;
          case 't': out.push_back('\t'); break;
          case 'u': {
            if (pos_ + 4 > src_.size()) {
              return Result<std::string>::fail(ErrorCode::ParseError, "Invalid \\uXXXX escape", line_, col_);
            }
            uint32_t cp = 0;
            for (int i = 0; i < 4; ++i) {
              char h = advance();
              cp <<= 4;
              if (h >= '0' && h <= '9') cp |= static_cast<uint32_t>(h - '0');
              else if (h >= 'a' && h <= 'f') cp |= static_cast<uint32_t>(h - 'a' + 10);
              else if (h >= 'A' && h <= 'F') cp |= static_cast<uint32_t>(h - 'A' + 10);
              else return Result<std::string>::fail(ErrorCode::ParseError, "Invalid hex digit in \\uXXXX", line_, col_);
            }
            if (cp <= 0x7F) {
              out.push_back(static_cast<char>(cp));
            } else if (cp <= 0x7FF) {
              out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
              out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else {
              out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
              out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
              out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            break;
          }
          default:
            return Result<std::string>::fail(ErrorCode::ParseError, "Invalid escape character in JSON string", line_, col_);
        }
      } else {
        out.push_back(c);
      }
    }
    return Result<std::string>::fail(ErrorCode::ParseError, "Unterminated JSON string", start_line, start_col);
  }

  [[nodiscard]] Result<Value> parse_number() {
    size_t start = pos_;
    int start_line = line_;
    int start_col = col_;
    if (peek() == '-') advance();
    if (!std::isdigit(static_cast<unsigned char>(peek()))) {
      return Result<Value>::fail(ErrorCode::ParseError, "Invalid JSON number", start_line, start_col);
    }
    while (std::isdigit(static_cast<unsigned char>(peek()))) advance();
    if (peek() == '.') {
      advance();
      if (!std::isdigit(static_cast<unsigned char>(peek()))) {
        return Result<Value>::fail(ErrorCode::ParseError, "Invalid fraction in JSON number", line_, col_);
      }
      while (std::isdigit(static_cast<unsigned char>(peek()))) advance();
    }
    if (peek() == 'e' || peek() == 'E') {
      advance();
      if (peek() == '+' || peek() == '-') advance();
      if (!std::isdigit(static_cast<unsigned char>(peek()))) {
        return Result<Value>::fail(ErrorCode::ParseError, "Invalid exponent in JSON number", line_, col_);
      }
      while (std::isdigit(static_cast<unsigned char>(peek()))) advance();
    }
    std::string num_str(src_.substr(start, pos_ - start));
    char* end_ptr = nullptr;
    double val = std::strtod(num_str.c_str(), &end_ptr);
    if (end_ptr != num_str.c_str() + num_str.size()) {
      return Result<Value>::fail(ErrorCode::ParseError, "Failed to parse JSON number", start_line, start_col);
    }
    return Value(val);
  }

  [[nodiscard]] Result<Value> parse_array() {
    advance();
    Array arr;
    skip_ws();
    if (peek() == ']') {
      advance();
      return Value(std::move(arr));
    }
    while (true) {
      auto elem = parse_value();
      if (!elem) return elem;
      arr.push_back(std::move(elem.value()));
      skip_ws();
      if (peek() == ',') {
        advance();
        continue;
      }
      if (peek() == ']') {
        advance();
        return Value(std::move(arr));
      }
      return Result<Value>::fail(ErrorCode::ParseError, "Expected ',' or ']' in JSON array", line_, col_);
    }
  }

  [[nodiscard]] Result<Value> parse_object() {
    advance();
    Object obj;
    skip_ws();
    if (peek() == '}') {
      advance();
      return Value(std::move(obj));
    }
    while (true) {
      skip_ws();
      if (peek() != '"') {
        return Result<Value>::fail(ErrorCode::ParseError, "Expected object key string", line_, col_);
      }
      auto key = parse_string();
      if (!key) return Result<Value>::fail(key.error().code, key.error().message, key.error().line, key.error().column);
      skip_ws();
      if (peek() != ':') {
        return Result<Value>::fail(ErrorCode::ParseError, "Expected ':' after JSON object key", line_, col_);
      }
      advance();
      auto val = parse_value();
      if (!val) return val;
      obj[std::move(key.value())] = std::move(val.value());
      skip_ws();
      if (peek() == ',') {
        advance();
        continue;
      }
      if (peek() == '}') {
        advance();
        return Value(std::move(obj));
      }
      return Result<Value>::fail(ErrorCode::ParseError, "Expected ',' or '}' in JSON object", line_, col_);
    }
  }

  std::string_view src_;
  size_t pos_{0};
  int line_{1};
  int col_{1};
};

[[nodiscard]] inline Result<Value> parse(std::string_view input) {
  Parser p(input);
  return p.parse();
}

[[nodiscard]] inline Result<Value> parse_file(const std::string& path) {
  std::ifstream ifs(path, std::ios::binary);
  if (!ifs.is_open()) {
    return Result<Value>::fail(ErrorCode::IoError, "Cannot open JSON file: " + path);
  }
  std::ostringstream oss;
  oss << ifs.rdbuf();
  return parse(oss.str());
}

}  // namespace pw::json
