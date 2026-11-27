#pragma once

#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "pw/result.hpp"

namespace pw {

struct CsvTable {
  std::vector<std::string> headers;
  std::vector<std::vector<std::string>> rows;

  [[nodiscard]] int column_index(std::string_view name) const noexcept {
    for (size_t i = 0; i < headers.size(); ++i) {
      if (headers[i] == name) return static_cast<int>(i);
    }
    return -1;
  }
};

class CsvReader {
 public:
  [[nodiscard]] static Result<CsvTable> parse_string(std::string_view input) {
    // Strip UTF-8 BOM if present
    if (input.size() >= 3 && static_cast<unsigned char>(input[0]) == 0xEF &&
        static_cast<unsigned char>(input[1]) == 0xBB && static_cast<unsigned char>(input[2]) == 0xBF) {
      input.remove_prefix(3);
    }

    std::vector<std::vector<std::string>> records;
    std::vector<std::string> current_row;
    std::string field;
    bool in_quotes = false;
    bool field_started = false;
    int line = 1;
    int col = 1;

    for (size_t i = 0; i < input.size(); ++i) {
      char c = input[i];
      if (in_quotes) {
        if (c == '"') {
          if (i + 1 < input.size() && input[i + 1] == '"') {
            field.push_back('"');
            ++i;
            ++col;
          } else {
            in_quotes = false;
          }
        } else {
          field.push_back(c);
          if (c == '\n') {
            ++line;
            col = 0;
          }
        }
      } else {
        if (c == '"' && !field_started) {
          in_quotes = true;
          field_started = true;
        } else if (c == ',') {
          current_row.push_back(std::move(field));
          field.clear();
          field_started = false;
        } else if (c == '\r') {
          if (i + 1 < input.size() && input[i + 1] == '\n') {
            ++i;
          }
          current_row.push_back(std::move(field));
          field.clear();
          field_started = false;
          if (!(current_row.size() == 1 && current_row[0].empty())) {
            records.push_back(std::move(current_row));
          }
          current_row.clear();
          ++line;
          col = 0;
        } else if (c == '\n') {
          current_row.push_back(std::move(field));
          field.clear();
          field_started = false;
          if (!(current_row.size() == 1 && current_row[0].empty())) {
            records.push_back(std::move(current_row));
          }
          current_row.clear();
          ++line;
          col = 0;
        } else {
          field.push_back(c);
          field_started = true;
        }
      }
      ++col;
    }

    if (in_quotes) {
      return Result<CsvTable>::fail(ErrorCode::ParseError, "Unterminated quoted field in CSV", line, col);
    }

    if (field_started || !current_row.empty()) {
      current_row.push_back(std::move(field));
      if (!(current_row.size() == 1 && current_row[0].empty())) {
        records.push_back(std::move(current_row));
      }
    }

    if (records.empty()) {
      return Result<CsvTable>::fail(ErrorCode::ParseError, "CSV file is empty", 1, 1);
    }

    CsvTable table;
    table.headers = std::move(records[0]);
    for (size_t r = 1; r < records.size(); ++r) {
      if (records[r].size() != table.headers.size()) {
        return Result<CsvTable>::fail(ErrorCode::ParseError,
                                      "CSV column count mismatch at row " + std::to_string(r + 1),
                                      static_cast<int>(r + 1), 1);
      }
      table.rows.push_back(std::move(records[r]));
    }
    return Result<CsvTable>::ok(std::move(table));
  }

  [[nodiscard]] static Result<CsvTable> parse_file(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
      return Result<CsvTable>::fail(ErrorCode::IoError, "Cannot open CSV file: " + path);
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return parse_string(oss.str());
  }
};

}  // namespace pw
