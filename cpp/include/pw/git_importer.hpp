#pragma once

#include <array>
#include <cstdio>
#include <regex>
#include <sstream>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include "pw/json.hpp"
#include "pw/result.hpp"
#include "pw/sha256.hpp"
#include "pw/time_utils.hpp"
#include "pw/types.hpp"

namespace pw {

// RAII wrapper around FILE* opened via popen/_popen
class PipeHandle {
 public:
  explicit PipeHandle(const std::string& cmd) {
#ifdef _WIN32
    pipe_ = _popen(cmd.c_str(), "r");
#else
    pipe_ = popen(cmd.c_str(), "r");
#endif
  }
  ~PipeHandle() { close(); }
  PipeHandle(const PipeHandle&) = delete;
  PipeHandle& operator=(const PipeHandle&) = delete;

  [[nodiscard]] bool is_open() const noexcept { return pipe_ != nullptr; }
  [[nodiscard]] FILE* get() const noexcept { return pipe_; }

  int close() noexcept {
    if (!pipe_) return 0;
#ifdef _WIN32
    int rc = _pclose(pipe_);
#else
    int rc = pclose(pipe_);
#endif
    pipe_ = nullptr;
    return rc;
  }

 private:
  FILE* pipe_{nullptr};
};

struct GitImportOutput {
  std::string head_sha;
  int commit_count{0};
  std::vector<Event> events;
};

class GitImporter {
 public:
  [[nodiscard]] static Result<std::string> run_git(const std::string& repo_path,
                                                   std::string_view args,
                                                   std::stop_token st = {}) {
    std::string cmd = "git -C \"" + repo_path + "\" " + std::string(args) + " 2>&1";
    PipeHandle pipe(cmd);
    if (!pipe.is_open()) {
      return Result<std::string>::fail(ErrorCode::GitError, "Failed to spawn git process for: " + repo_path);
    }
    std::string out;
    std::array<char, 4096> buf{};
    while (std::fgets(buf.data(), static_cast<int>(buf.size()), pipe.get()) != nullptr) {
      if (st.stop_requested()) {
        return Result<std::string>::fail(ErrorCode::Cancelled, "Git import cancelled by stop_token");
      }
      out.append(buf.data());
    }
    int rc = pipe.close();
    if (rc != 0) {
      return Result<std::string>::fail(ErrorCode::GitError, "git exited with non-zero code: " + out);
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return Result<std::string>::ok(std::move(out));
  }

  [[nodiscard]] static Result<GitImportOutput> import_repo(const std::string& repo_path,
                                                           const RoleConfig& roles,
                                                           const ModuleConfig& modules,
                                                           std::string_view since_sha = "",
                                                           std::stop_token st = {}) {
    auto head_res = run_git(repo_path, "rev-parse HEAD", st);
    if (!head_res) return Result<GitImportOutput>::fail(head_res.error().code, head_res.error().message);

    GitImportOutput result;
    result.head_sha = head_res.value();

    // Incremental short-circuit if HEAD matches last processed SHA
    if (!since_sha.empty() && since_sha == result.head_sha) {
      return Result<GitImportOutput>::ok(std::move(result));
    }

    std::string range_arg = since_sha.empty() ? "--all" : (std::string(since_sha) + "..HEAD");
    std::string cmd = "log " + range_arg + " --numstat --format='__COMMIT__|%H|%an|%aI|%s|%D'";
    auto log_res = run_git(repo_path, cmd, st);
    if (!log_res) {
      // Fallback to --all if since_sha is unreachable after force-push
      log_res = run_git(repo_path, "log --all --numstat --format='__COMMIT__|%H|%an|%aI|%s|%D'", st);
      if (!log_res) return Result<GitImportOutput>::fail(log_res.error().code, log_res.error().message);
    }

    std::istringstream iss(log_res.value());
    std::string line;
    std::string cur_sha, cur_author, cur_iso, cur_subject, cur_refs;
    std::vector<std::string> cur_files;
    int cur_add = 0, cur_del = 0;

    auto flush_commit = [&]() {
      if (cur_sha.empty()) return;
      ++result.commit_count;

      std::string case_id = extract_case_id(cur_subject);
      std::string mod_name = modules.default_module;
      for (const auto& f : cur_files) {
        auto resolved = modules.resolve(f);
        if (resolved != modules.default_module) {
          mod_name = resolved;
          break;
        }
      }

      std::string activity = "CommitPushed";
      if (cur_subject.rfind("fix", 0) == 0 || cur_subject.find("rework") != std::string::npos) {
        activity = "FixApplied";
      } else if (cur_subject.rfind("merge", 0) == 0) {
        activity = "ReviewApproved";
      }

      std::string role = "Developer";
      if (auto it = roles.actor_to_role.find(cur_author); it != roles.actor_to_role.end()) {
        role = it->second;
      }

      auto tp_res = time_utils::parse_iso8601(cur_iso);
      TimePoint tp = tp_res ? tp_res.value() : std::chrono::system_clock::now();

      json::Object payload;
      payload["sha"] = cur_sha;
      payload["subject"] = cur_subject;
      payload["refs"] = cur_refs;
      payload["insertions"] = cur_add;
      payload["deletions"] = cur_del;
      json::Array files_arr;
      for (const auto& f : cur_files) files_arr.emplace_back(f);
      payload["files"] = std::move(files_arr);

      Event ev;
      ev.case_id = case_id;
      ev.activity = activity;
      ev.role = role;
      ev.actor = cur_author;
      ev.module_name = mod_name;
      ev.source = "git";
      ev.ts = tp;
      ev.ts_iso = time_utils::to_iso8601_utc(tp);
      ev.payload_json = json::Value(std::move(payload)).dump();
      ev.dedup_hash = Sha256::fnv1a_64("git|" + cur_sha + "|" + ev.case_id + "|" + ev.activity);
      result.events.push_back(std::move(ev));

      cur_sha.clear();
      cur_files.clear();
      cur_add = 0;
      cur_del = 0;
    };

    while (std::getline(iss, line)) {
      if (st.stop_requested()) {
        return Result<GitImportOutput>::fail(ErrorCode::Cancelled, "Git log parsing cancelled");
      }
      if (line.rfind("__COMMIT__|", 0) == 0) {
        flush_commit();
        auto parts = split_pipe(line);
        if (parts.size() >= 5) {
          cur_sha = parts[1];
          cur_author = parts[2];
          cur_iso = parts[3];
          cur_subject = parts[4];
          cur_refs = parts.size() >= 6 ? parts[5] : "";
        }
      } else if (!line.empty() && !cur_sha.empty()) {
        std::istringstream ns(line);
        std::string a_s, d_s, fname;
        if (ns >> a_s >> d_s) {
          std::getline(ns, fname);
          while (!fname.empty() && (fname.front() == '\t' || fname.front() == ' ')) fname.erase(fname.begin());
          if (!fname.empty()) cur_files.push_back(fname);
          try {
            if (a_s != "-") cur_add += std::stoi(a_s);
            if (d_s != "-") cur_del += std::stoi(d_s);
          } catch (...) {
          }
        }
      }
    }
    flush_commit();

    return Result<GitImportOutput>::ok(std::move(result));
  }

 private:
  [[nodiscard]] static std::vector<std::string> split_pipe(const std::string& s) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
      size_t pos = s.find('|', start);
      if (pos == std::string::npos) {
        out.push_back(s.substr(start));
        break;
      }
      out.push_back(s.substr(start, pos - start));
      start = pos + 1;
    }
    return out;
  }

  [[nodiscard]] static std::string extract_case_id(const std::string& msg) {
    static const std::regex re(R"(([A-Z]{2,6}-\d+))");
    std::smatch m;
    if (std::regex_search(msg, m, re)) {
      return m[1].str();
    }
    return "UNLINKED";
  }
};

}  // namespace pw
