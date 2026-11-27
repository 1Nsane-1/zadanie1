#pragma once

#include <cctype>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "pw/result.hpp"
#include "pw/types.hpp"

namespace pw {

enum class TokenKind {
  Eof,
  Ident,
  String,
  Number,
  DurationHours,
  LBrace,
  RBrace,
  LBracket,
  RBracket,
  Arrow,      // ->
  FatArrow,   // =>
  Equals,     // =
  Comma,      // ,
  Semicolon   // ;
};

struct Token {
  TokenKind kind{TokenKind::Eof};
  std::string text;
  int line{1};
  int column{1};
};

class DslLexer {
 public:
  explicit DslLexer(std::string_view src) : src_(src) {}

  [[nodiscard]] Result<std::vector<Token>> tokenize() {
    std::vector<Token> tokens;
    while (pos_ < src_.size()) {
      skip_ws_and_comments();
      if (pos_ >= src_.size()) break;

      int tok_line = line_;
      int tok_col = col_;
      char c = peek();

      if (c == '{') { advance(); tokens.push_back({TokenKind::LBrace, "{", tok_line, tok_col}); continue; }
      if (c == '}') { advance(); tokens.push_back({TokenKind::RBrace, "}", tok_line, tok_col}); continue; }
      if (c == '[') { advance(); tokens.push_back({TokenKind::LBracket, "[", tok_line, tok_col}); continue; }
      if (c == ']') { advance(); tokens.push_back({TokenKind::RBracket, "]", tok_line, tok_col}); continue; }
      if (c == ',') { advance(); tokens.push_back({TokenKind::Comma, ",", tok_line, tok_col}); continue; }
      if (c == ';') { advance(); tokens.push_back({TokenKind::Semicolon, ";", tok_line, tok_col}); continue; }

      if (c == '-' && peek(1) == '>') {
        advance(); advance();
        tokens.push_back({TokenKind::Arrow, "->", tok_line, tok_col});
        continue;
      }
      if (c == '=' && peek(1) == '>') {
        advance(); advance();
        tokens.push_back({TokenKind::FatArrow, "=>", tok_line, tok_col});
        continue;
      }
      if (c == '=') {
        advance();
        tokens.push_back({TokenKind::Equals, "=", tok_line, tok_col});
        continue;
      }
      if (c == '"') {
        advance();
        std::string s;
        while (pos_ < src_.size() && peek() != '"') {
          if (peek() == '\n') {
            return Result<std::vector<Token>>::fail(ErrorCode::ParseError, "Unterminated string literal in DSL", tok_line, tok_col);
          }
          s.push_back(advance());
        }
        if (pos_ >= src_.size()) {
          return Result<std::vector<Token>>::fail(ErrorCode::ParseError, "Unterminated string literal in DSL", tok_line, tok_col);
        }
        advance();
        tokens.push_back({TokenKind::String, std::move(s), tok_line, tok_col});
        continue;
      }
      if (std::isdigit(static_cast<unsigned char>(c))) {
        std::string num;
        while (pos_ < src_.size() && (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '.')) {
          num.push_back(advance());
        }
        if (pos_ < src_.size() && peek() == 'h') {
          advance();
          tokens.push_back({TokenKind::DurationHours, std::move(num), tok_line, tok_col});
        } else {
          tokens.push_back({TokenKind::Number, std::move(num), tok_line, tok_col});
        }
        continue;
      }
      if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
        std::string id;
        while (pos_ < src_.size() && (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_')) {
          id.push_back(advance());
        }
        tokens.push_back({TokenKind::Ident, std::move(id), tok_line, tok_col});
        continue;
      }

      return Result<std::vector<Token>>::fail(
          ErrorCode::ParseError, std::string("Unexpected character '") + c + "' in To-Be DSL", tok_line, tok_col);
    }
    tokens.push_back({TokenKind::Eof, "", line_, col_});
    return Result<std::vector<Token>>::ok(std::move(tokens));
  }

 private:
  [[nodiscard]] char peek(size_t offset = 0) const noexcept {
    return (pos_ + offset < src_.size()) ? src_[pos_ + offset] : '\0';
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

  void skip_ws_and_comments() noexcept {
    while (pos_ < src_.size()) {
      char c = peek();
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        advance();
      } else if (c == '#' || (c == '/' && peek(1) == '/')) {
        while (pos_ < src_.size() && peek() != '\n') advance();
      } else {
        break;
      }
    }
  }

  std::string_view src_;
  size_t pos_{0};
  int line_{1};
  int col_{1};
};

// Hand-written recursive-descent parser for ProcessWeaver To-Be DSL
class DslParser {
 public:
  [[nodiscard]] static Result<ToBeModel> parse_string(std::string_view src) {
    DslLexer lexer(src);
    auto tok_res = lexer.tokenize();
    if (!tok_res) return Result<ToBeModel>::fail(tok_res.error().code, tok_res.error().message, tok_res.error().line, tok_res.error().column);
    DslParser parser(std::move(tok_res.value()));
    return parser.parse_program();
  }

  [[nodiscard]] static Result<ToBeModel> parse_file(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
      return Result<ToBeModel>::fail(ErrorCode::IoError, "Cannot open DSL file: " + path);
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return parse_string(oss.str());
  }

 private:
  explicit DslParser(std::vector<Token> toks) : tokens_(std::move(toks)) {}

  [[nodiscard]] const Token& cur() const noexcept { return tokens_[idx_]; }

  const Token& advance() noexcept {
    const Token& t = tokens_[idx_];
    if (idx_ + 1 < tokens_.size()) ++idx_;
    return t;
  }

  [[nodiscard]] bool match(TokenKind k) noexcept {
    if (cur().kind == k) {
      advance();
      return true;
    }
    return false;
  }

  [[nodiscard]] Result<Token> expect(TokenKind k, std::string_view msg) {
    if (cur().kind != k) {
      return Result<Token>::fail(ErrorCode::ParseError,
                                 std::string(msg) + " (found '" + cur().text + "')",
                                 cur().line, cur().column);
    }
    return Result<Token>::ok(advance());
  }

  [[nodiscard]] Result<ToBeModel> parse_program() {
    auto kw = expect(TokenKind::Ident, "Expected 'process' declaration");
    if (!kw) return Result<ToBeModel>::fail(kw.error().code, kw.error().message, kw.error().line, kw.error().column);
    if (kw.value().text != "process") {
      return Result<ToBeModel>::fail(ErrorCode::ParseError, "Expected keyword 'process'", kw.value().line, kw.value().column);
    }

    auto name_tok = expect(TokenKind::String, "Expected process name string");
    if (!name_tok) return Result<ToBeModel>::fail(name_tok.error().code, name_tok.error().message, name_tok.error().line, name_tok.error().column);

    ToBeModel model;
    model.name = name_tok.value().text;
    model.version = "1.0";

    if (cur().kind == TokenKind::Ident && cur().text == "version") {
      advance();
      auto ver_tok = expect(TokenKind::String, "Expected version string");
      if (!ver_tok) return Result<ToBeModel>::fail(ver_tok.error().code, ver_tok.error().message, ver_tok.error().line, ver_tok.error().column);
      model.version = ver_tok.value().text;
    }

    auto lb = expect(TokenKind::LBrace, "Expected '{' to open process block");
    if (!lb) return Result<ToBeModel>::fail(lb.error().code, lb.error().message, lb.error().line, lb.error().column);

    std::set<std::string> acts;
    while (cur().kind != TokenKind::RBrace && cur().kind != TokenKind::Eof) {
      auto stmt_res = parse_statement(model, acts);
      if (!stmt_res) return Result<ToBeModel>::fail(stmt_res.error().code, stmt_res.error().message, stmt_res.error().line, stmt_res.error().column);
    }

    auto rb = expect(TokenKind::RBrace, "Expected '}' to close process block");
    if (!rb) return Result<ToBeModel>::fail(rb.error().code, rb.error().message, rb.error().line, rb.error().column);

    if (cur().kind != TokenKind::Eof) {
      return Result<ToBeModel>::fail(ErrorCode::ParseError, "Unexpected trailing tokens after '}'", cur().line, cur().column);
    }

    if (model.rules.empty()) {
      return Result<ToBeModel>::fail(ErrorCode::ValidationError, "To-Be model defines zero workflow transitions", 1, 1);
    }
    for (const auto& a : acts) model.all_activities.push_back(a);
    return Result<ToBeModel>::ok(std::move(model));
  }

  [[nodiscard]] Result<void> parse_statement(ToBeModel& model, std::set<std::string>& acts) {
    auto kw = expect(TokenKind::Ident, "Expected statement keyword (sla, role, stage, parallel, branch, join)");
    if (!kw) return Result<void>::fail(kw.error().code, kw.error().message, kw.error().line, kw.error().column);

    const std::string& k = kw.value().text;
    if (k == "sla") {
      return parse_sla(model);
    }
    if (k == "role") {
      return parse_role(model, acts);
    }
    if (k == "stage") {
      return parse_stage(model, acts, kw.value());
    }
    if (k == "parallel") {
      return parse_parallel(model, acts, kw.value());
    }
    if (k == "branch") {
      return parse_branch(model, acts, kw.value());
    }
    if (k == "join") {
      return parse_join(model, acts, kw.value());
    }
    return Result<void>::fail(ErrorCode::ParseError, "Unknown DSL keyword '" + k + "'", kw.value().line, kw.value().column);
  }

  [[nodiscard]] Result<void> parse_sla(ToBeModel& model) {
    auto key_tok = expect(TokenKind::Ident, "Expected SLA parameter name");
    if (!key_tok) return Result<void>::fail(key_tok.error().code, key_tok.error().message, key_tok.error().line, key_tok.error().column);
    auto eq = expect(TokenKind::Equals, "Expected '=' after SLA name");
    if (!eq) return Result<void>::fail(eq.error().code, eq.error().message, eq.error().line, eq.error().column);

    if (cur().kind != TokenKind::DurationHours && cur().kind != TokenKind::Number) {
      return Result<void>::fail(ErrorCode::ParseError, "Expected duration (e.g. 12h) or numeric SLA value", cur().line, cur().column);
    }
    Token val_tok = advance();
    double v = std::stod(val_tok.text);

    const std::string& key = key_tok.value().text;
    if (key == "default_review_wait") model.sla.default_review_wait_h = v;
    else if (key == "critical_module_review") model.sla.critical_module_review_h = v;
    else if (key == "max_lead_time") model.sla.max_lead_time_h = v;
    else if (key == "max_assignment_idle") model.sla.max_assignment_idle_h = v;
    else if (key == "max_rework_cycles") model.sla.max_rework_cycles = static_cast<int>(v);
    else {
      return Result<void>::fail(ErrorCode::ValidationError, "Unknown SLA metric '" + key + "'", key_tok.value().line, key_tok.value().column);
    }

    auto semi = expect(TokenKind::Semicolon, "Expected ';' after SLA statement");
    if (!semi) return Result<void>::fail(semi.error().code, semi.error().message, semi.error().line, semi.error().column);
    return Result<void>::ok();
  }

  [[nodiscard]] Result<void> parse_role(ToBeModel& model, std::set<std::string>& acts) {
    auto role_tok = expect(TokenKind::Ident, "Expected role identifier");
    if (!role_tok) return Result<void>::fail(role_tok.error().code, role_tok.error().message, role_tok.error().line, role_tok.error().column);
    auto handles = expect(TokenKind::Ident, "Expected 'handles' keyword");
    if (!handles || handles.value().text != "handles") {
      return Result<void>::fail(ErrorCode::ParseError, "Expected 'handles' after role name", cur().line, cur().column);
    }
    auto list_res = parse_ident_list();
    if (!list_res) return Result<void>::fail(list_res.error().code, list_res.error().message, list_res.error().line, list_res.error().column);
    for (const auto& a : list_res.value()) {
      model.role_activities[role_tok.value().text].push_back(a);
      acts.insert(a);
    }
    auto semi = expect(TokenKind::Semicolon, "Expected ';' after role declaration");
    if (!semi) return Result<void>::fail(semi.error().code, semi.error().message, semi.error().line, semi.error().column);
    return Result<void>::ok();
  }

  [[nodiscard]] Result<void> parse_stage(ToBeModel& model, std::set<std::string>& acts, const Token& kw) {
    auto src_tok = expect(TokenKind::Ident, "Expected source activity");
    if (!src_tok) return Result<void>::fail(src_tok.error().code, src_tok.error().message, src_tok.error().line, src_tok.error().column);
    auto arr = expect(TokenKind::Arrow, "Expected '->' in stage transition");
    if (!arr) return Result<void>::fail(arr.error().code, arr.error().message, arr.error().line, arr.error().column);
    auto dst_tok = expect(TokenKind::Ident, "Expected target activity");
    if (!dst_tok) return Result<void>::fail(dst_tok.error().code, dst_tok.error().message, dst_tok.error().line, dst_tok.error().column);
    auto semi = expect(TokenKind::Semicolon, "Expected ';' after stage transition");
    if (!semi) return Result<void>::fail(semi.error().code, semi.error().message, semi.error().line, semi.error().column);

    acts.insert(src_tok.value().text);
    acts.insert(dst_tok.value().text);
    model.rules.push_back({ToBeRule::Kind::Stage, {src_tok.value().text}, {dst_tok.value().text}, "", kw.line, kw.column});
    return Result<void>::ok();
  }

  [[nodiscard]] Result<void> parse_parallel(ToBeModel& model, std::set<std::string>& acts, const Token& kw) {
    auto src_tok = expect(TokenKind::Ident, "Expected source activity before '->'");
    if (!src_tok) return Result<void>::fail(src_tok.error().code, src_tok.error().message, src_tok.error().line, src_tok.error().column);
    auto arr = expect(TokenKind::Arrow, "Expected '->' in parallel gateway");
    if (!arr) return Result<void>::fail(arr.error().code, arr.error().message, arr.error().line, arr.error().column);
    auto targets = parse_ident_list();
    if (!targets) return Result<void>::fail(targets.error().code, targets.error().message, targets.error().line, targets.error().column);
    if (targets.value().size() < 2) {
      return Result<void>::fail(ErrorCode::ValidationError, "Parallel gateway must list at least 2 target branches", kw.line, kw.column);
    }
    auto semi = expect(TokenKind::Semicolon, "Expected ';' after parallel gateway");
    if (!semi) return Result<void>::fail(semi.error().code, semi.error().message, semi.error().line, semi.error().column);

    acts.insert(src_tok.value().text);
    for (const auto& t : targets.value()) acts.insert(t);
    model.rules.push_back({ToBeRule::Kind::Parallel, {src_tok.value().text}, targets.value(), "", kw.line, kw.column});
    return Result<void>::ok();
  }

  [[nodiscard]] Result<void> parse_branch(ToBeModel& model, std::set<std::string>& acts, const Token& kw) {
    auto src_tok = expect(TokenKind::Ident, "Expected gateway source activity");
    if (!src_tok) return Result<void>::fail(src_tok.error().code, src_tok.error().message, src_tok.error().line, src_tok.error().column);
    auto arr = expect(TokenKind::Arrow, "Expected '->' before branch block");
    if (!arr) return Result<void>::fail(arr.error().code, arr.error().message, arr.error().line, arr.error().column);
    auto lb = expect(TokenKind::LBrace, "Expected '{' for branch cases");
    if (!lb) return Result<void>::fail(lb.error().code, lb.error().message, lb.error().line, lb.error().column);

    acts.insert(src_tok.value().text);
    while (cur().kind != TokenKind::RBrace && cur().kind != TokenKind::Eof) {
      auto when_kw = expect(TokenKind::Ident, "Expected 'when' inside branch block");
      if (!when_kw || when_kw.value().text != "when") {
        return Result<void>::fail(ErrorCode::ParseError, "Expected 'when' clause in branch block", cur().line, cur().column);
      }
      auto cond_tok = expect(TokenKind::String, "Expected branch condition label string");
      if (!cond_tok) return Result<void>::fail(cond_tok.error().code, cond_tok.error().message, cond_tok.error().line, cond_tok.error().column);
      auto fat = expect(TokenKind::FatArrow, "Expected '=>' after branch condition");
      if (!fat) return Result<void>::fail(fat.error().code, fat.error().message, fat.error().line, fat.error().column);

      auto first_act = expect(TokenKind::Ident, "Expected target activity in branch");
      if (!first_act) return Result<void>::fail(first_act.error().code, first_act.error().message, first_act.error().line, first_act.error().column);

      std::string prev = src_tok.value().text;
      std::string cur_act = first_act.value().text;
      acts.insert(cur_act);
      model.rules.push_back({ToBeRule::Kind::Branch, {prev}, {cur_act}, cond_tok.value().text, when_kw.value().line, when_kw.value().column});

      while (match(TokenKind::Arrow)) {
        auto next_act = expect(TokenKind::Ident, "Expected chained activity after '->'");
        if (!next_act) return Result<void>::fail(next_act.error().code, next_act.error().message, next_act.error().line, next_act.error().column);
        acts.insert(next_act.value().text);
        model.rules.push_back({ToBeRule::Kind::Branch, {cur_act}, {next_act.value().text}, cond_tok.value().text, next_act.value().line, next_act.value().column});
        cur_act = next_act.value().text;
      }

      auto semi = expect(TokenKind::Semicolon, "Expected ';' after when branch");
      if (!semi) return Result<void>::fail(semi.error().code, semi.error().message, semi.error().line, semi.error().column);
    }
    auto rb = expect(TokenKind::RBrace, "Expected '}' closing branch block");
    if (!rb) return Result<void>::fail(rb.error().code, rb.error().message, rb.error().line, rb.error().column);
    (void)kw;
    return Result<void>::ok();
  }

  [[nodiscard]] Result<void> parse_join(ToBeModel& model, std::set<std::string>& acts, const Token& kw) {
    auto srcs = parse_ident_list();
    if (!srcs) return Result<void>::fail(srcs.error().code, srcs.error().message, srcs.error().line, srcs.error().column);
    if (srcs.value().size() < 2) {
      return Result<void>::fail(ErrorCode::ValidationError, "Join gateway requires at least 2 source branches", kw.line, kw.column);
    }
    auto arr = expect(TokenKind::Arrow, "Expected '->' after join sources");
    if (!arr) return Result<void>::fail(arr.error().code, arr.error().message, arr.error().line, arr.error().column);
    auto dst = expect(TokenKind::Ident, "Expected join target activity");
    if (!dst) return Result<void>::fail(dst.error().code, dst.error().message, dst.error().line, dst.error().column);
    auto semi = expect(TokenKind::Semicolon, "Expected ';' after join statement");
    if (!semi) return Result<void>::fail(semi.error().code, semi.error().message, semi.error().line, semi.error().column);

    for (const auto& s : srcs.value()) acts.insert(s);
    acts.insert(dst.value().text);
    model.rules.push_back({ToBeRule::Kind::Join, srcs.value(), {dst.value().text}, "", kw.line, kw.column});
    return Result<void>::ok();
  }

  [[nodiscard]] Result<std::vector<std::string>> parse_ident_list() {
    auto lb = expect(TokenKind::LBracket, "Expected '[' to start identifier list");
    if (!lb) return Result<std::vector<std::string>>::fail(lb.error().code, lb.error().message, lb.error().line, lb.error().column);
    std::vector<std::string> items;
    if (cur().kind != TokenKind::RBracket) {
      while (true) {
        auto id = expect(TokenKind::Ident, "Expected identifier in list");
        if (!id) return Result<std::vector<std::string>>::fail(id.error().code, id.error().message, id.error().line, id.error().column);
        items.push_back(id.value().text);
        if (!match(TokenKind::Comma)) break;
      }
    }
    auto rb = expect(TokenKind::RBracket, "Expected ']' to close identifier list");
    if (!rb) return Result<std::vector<std::string>>::fail(rb.error().code, rb.error().message, rb.error().line, rb.error().column);
    return Result<std::vector<std::string>>::ok(std::move(items));
  }

  std::vector<Token> tokens_;
  size_t idx_{0};
};

}  // namespace pw
