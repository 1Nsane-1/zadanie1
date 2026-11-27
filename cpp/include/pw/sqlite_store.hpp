#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "pw/result.hpp"
#include "pw/time_utils.hpp"
#include "pw/types.hpp"

#ifdef PW_USE_SYSTEM_SQLITE
#include <sqlite3.h>
#else
#include <dlfcn.h>
#endif

namespace pw {

#ifndef PW_USE_SYSTEM_SQLITE
// Dynamic ABI-stable loader for libsqlite3.so.0 on Linux without requiring -dev headers
struct sqlite3;
struct sqlite3_stmt;
constexpr int SQLITE_OK = 0;
constexpr int SQLITE_ROW = 100;
constexpr int SQLITE_DONE = 101;
constexpr int SQLITE_OPEN_READWRITE = 0x00000002;
constexpr int SQLITE_OPEN_CREATE = 0x00000004;
using sqlite3_destructor_type = void (*)(void*);
#define PW_SQLITE_TRANSIENT ((pw::sqlite3_destructor_type)(-1))

struct SqliteApi {
  void* handle{nullptr};
  int (*open_v2)(const char*, sqlite3**, int, const char*){nullptr};
  int (*close_v2)(sqlite3*){nullptr};
  int (*exec)(sqlite3*, const char*, int (*)(void*, int, char**, char**), void*, char**){nullptr};
  void (*free_fn)(void*){nullptr};
  const char* (*errmsg)(sqlite3*){nullptr};
  int (*prepare_v2)(sqlite3*, const char*, int, sqlite3_stmt**, const char**){nullptr};
  int (*step)(sqlite3_stmt*){nullptr};
  int (*finalize)(sqlite3_stmt*){nullptr};
  int (*reset)(sqlite3_stmt*){nullptr};
  int (*bind_text)(sqlite3_stmt*, int, const char*, int, sqlite3_destructor_type){nullptr};
  int (*bind_int64)(sqlite3_stmt*, int, int64_t){nullptr};
  int (*bind_int)(sqlite3_stmt*, int, int){nullptr};
  const unsigned char* (*column_text)(sqlite3_stmt*, int){nullptr};
  int64_t (*column_int64)(sqlite3_stmt*, int){nullptr};
  int (*column_int)(sqlite3_stmt*, int){nullptr};
  int (*changes)(sqlite3*){nullptr};

  static Result<SqliteApi*> instance() {
    static SqliteApi api;
    static bool initialized = false;
    static std::string init_err;
    if (!initialized) {
      initialized = true;
      api.handle = dlopen("libsqlite3.so.0", RTLD_LAZY);
      if (!api.handle) api.handle = dlopen("libsqlite3.so", RTLD_LAZY);
      if (!api.handle) {
        init_err = "Failed to load libsqlite3.so.0 via dlopen";
        return Result<SqliteApi*>::fail(ErrorCode::DatabaseError, init_err);
      }
      auto load = [&](auto& fn, const char* sym) -> bool {
        fn = reinterpret_cast<std::decay_t<decltype(fn)>>(dlsym(api.handle, sym));
        return fn != nullptr;
      };
      if (!load(api.open_v2, "sqlite3_open_v2") || !load(api.close_v2, "sqlite3_close_v2") ||
          !load(api.exec, "sqlite3_exec") || !load(api.free_fn, "sqlite3_free") ||
          !load(api.errmsg, "sqlite3_errmsg") || !load(api.prepare_v2, "sqlite3_prepare_v2") ||
          !load(api.step, "sqlite3_step") || !load(api.finalize, "sqlite3_finalize") ||
          !load(api.reset, "sqlite3_reset") || !load(api.bind_text, "sqlite3_bind_text") ||
          !load(api.bind_int64, "sqlite3_bind_int64") || !load(api.bind_int, "sqlite3_bind_int") ||
          !load(api.column_text, "sqlite3_column_text") || !load(api.column_int64, "sqlite3_column_int64") ||
          !load(api.column_int, "sqlite3_column_int") || !load(api.changes, "sqlite3_changes")) {
        init_err = "Missing required SQLite3 symbols in libsqlite3.so.0";
        return Result<SqliteApi*>::fail(ErrorCode::DatabaseError, init_err);
      }
    }
    if (!init_err.empty()) return Result<SqliteApi*>::fail(ErrorCode::DatabaseError, init_err);
    return Result<SqliteApi*>::ok(&api);
  }
};
#endif

// RAII Statement wrapper
class SqliteStmt {
 public:
  SqliteStmt() = default;
  SqliteStmt(sqlite3_stmt* stmt
#ifndef PW_USE_SYSTEM_SQLITE
             , SqliteApi* api
#endif
             )
      : stmt_(stmt)
#ifndef PW_USE_SYSTEM_SQLITE
        , api_(api)
#endif
  {
  }

  ~SqliteStmt() { close(); }
  SqliteStmt(const SqliteStmt&) = delete;
  SqliteStmt& operator=(const SqliteStmt&) = delete;
  SqliteStmt(SqliteStmt&& other) noexcept : stmt_(other.stmt_)
#ifndef PW_USE_SYSTEM_SQLITE
                                            , api_(other.api_)
#endif
  {
    other.stmt_ = nullptr;
  }
  SqliteStmt& operator=(SqliteStmt&& other) noexcept {
    if (this != &other) {
      close();
      stmt_ = other.stmt_;
#ifndef PW_USE_SYSTEM_SQLITE
      api_ = other.api_;
#endif
      other.stmt_ = nullptr;
    }
    return *this;
  }

  void close() noexcept {
    if (stmt_) {
#ifdef PW_USE_SYSTEM_SQLITE
      sqlite3_finalize(stmt_);
#else
      if (api_) api_->finalize(stmt_);
#endif
      stmt_ = nullptr;
    }
  }

  [[nodiscard]] sqlite3_stmt* get() const noexcept { return stmt_; }

  void bind_text(int idx, std::string_view val) const {
#ifdef PW_USE_SYSTEM_SQLITE
    sqlite3_bind_text(stmt_, idx, val.data(), static_cast<int>(val.size()), SQLITE_TRANSIENT);
#else
    api_->bind_text(stmt_, idx, val.data(), static_cast<int>(val.size()), PW_SQLITE_TRANSIENT);
#endif
  }

  void bind_int64(int idx, int64_t val) const {
#ifdef PW_USE_SYSTEM_SQLITE
    sqlite3_bind_int64(stmt_, idx, val);
#else
    api_->bind_int64(stmt_, idx, val);
#endif
  }

  void bind_int(int idx, int val) const {
#ifdef PW_USE_SYSTEM_SQLITE
    sqlite3_bind_int(stmt_, idx, val);
#else
    api_->bind_int(stmt_, idx, val);
#endif
  }

  [[nodiscard]] int step() const {
#ifdef PW_USE_SYSTEM_SQLITE
    return sqlite3_step(stmt_);
#else
    return api_->step(stmt_);
#endif
  }

  void reset() const {
#ifdef PW_USE_SYSTEM_SQLITE
    sqlite3_reset(stmt_);
#else
    api_->reset(stmt_);
#endif
  }

  [[nodiscard]] std::string col_text(int idx) const {
#ifdef PW_USE_SYSTEM_SQLITE
    const unsigned char* p = sqlite3_column_text(stmt_, idx);
#else
    const unsigned char* p = api_->column_text(stmt_, idx);
#endif
    return p ? reinterpret_cast<const char*>(p) : "";
  }

  [[nodiscard]] int64_t col_int64(int idx) const {
#ifdef PW_USE_SYSTEM_SQLITE
    return sqlite3_column_int64(stmt_, idx);
#else
    return api_->column_int64(stmt_, idx);
#endif
  }

  [[nodiscard]] int col_int(int idx) const {
#ifdef PW_USE_SYSTEM_SQLITE
    return sqlite3_column_int(stmt_, idx);
#else
    return api_->column_int(stmt_, idx);
#endif
  }

 private:
  sqlite3_stmt* stmt_{nullptr};
#ifndef PW_USE_SYSTEM_SQLITE
  SqliteApi* api_{nullptr};
#endif
};

// RAII Database handle
class SqliteDb {
 public:
  SqliteDb() = default;
  ~SqliteDb() { close(); }
  SqliteDb(const SqliteDb&) = delete;
  SqliteDb& operator=(const SqliteDb&) = delete;
  SqliteDb(SqliteDb&& other) noexcept : db_(other.db_)
#ifndef PW_USE_SYSTEM_SQLITE
                                        , api_(other.api_)
#endif
  {
    other.db_ = nullptr;
  }

  static Result<SqliteDb> open(const std::string& path) {
    std::filesystem::path p(path);
    if (p.has_parent_path()) {
      std::error_code ec;
      std::filesystem::create_directories(p.parent_path(), ec);
    }
    SqliteDb out;
#ifdef PW_USE_SYSTEM_SQLITE
    int rc = sqlite3_open_v2(path.c_str(), &out.db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    if (rc != SQLITE_OK) {
      std::string msg = out.db_ ? sqlite3_errmsg(out.db_) : "sqlite3_open_v2 failed";
      out.close();
      return Result<SqliteDb>::fail(ErrorCode::DatabaseError, msg);
    }
#else
    auto api_res = SqliteApi::instance();
    if (!api_res) return Result<SqliteDb>::fail(ErrorCode::DatabaseError, api_res.error().message);
    out.api_ = api_res.value();
    int rc = out.api_->open_v2(path.c_str(), &out.db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    if (rc != SQLITE_OK) {
      std::string msg = out.db_ ? out.api_->errmsg(out.db_) : "sqlite3_open_v2 failed";
      out.close();
      return Result<SqliteDb>::fail(ErrorCode::DatabaseError, msg);
    }
#endif
    return Result<SqliteDb>::ok(std::move(out));
  }

  void close() noexcept {
    if (db_) {
#ifdef PW_USE_SYSTEM_SQLITE
      sqlite3_close_v2(db_);
#else
      if (api_) api_->close_v2(db_);
#endif
      db_ = nullptr;
    }
  }

  [[nodiscard]] Result<void> exec(const std::string& sql) const {
    char* errmsg = nullptr;
#ifdef PW_USE_SYSTEM_SQLITE
    int rc = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &errmsg);
    if (rc != SQLITE_OK) {
      std::string msg = errmsg ? errmsg : sqlite3_errmsg(db_);
      if (errmsg) sqlite3_free(errmsg);
      return Result<void>::fail(ErrorCode::DatabaseError, msg);
    }
#else
    int rc = api_->exec(db_, sql.c_str(), nullptr, nullptr, &errmsg);
    if (rc != SQLITE_OK) {
      std::string msg = errmsg ? errmsg : api_->errmsg(db_);
      if (errmsg) api_->free_fn(errmsg);
      return Result<void>::fail(ErrorCode::DatabaseError, msg);
    }
#endif
    return Result<void>::ok();
  }

  [[nodiscard]] Result<SqliteStmt> prepare(const std::string& sql) const {
    sqlite3_stmt* stmt = nullptr;
#ifdef PW_USE_SYSTEM_SQLITE
    int rc = sqlite3_prepare_v2(db_, sql.c_str(), static_cast<int>(sql.size()), &stmt, nullptr);
    if (rc != SQLITE_OK) {
      return Result<SqliteStmt>::fail(ErrorCode::DatabaseError, sqlite3_errmsg(db_));
    }
    return Result<SqliteStmt>::ok(SqliteStmt(stmt));
#else
    int rc = api_->prepare_v2(db_, sql.c_str(), static_cast<int>(sql.size()), &stmt, nullptr);
    if (rc != SQLITE_OK) {
      return Result<SqliteStmt>::fail(ErrorCode::DatabaseError, api_->errmsg(db_));
    }
    return Result<SqliteStmt>::ok(SqliteStmt(stmt, api_));
#endif
  }

  [[nodiscard]] int changes() const noexcept {
#ifdef PW_USE_SYSTEM_SQLITE
    return sqlite3_changes(db_);
#else
    return api_ ? api_->changes(db_) : 0;
#endif
  }

 private:
  sqlite3* db_{nullptr};
#ifndef PW_USE_SYSTEM_SQLITE
  SqliteApi* api_{nullptr};
#endif
};

// RAII Transaction guard (ROLLBACK on scope exit if not committed)
class SqliteTx {
 public:
  explicit SqliteTx(const SqliteDb& db) : db_(db) {}
  ~SqliteTx() {
    if (active_ && !committed_) {
      (void)db_.exec("ROLLBACK;");
    }
  }
  SqliteTx(const SqliteTx&) = delete;
  SqliteTx& operator=(const SqliteTx&) = delete;

  [[nodiscard]] Result<void> begin_immediate() {
    auto res = db_.exec("BEGIN IMMEDIATE;");
    if (res) active_ = true;
    return res;
  }

  [[nodiscard]] Result<void> commit() {
    auto res = db_.exec("COMMIT;");
    if (res) committed_ = true;
    return res;
  }

 private:
  const SqliteDb& db_;
  bool active_{false};
  bool committed_{false};
};

struct SourceCheckpoint {
  std::string last_commit_sha;
  std::string last_issue_updated_at;
};

struct StoredRunSummary {
  std::string run_id;
  std::string project_id;
  std::string started_at;
  std::string git_head_sha;
  int total_events{0};
  int inserted_events{0};
  int incremental{0};
};

class EventStore {
 public:
  static Result<EventStore> create(const std::string& db_path) {
    auto db_res = SqliteDb::open(db_path);
    if (!db_res) return Result<EventStore>::fail(ErrorCode::DatabaseError, db_res.error().message);
    EventStore store(std::move(db_res.value()));
    auto init_res = store.init_schema();
    if (!init_res) return Result<EventStore>::fail(ErrorCode::DatabaseError, init_res.error().message);
    return Result<EventStore>::ok(std::move(store));
  }

  [[nodiscard]] Result<SourceCheckpoint> get_checkpoint(std::string_view project_id) const {
    auto stmt_res = db_.prepare(
        "SELECT last_commit_sha, last_issue_updated_at FROM sources WHERE project_id = ?1;");
    if (!stmt_res) return Result<SourceCheckpoint>::fail(ErrorCode::DatabaseError, stmt_res.error().message);
    stmt_res.value().bind_text(1, project_id);
    SourceCheckpoint cp;
    if (stmt_res.value().step() == SQLITE_ROW) {
      cp.last_commit_sha = stmt_res.value().col_text(0);
      cp.last_issue_updated_at = stmt_res.value().col_text(1);
    }
    return Result<SourceCheckpoint>::ok(std::move(cp));
  }

  [[nodiscard]] Result<int> insert_events_incremental(const std::string& run_id,
                                                      const std::string& project_id,
                                                      const std::vector<Event>& events,
                                                      const SourceCheckpoint& new_cp,
                                                      const RunManifest& manifest) const {
    SqliteTx tx(db_);
    auto beg = tx.begin_immediate();
    if (!beg) return Result<int>::fail(ErrorCode::DatabaseError, beg.error().message);

    auto stmt_res = db_.prepare(
        "INSERT OR IGNORE INTO events "
        "(project_id, run_id, case_id, activity, role, actor, module_name, source, ts_epoch, ts_iso, payload_json, dedup_hash) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12);");
    if (!stmt_res) return Result<int>::fail(ErrorCode::DatabaseError, stmt_res.error().message);

    int inserted = 0;
    auto& st = stmt_res.value();
    for (const auto& ev : events) {
      st.reset();
      st.bind_text(1, project_id);
      st.bind_text(2, run_id);
      st.bind_text(3, ev.case_id);
      st.bind_text(4, ev.activity);
      st.bind_text(5, ev.role);
      st.bind_text(6, ev.actor);
      st.bind_text(7, ev.module_name);
      st.bind_text(8, ev.source);
      auto epoch_sec = std::chrono::duration_cast<std::chrono::seconds>(ev.ts.time_since_epoch()).count();
      st.bind_int64(9, epoch_sec);
      st.bind_text(10, ev.ts_iso);
      st.bind_text(11, ev.payload_json);
      st.bind_int64(12, static_cast<int64_t>(ev.dedup_hash));
      int rc = st.step();
      if (rc != SQLITE_DONE) {
        return Result<int>::fail(ErrorCode::DatabaseError, "Failed to insert event into SQLite");
      }
      inserted += db_.changes();
    }

    auto cp_stmt = db_.prepare(
        "INSERT INTO sources (project_id, last_commit_sha, last_issue_updated_at, updated_at) "
        "VALUES (?1, ?2, ?3, ?4) "
        "ON CONFLICT(project_id) DO UPDATE SET "
        "last_commit_sha = excluded.last_commit_sha, "
        "last_issue_updated_at = excluded.last_issue_updated_at, "
        "updated_at = excluded.updated_at;");
    if (!cp_stmt) return Result<int>::fail(ErrorCode::DatabaseError, cp_stmt.error().message);
    cp_stmt.value().bind_text(1, project_id);
    cp_stmt.value().bind_text(2, new_cp.last_commit_sha);
    cp_stmt.value().bind_text(3, new_cp.last_issue_updated_at);
    cp_stmt.value().bind_text(4, manifest.timestamp_utc);
    if (cp_stmt.value().step() != SQLITE_DONE) {
      return Result<int>::fail(ErrorCode::DatabaseError, "Failed to update source checkpoint");
    }

    auto run_stmt = db_.prepare(
        "INSERT INTO runs (run_id, project_id, started_at, git_head_sha, issues_sha256, dsl_sha256, total_events, inserted_events, incremental) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9);");
    if (!run_stmt) return Result<int>::fail(ErrorCode::DatabaseError, run_stmt.error().message);
    run_stmt.value().bind_text(1, run_id);
    run_stmt.value().bind_text(2, project_id);
    run_stmt.value().bind_text(3, manifest.timestamp_utc);
    run_stmt.value().bind_text(4, manifest.git_head_sha);
    run_stmt.value().bind_text(5, manifest.issues_sha256);
    run_stmt.value().bind_text(6, manifest.dsl_sha256);
    run_stmt.value().bind_int(7, static_cast<int>(events.size()));
    run_stmt.value().bind_int(8, inserted);
    run_stmt.value().bind_int(9, manifest.incremental ? 1 : 0);
    if (run_stmt.value().step() != SQLITE_DONE) {
      return Result<int>::fail(ErrorCode::DatabaseError, "Failed to insert run record");
    }

    auto com = tx.commit();
    if (!com) return Result<int>::fail(ErrorCode::DatabaseError, com.error().message);
    return Result<int>::ok(inserted);
  }

  [[nodiscard]] Result<EventLog> load_events(const std::string& project_id) const {
    auto stmt_res = db_.prepare(
        "SELECT case_id, activity, role, actor, module_name, source, ts_epoch, ts_iso, payload_json, dedup_hash "
        "FROM events WHERE project_id = ?1 ORDER BY ts_epoch ASC, id ASC;");
    if (!stmt_res) return Result<EventLog>::fail(ErrorCode::DatabaseError, stmt_res.error().message);
    stmt_res.value().bind_text(1, project_id);

    EventLog log;
    log.project_id = project_id;
    while (stmt_res.value().step() == SQLITE_ROW) {
      Event ev;
      ev.case_id = stmt_res.value().col_text(0);
      ev.activity = stmt_res.value().col_text(1);
      ev.role = stmt_res.value().col_text(2);
      ev.actor = stmt_res.value().col_text(3);
      ev.module_name = stmt_res.value().col_text(4);
      ev.source = stmt_res.value().col_text(5);
      int64_t epoch = stmt_res.value().col_int64(6);
      ev.ts = TimePoint(std::chrono::seconds(epoch));
      ev.ts_iso = stmt_res.value().col_text(7);
      ev.payload_json = stmt_res.value().col_text(8);
      ev.dedup_hash = static_cast<uint64_t>(stmt_res.value().col_int64(9));
      log.events.push_back(std::move(ev));
    }
    return Result<EventLog>::ok(std::move(log));
  }

  [[nodiscard]] Result<std::vector<StoredRunSummary>> list_runs(const std::string& project_id = "") const {
    std::string sql = project_id.empty()
                          ? "SELECT run_id, project_id, started_at, git_head_sha, total_events, inserted_events, incremental FROM runs ORDER BY id DESC LIMIT 50;"
                          : "SELECT run_id, project_id, started_at, git_head_sha, total_events, inserted_events, incremental FROM runs WHERE project_id = ?1 ORDER BY id DESC LIMIT 50;";
    auto stmt_res = db_.prepare(sql);
    if (!stmt_res) return Result<std::vector<StoredRunSummary>>::fail(ErrorCode::DatabaseError, stmt_res.error().message);
    if (!project_id.empty()) stmt_res.value().bind_text(1, project_id);

    std::vector<StoredRunSummary> out;
    while (stmt_res.value().step() == SQLITE_ROW) {
      StoredRunSummary r;
      r.run_id = stmt_res.value().col_text(0);
      r.project_id = stmt_res.value().col_text(1);
      r.started_at = stmt_res.value().col_text(2);
      r.git_head_sha = stmt_res.value().col_text(3);
      r.total_events = stmt_res.value().col_int(4);
      r.inserted_events = stmt_res.value().col_int(5);
      r.incremental = stmt_res.value().col_int(6);
      out.push_back(std::move(r));
    }
    return Result<std::vector<StoredRunSummary>>::ok(std::move(out));
  }

 private:
  explicit EventStore(SqliteDb db) : db_(std::move(db)) {}

  [[nodiscard]] Result<void> init_schema() const {
    const std::string ddl =
        "PRAGMA journal_mode=WAL;"
        "PRAGMA synchronous=NORMAL;"
        "CREATE TABLE IF NOT EXISTS runs ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  run_id TEXT NOT NULL UNIQUE,"
        "  project_id TEXT NOT NULL,"
        "  started_at TEXT NOT NULL,"
        "  git_head_sha TEXT NOT NULL,"
        "  issues_sha256 TEXT NOT NULL,"
        "  dsl_sha256 TEXT NOT NULL,"
        "  total_events INTEGER NOT NULL,"
        "  inserted_events INTEGER NOT NULL,"
        "  incremental INTEGER NOT NULL"
        ");"
        "CREATE TABLE IF NOT EXISTS sources ("
        "  project_id TEXT PRIMARY KEY,"
        "  last_commit_sha TEXT NOT NULL DEFAULT '',"
        "  last_issue_updated_at TEXT NOT NULL DEFAULT '',"
        "  updated_at TEXT NOT NULL"
        ");"
        "CREATE TABLE IF NOT EXISTS events ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  project_id TEXT NOT NULL,"
        "  run_id TEXT NOT NULL,"
        "  case_id TEXT NOT NULL,"
        "  activity TEXT NOT NULL,"
        "  role TEXT NOT NULL,"
        "  actor TEXT NOT NULL,"
        "  module_name TEXT NOT NULL,"
        "  source TEXT NOT NULL,"
        "  ts_epoch INTEGER NOT NULL,"
        "  ts_iso TEXT NOT NULL,"
        "  payload_json TEXT NOT NULL,"
        "  dedup_hash INTEGER NOT NULL"
        ");"
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_events_dedup ON events(project_id, dedup_hash);"
        "CREATE INDEX IF NOT EXISTS idx_events_case ON events(project_id, case_id, ts_epoch);";
    return db_.exec(ddl);
  }

  SqliteDb db_;
};

}  // namespace pw
