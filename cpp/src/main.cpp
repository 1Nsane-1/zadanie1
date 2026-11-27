#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "pw/dsl_parser.hpp"
#include "pw/engine.hpp"
#include "pw/json.hpp"
#include "pw/logger.hpp"

namespace {

std::string default_db_path() {
#ifdef _WIN32
  const char* appdata = std::getenv("APPDATA");
  std::string base = appdata ? appdata : ".";
  return (std::filesystem::path(base) / "ProcessWeaver" / "processweaver.db").string();
#else
  const char* home = std::getenv("HOME");
  std::string base = home ? home : "/tmp";
  return (std::filesystem::path(base) / ".local" / "share" / "ProcessWeaver" / "processweaver.db").string();
#endif
}

std::string get_arg(int argc, char** argv, const std::string& flag, const std::string& def = "") {
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == flag) return argv[i + 1];
  }
  return def;
}

bool has_flag(int argc, char** argv, const std::string& flag) {
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == flag) return true;
  }
  return false;
}

}  // namespace

int main(int argc, char** argv) {
  pw::Logger::instance().set_quiet(true);

  if (has_flag(argc, argv, "--parse-dsl")) {
    std::string dsl_file = get_arg(argc, argv, "--dsl", "data/configs/process_tobe.pw");
    auto res = pw::DslParser::parse_file(dsl_file);
    pw::json::Object out;
    if (!res) {
      out["ok"] = false;
      out["error"] = res.error().message;
      out["line"] = res.error().line;
      out["column"] = res.error().column;
      std::cout << pw::json::Value(std::move(out)).dump(2) << '\n';
      return 1;
    }
    out["ok"] = true;
    out["name"] = res.value().name;
    out["version"] = res.value().version;
    out["rules_count"] = static_cast<int>(res.value().rules.size());
    pw::json::Array acts;
    for (const auto& a : res.value().all_activities) acts.emplace_back(a);
    out["activities"] = std::move(acts);
    std::cout << pw::json::Value(std::move(out)).dump(2) << '\n';
    return 0;
  }

  if (has_flag(argc, argv, "--list-runs")) {
    std::string db = get_arg(argc, argv, "--db", default_db_path());
    std::string project = get_arg(argc, argv, "--project", "");
    auto store = pw::EventStore::create(db);
    if (!store) {
      std::cerr << "{\"error\":\"" << store.error().message << "\"}\n";
      return 1;
    }
    auto runs = store.value().list_runs(project);
    if (!runs) {
      std::cerr << "{\"error\":\"" << runs.error().message << "\"}\n";
      return 1;
    }
    pw::json::Array arr;
    for (const auto& r : runs.value()) {
      pw::json::Object ro;
      ro["run_id"] = r.run_id;
      ro["project_id"] = r.project_id;
      ro["started_at"] = r.started_at;
      ro["git_head_sha"] = r.git_head_sha;
      ro["total_events"] = r.total_events;
      ro["inserted_events"] = r.inserted_events;
      ro["incremental"] = (r.incremental != 0);
      arr.emplace_back(std::move(ro));
    }
    std::cout << pw::json::Value(std::move(arr)).dump(2) << '\n';
    return 0;
  }

  if (has_flag(argc, argv, "--benchmark")) {
    std::string project = get_arg(argc, argv, "--project", "stable_core");
    pw::ProjectInputs in{
        project,
        get_arg(argc, argv, "--repo", "data/repos/" + project),
        get_arg(argc, argv, "--issues", "data/issues/" + project + "_issues.json"),
        get_arg(argc, argv, "--csv", "data/issues/" + project + "_issues.csv"),
        get_arg(argc, argv, "--roles", "data/configs/roles.json"),
        get_arg(argc, argv, "--modules", "data/configs/modules.json"),
        get_arg(argc, argv, "--dsl", "data/configs/process_tobe.pw"),
        default_db_path(),
    };
    auto bres = pw::ProcessWeaverEngine::benchmark_incremental(in, 3);
    if (!bres) {
      std::cerr << "{\"error\":\"" << bres.error().message << "\"}\n";
      return 1;
    }
    pw::json::Object bo;
    bo["project_id"] = project;
    bo["runs"] = bres.value().runs;
    bo["full_import_median_ms"] = bres.value().full_import_median_ms;
    bo["incremental_import_median_ms"] = bres.value().incremental_import_median_ms;
    bo["speedup_factor"] = bres.value().speedup_factor;
    bo["full_events_inserted"] = bres.value().full_events_inserted;
    bo["incremental_events_inserted"] = bres.value().incremental_events_inserted;
    std::cout << pw::json::Value(std::move(bo)).dump(2) << '\n';
    return 0;
  }

  // Default: --analyze
  std::string project = get_arg(argc, argv, "--project", "stable_core");
  pw::ProjectInputs in{
      project,
      get_arg(argc, argv, "--repo", "data/repos/" + project),
      get_arg(argc, argv, "--issues", "data/issues/" + project + "_issues.json"),
      get_arg(argc, argv, "--csv", "data/issues/" + project + "_issues.csv"),
      get_arg(argc, argv, "--roles", "data/configs/roles.json"),
      get_arg(argc, argv, "--modules", "data/configs/modules.json"),
      get_arg(argc, argv, "--dsl", "data/configs/process_tobe.pw"),
      get_arg(argc, argv, "--db", default_db_path()),
  };

  pw::ProgressQueue pq;
  auto [worker, fut] = pw::ProcessWeaverEngine::analyze_async(in, &pq);
  auto res = fut.get();
  if (!res) {
    pw::json::Object err;
    err["error"] = res.error().formatted();
    std::cerr << pw::json::Value(std::move(err)).dump(2) << '\n';
    return 1;
  }

  std::string html_out = get_arg(argc, argv, "--export-html", "");
  if (!html_out.empty()) {
    std::ofstream ofs(html_out);
    ofs << pw::ProcessWeaverEngine::export_html_report(res.value());
  }

  std::string manifest_out = get_arg(argc, argv, "--manifest-out", "");
  if (!manifest_out.empty()) {
    std::ofstream ofs(manifest_out);
    ofs << pw::ProcessWeaverEngine::manifest_to_json(res.value().manifest).dump(2) << '\n';
  }

  std::cout << pw::ProcessWeaverEngine::to_json(res.value()).dump(2) << '\n';
  return 0;
}
