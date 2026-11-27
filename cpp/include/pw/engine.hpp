#pragma once

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <mutex>
#include <sstream>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include "pw/conformance.hpp"
#include "pw/dsl_parser.hpp"
#include "pw/git_importer.hpp"
#include "pw/issue_importer.hpp"
#include "pw/json.hpp"
#include "pw/logger.hpp"
#include "pw/process_miner.hpp"
#include "pw/result.hpp"
#include "pw/sha256.hpp"
#include "pw/simulator.hpp"
#include "pw/sqlite_store.hpp"
#include "pw/time_utils.hpp"
#include "pw/types.hpp"

namespace pw {

struct ProjectInputs {
  std::string project_id;
  std::string repo_path;
  std::string issues_json_path;
  std::string issues_csv_path;
  std::string roles_path;
  std::string modules_path;
  std::string dsl_path;
  std::string db_path;
};

struct AnalysisOutput {
  RunManifest manifest;
  EventLog event_log;
  ProcessGraph as_is_graph;
  ToBeModel to_be_model;
  ProcessMetrics metrics;
  ConformanceReport conformance;
  std::vector<SimulationResult> simulations;
  std::vector<ImprovementAction> improvements;
};

class ProgressQueue {
 public:
  void push(std::string msg) {
    std::lock_guard<std::mutex> lock(mu_);
    messages_.push_back(std::move(msg));
  }

  [[nodiscard]] std::vector<std::string> drain() {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<std::string> out = std::move(messages_);
    messages_.clear();
    return out;
  }

 private:
  std::mutex mu_;
  std::vector<std::string> messages_;
};

class ProcessWeaverEngine {
 public:
  [[nodiscard]] static std::string compiler_info() {
#if defined(__clang__)
    return "Clang " + std::to_string(__clang_major__) + "." + std::to_string(__clang_minor__) + "." +
           std::to_string(__clang_patchlevel__);
#elif defined(__GNUC__)
    return "GCC " + std::to_string(__GNUC__) + "." + std::to_string(__GNUC_MINOR__) + "." +
           std::to_string(__GNUC_PATCHLEVEL__);
#elif defined(_MSC_VER)
    return "MSVC " + std::to_string(_MSC_VER);
#else
    return "Unknown C++20 Compiler";
#endif
  }

  [[nodiscard]] static Result<AnalysisOutput> analyze(const ProjectInputs& in,
                                                      ProgressQueue* pq = nullptr,
                                                      std::stop_token st = {}) {
    auto report_progress = [&](const std::string& msg) {
      Logger::instance().log(LogLevel::Info, "Engine", msg);
      if (pq) pq->push(msg);
    };

    if (st.stop_requested()) return Result<AnalysisOutput>::fail(ErrorCode::Cancelled, "Operation cancelled before start");

    report_progress("Loading configuration files and computing SHA-256 checksums");
    auto roles_res = IssueImporter::load_roles(in.roles_path);
    if (!roles_res) return Result<AnalysisOutput>::fail(roles_res.error().code, roles_res.error().message);
    auto mod_res = IssueImporter::load_modules(in.modules_path);
    if (!mod_res) return Result<AnalysisOutput>::fail(mod_res.error().code, mod_res.error().message);
    auto dsl_res = DslParser::parse_file(in.dsl_path);
    if (!dsl_res) return Result<AnalysisOutput>::fail(dsl_res.error().code, dsl_res.error().formatted(), dsl_res.error().line, dsl_res.error().column);

    auto store_res = EventStore::create(in.db_path);
    if (!store_res) return Result<AnalysisOutput>::fail(store_res.error().code, store_res.error().message);
    auto& store = store_res.value();

    auto cp_res = store.get_checkpoint(in.project_id);
    if (!cp_res) return Result<AnalysisOutput>::fail(cp_res.error().code, cp_res.error().message);
    const SourceCheckpoint old_cp = cp_res.value();
    const bool is_inc = !old_cp.last_commit_sha.empty() || !old_cp.last_issue_updated_at.empty();

    report_progress("Importing Git commit graph and diffs");
    auto git_res = GitImporter::import_repo(in.repo_path, roles_res.value(), mod_res.value(), old_cp.last_commit_sha, st);
    if (!git_res) return Result<AnalysisOutput>::fail(git_res.error().code, git_res.error().message);

    report_progress("Importing Issue transitions from JSON");
    auto iss_res = IssueImporter::import_json(in.issues_json_path, roles_res.value(), old_cp.last_issue_updated_at, st);
    if (!iss_res) return Result<AnalysisOutput>::fail(iss_res.error().code, iss_res.error().message);

    std::vector<Event> new_events;
    new_events.reserve(git_res.value().events.size() + iss_res.value().events.size());
    for (auto& e : git_res.value().events) new_events.push_back(std::move(e));
    for (auto& e : iss_res.value().events) new_events.push_back(std::move(e));

    // Also optionally ingest CSV if present and not empty
    if (!in.issues_csv_path.empty() && std::filesystem::exists(in.issues_csv_path)) {
      auto csv_res = IssueImporter::import_csv(in.issues_csv_path, roles_res.value(), old_cp.last_issue_updated_at, st);
      if (csv_res) {
        for (auto& e : csv_res.value().events) new_events.push_back(std::move(e));
      }
    }

    auto now_tp = std::chrono::system_clock::now();
    auto epoch_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now_tp.time_since_epoch()).count();

    AnalysisOutput out;
    out.to_be_model = std::move(dsl_res.value());
    out.manifest.run_id = in.project_id + "-" + std::to_string(epoch_ms);
    out.manifest.project_id = in.project_id;
    out.manifest.timestamp_utc = time_utils::to_iso8601_utc(now_tp);
    out.manifest.compiler_version = compiler_info();
    out.manifest.cxx_flags = "-std=c++20 -O2 -Wall -Wextra -Wpedantic";
    out.manifest.git_head_sha = git_res.value().head_sha;
    out.manifest.git_commit_count = git_res.value().commit_count;
    out.manifest.issues_sha256 = Sha256::hash_file(in.issues_json_path).value();
    out.manifest.roles_sha256 = Sha256::hash_file(in.roles_path).value();
    out.manifest.modules_sha256 = Sha256::hash_file(in.modules_path).value();
    out.manifest.dsl_sha256 = Sha256::hash_file(in.dsl_path).value();
    out.manifest.incremental = is_inc;

    SourceCheckpoint next_cp;
    next_cp.last_commit_sha = git_res.value().head_sha;
    next_cp.last_issue_updated_at = iss_res.value().max_updated_at.empty() ? old_cp.last_issue_updated_at : iss_res.value().max_updated_at;

    report_progress("Persisting EventLog to SQLite with deduplication");
    auto ins_res = store.insert_events_incremental(out.manifest.run_id, in.project_id, new_events, next_cp, out.manifest);
    if (!ins_res) return Result<AnalysisOutput>::fail(ins_res.error().code, ins_res.error().message);
    out.manifest.inserted_events = ins_res.value();

    auto log_res = store.load_events(in.project_id);
    if (!log_res) return Result<AnalysisOutput>::fail(log_res.error().code, log_res.error().message);
    out.event_log = std::move(log_res.value());
    out.manifest.total_events = static_cast<int>(out.event_log.events.size());

    if (st.stop_requested()) return Result<AnalysisOutput>::fail(ErrorCode::Cancelled, "Operation cancelled before mining");

    report_progress("Running Hybrid Heuristic Process Miner (As-Is)");
    out.as_is_graph = ProcessMiner::discover(out.event_log);

    report_progress("Running Conformance Checking (Token Replay + 9 Rules)");
    out.conformance = ConformanceChecker::evaluate(out.event_log, out.as_is_graph, out.to_be_model, mod_res.value());

    report_progress("Computing KPI and Author Metrics (RTI, RQS)");
    out.metrics = ProcessMiner::compute_metrics(out.event_log, mod_res.value(), out.conformance.violations);

    report_progress("Running Discrete-Event What-If Simulations");
    out.simulations = DiscreteSimulator::simulate_what_if(out.metrics, out.conformance, 20260117ULL, st);
    out.improvements = DiscreteSimulator::build_improvement_plan();

    return Result<AnalysisOutput>::ok(std::move(out));
  }

  // Asynchronous execution on std::jthread with std::stop_token support
  [[nodiscard]] static std::pair<std::jthread, std::future<Result<AnalysisOutput>>> analyze_async(
      ProjectInputs in, ProgressQueue* pq) {
    std::promise<Result<AnalysisOutput>> prom;
    auto fut = prom.get_future();
    std::jthread worker([in = std::move(in), pq, p = std::move(prom)](std::stop_token st) mutable {
      p.set_value(analyze(in, pq, st));
    });
    return {std::move(worker), std::move(fut)};
  }

  [[nodiscard]] static Result<BenchmarkResult> benchmark_incremental(const ProjectInputs& in, int runs = 3) {
    std::vector<double> full_ms;
    std::vector<double> inc_ms;
    int full_inserted = 0;
    int inc_inserted = 0;

    std::string temp_db = "/tmp/pw_bench_" + in.project_id + ".db";

    for (int i = 0; i < runs; ++i) {
      std::error_code ec;
      std::filesystem::remove(temp_db, ec);
      std::filesystem::remove(temp_db + "-wal", ec);
      std::filesystem::remove(temp_db + "-shm", ec);

      ProjectInputs copy = in;
      copy.db_path = temp_db;

      auto t0 = std::chrono::high_resolution_clock::now();
      auto r1 = analyze(copy);
      auto t1 = std::chrono::high_resolution_clock::now();
      if (!r1) return Result<BenchmarkResult>::fail(r1.error().code, r1.error().message);
      full_ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
      full_inserted = r1.value().manifest.inserted_events;

      auto t2 = std::chrono::high_resolution_clock::now();
      auto r2 = analyze(copy);
      auto t3 = std::chrono::high_resolution_clock::now();
      if (!r2) return Result<BenchmarkResult>::fail(r2.error().code, r2.error().message);
      inc_ms.push_back(std::chrono::duration<double, std::milli>(t3 - t2).count());
      inc_inserted = r2.value().manifest.inserted_events;
    }

    auto median = [](std::vector<double> v) {
      std::sort(v.begin(), v.end());
      return v[v.size() / 2];
    };

    BenchmarkResult b;
    b.runs = runs;
    b.full_import_median_ms = median(full_ms);
    b.incremental_import_median_ms = median(inc_ms);
    b.speedup_factor = b.incremental_import_median_ms > 0.001 ? b.full_import_median_ms / b.incremental_import_median_ms : 1.0;
    b.full_events_inserted = full_inserted;
    b.incremental_events_inserted = inc_inserted;
    return Result<BenchmarkResult>::ok(b);
  }

  [[nodiscard]] static json::Value manifest_to_json(const RunManifest& m) {
    json::Object o;
    o["run_id"] = m.run_id;
    o["project_id"] = m.project_id;
    o["timestamp_utc"] = m.timestamp_utc;
    o["compiler_version"] = m.compiler_version;
    o["cxx_flags"] = m.cxx_flags;
    o["git_head_sha"] = m.git_head_sha;
    o["git_commit_count"] = m.git_commit_count;
    o["issues_sha256"] = m.issues_sha256;
    o["roles_sha256"] = m.roles_sha256;
    o["modules_sha256"] = m.modules_sha256;
    o["dsl_sha256"] = m.dsl_sha256;
    o["total_events"] = m.total_events;
    o["inserted_events"] = m.inserted_events;
    o["incremental"] = m.incremental;
    return json::Value(std::move(o));
  }

  [[nodiscard]] static json::Value to_json(const AnalysisOutput& out) {
    json::Object root;
    root["manifest"] = manifest_to_json(out.manifest);

    // Metrics
    json::Object km;
    km["total_cases"] = out.metrics.total_cases;
    km["total_events"] = out.metrics.total_events;
    km["avg_lead_time_h"] = out.metrics.avg_lead_time_h;
    km["median_lead_time_h"] = out.metrics.median_lead_time_h;
    km["avg_cycle_time_h"] = out.metrics.avg_cycle_time_h;
    km["avg_review_wait_h"] = out.metrics.avg_review_wait_h;
    km["p90_review_wait_h"] = out.metrics.p90_review_wait_h;
    km["rework_rate_pct"] = out.metrics.rework_rate_pct;
    km["skipped_stage_rate_pct"] = out.metrics.skipped_stage_rate_pct;
    km["avg_wip"] = out.metrics.avg_wip;
    km["rework_turbulence_index"] = out.metrics.rework_turbulence_index;
    km["review_queue_skewness"] = out.metrics.review_queue_skewness;

    json::Array roles_arr;
    for (const auto& rw : out.metrics.role_workloads) {
      json::Object ro;
      ro["role"] = rw.role;
      ro["event_count"] = rw.event_count;
      ro["unique_actors"] = rw.unique_actors;
      ro["share_pct"] = rw.share_pct;
      roles_arr.emplace_back(std::move(ro));
    }
    km["role_workloads"] = std::move(roles_arr);

    json::Array mods_arr;
    for (const auto& mm : out.metrics.module_metrics) {
      json::Object mo;
      mo["module_name"] = mm.module_name;
      mo["domain"] = mm.domain;
      mo["critical"] = mm.critical;
      mo["case_count"] = mm.case_count;
      mo["event_count"] = mm.event_count;
      mo["avg_lead_time_h"] = mm.avg_lead_time_h;
      mo["rework_rate_pct"] = mm.rework_rate_pct;
      mo["violation_count"] = mm.violation_count;
      mods_arr.emplace_back(std::move(mo));
    }
    km["module_metrics"] = std::move(mods_arr);
    root["metrics"] = std::move(km);

    // Graph
    json::Object gr;
    gr["dot_source"] = out.as_is_graph.dot_source;
    json::Array nodes_arr;
    for (const auto& [id, nd] : out.as_is_graph.nodes) {
      json::Object no;
      no["id"] = nd.id;
      no["frequency"] = nd.frequency;
      no["avg_duration_hours"] = nd.avg_duration_hours;
      json::Array nr;
      for (const auto& r : nd.roles) nr.emplace_back(r);
      no["roles"] = std::move(nr);
      json::Array nm;
      for (const auto& m : nd.modules) nm.emplace_back(m);
      no["modules"] = std::move(nm);
      nodes_arr.emplace_back(std::move(no));
    }
    gr["nodes"] = std::move(nodes_arr);

    json::Array edges_arr;
    for (const auto& ed : out.as_is_graph.edges) {
      json::Object eo;
      eo["from"] = ed.from;
      eo["to"] = ed.to;
      eo["frequency"] = ed.frequency;
      eo["dependency_score"] = ed.dependency_score;
      eo["is_parallel"] = ed.is_parallel;
      eo["is_rework_loop"] = ed.is_rework_loop;
      eo["is_alternative"] = ed.is_alternative;
      eo["avg_transition_hours"] = ed.avg_transition_hours;
      edges_arr.emplace_back(std::move(eo));
    }
    gr["edges"] = std::move(edges_arr);

    json::Array par_arr;
    for (const auto& p : out.as_is_graph.parallel_pairs) {
      json::Array pair_a;
      pair_a.emplace_back(p.first);
      pair_a.emplace_back(p.second);
      par_arr.emplace_back(std::move(pair_a));
    }
    gr["parallel_pairs"] = std::move(par_arr);
    root["as_is_graph"] = std::move(gr);

    // To-Be model
    json::Object tb;
    tb["name"] = out.to_be_model.name;
    tb["version"] = out.to_be_model.version;
    json::Object sla;
    sla["default_review_wait_h"] = out.to_be_model.sla.default_review_wait_h;
    sla["critical_module_review_h"] = out.to_be_model.sla.critical_module_review_h;
    sla["max_lead_time_h"] = out.to_be_model.sla.max_lead_time_h;
    sla["max_assignment_idle_h"] = out.to_be_model.sla.max_assignment_idle_h;
    sla["max_rework_cycles"] = out.to_be_model.sla.max_rework_cycles;
    tb["sla"] = std::move(sla);

    json::Array tobe_rules;
    for (const auto& r : out.to_be_model.rules) {
      json::Object ro;
      ro["kind"] = r.kind == ToBeRule::Kind::Stage ? "stage"
                   : (r.kind == ToBeRule::Kind::Parallel ? "parallel"
                      : (r.kind == ToBeRule::Kind::Branch ? "branch" : "join"));
      json::Array s_arr, t_arr;
      for (const auto& s : r.sources) s_arr.emplace_back(s);
      for (const auto& t : r.targets) t_arr.emplace_back(t);
      ro["sources"] = std::move(s_arr);
      ro["targets"] = std::move(t_arr);
      ro["condition"] = r.condition_label;
      tobe_rules.emplace_back(std::move(ro));
    }
    tb["rules"] = std::move(tobe_rules);
    root["to_be_model"] = std::move(tb);

    // Conformance
    json::Object cf;
    cf["fitness_score"] = out.conformance.fitness_score;
    cf["compliant_cases"] = out.conformance.compliant_cases;
    cf["total_cases"] = out.conformance.total_cases;
    cf["missing_steps_count"] = out.conformance.missing_steps_count;
    cf["unexpected_steps_count"] = out.conformance.unexpected_steps_count;
    cf["out_of_order_count"] = out.conformance.out_of_order_count;
    cf["rework_loop_count"] = out.conformance.rework_loop_count;

    json::Array viols;
    for (const auto& v : out.conformance.violations) {
      json::Object vo;
      vo["rule_id"] = v.rule_id;
      vo["rule_name"] = v.rule_name;
      vo["category"] = v.category;
      vo["case_id"] = v.case_id;
      vo["module_name"] = v.module_name;
      vo["severity_label"] = v.severity_label;
      vo["severity_score"] = v.severity_score;
      vo["description"] = v.description;
      vo["trace_excerpt"] = v.trace_excerpt;
      viols.emplace_back(std::move(vo));
    }
    cf["violations"] = std::move(viols);
    root["conformance"] = std::move(cf);

    // Cases summary
    json::Array cases_arr;
    for (const auto& [cid, trace] : out.event_log.group_by_case()) {
      json::Object co;
      co["case_id"] = cid;
      co["module_name"] = trace.empty() ? "PlatformCore" : trace.front().module_name;
      co["event_count"] = static_cast<int>(trace.size());
      co["lead_time_h"] = trace.size() >= 2 ? time_utils::hours_between(trace.front().ts, trace.back().ts) : 0.0;
      json::Array evs;
      for (const auto& ev : trace) {
        json::Object eo;
        eo["activity"] = ev.activity;
        eo["role"] = ev.role;
        eo["actor"] = ev.actor;
        eo["ts_iso"] = ev.ts_iso;
        eo["source"] = ev.source;
        evs.emplace_back(std::move(eo));
      }
      co["events"] = std::move(evs);
      cases_arr.emplace_back(std::move(co));
    }
    root["cases"] = std::move(cases_arr);

    // Simulations
    json::Array sims;
    for (const auto& s : out.simulations) {
      json::Object so;
      so["scenario_id"] = s.scenario_id;
      so["title"] = s.title;
      so["seed"] = static_cast<double>(s.seed);
      so["baseline_lead_time_h"] = s.baseline_lead_time_h;
      so["simulated_lead_time_h"] = s.simulated_lead_time_h;
      so["baseline_review_wait_h"] = s.baseline_review_wait_h;
      so["simulated_review_wait_h"] = s.simulated_review_wait_h;
      so["baseline_queue_len"] = s.baseline_queue_len;
      so["simulated_queue_len"] = s.simulated_queue_len;
      so["baseline_risk_score"] = s.baseline_risk_score;
      so["simulated_risk_score"] = s.simulated_risk_score;
      so["summary"] = s.summary;
      sims.emplace_back(std::move(so));
    }
    root["simulations"] = std::move(sims);

    // Improvements
    json::Array imps;
    for (const auto& im : out.improvements) {
      json::Object io;
      io["id"] = im.id;
      io["title"] = im.title;
      io["target_area"] = im.target_area;
      io["expected_effect"] = im.expected_effect;
      io["implementation_cost"] = im.implementation_cost;
      io["adoption_risk"] = im.adoption_risk;
      io["priority_rank"] = im.priority_rank;
      imps.emplace_back(std::move(io));
    }
    root["improvements"] = std::move(imps);

    return json::Value(std::move(root));
  }

  [[nodiscard]] static std::string export_html_report(const AnalysisOutput& out) {
    std::ostringstream h;
    h << "<!doctype html><html lang=\"ru\"><head><meta charset=\"utf-8\">"
      << "<title>ProcessWeaver Отчёт — " << out.manifest.project_id << "</title>"
      << "<style>body{font-family:system-ui,sans-serif;max-width:1100px;margin:32px auto;padding:0 20px;color:#0f172a;line-height:1.5}"
      << "h1,h2{color:#0f172a;border-bottom:1px solid #e2e8f0;padding-bottom:6px}"
      << "table{width:100%;border-collapse:collapse;margin:16px 0;font-size:14px}"
      << "th,td{border:1px solid #cbd5e1;padding:8px 10px;text-align:left}"
      << "th{background:#f1f5f9}.num{text-align:right;font-variant-numeric:tabular-nums}"
      << "pre{background:#f8fafc;border:1px solid #e2e8f0;padding:12px;overflow:auto;font-size:12px}</style></head><body>";
    h << "<h1>ProcessWeaver: Аналитический отчёт по проекту " << out.manifest.project_id << "</h1>";
    h << "<p><strong>Run ID:</strong> " << out.manifest.run_id << " | <strong>Git HEAD:</strong> <code>"
      << out.manifest.git_head_sha << "</code> | <strong>Время:</strong> " << out.manifest.timestamp_utc << "</p>";
    h << "<h2>1. Ключевые показатели (KPI) и авторские метрики</h2><table><tr><th>Метрика</th><th class=\"num\">Значение</th></tr>"
      << "<tr><td>Всего кейсов / событий</td><td class=\"num\">" << out.metrics.total_cases << " / " << out.metrics.total_events << "</td></tr>"
      << "<tr><td>Средний Lead Time (ч)</td><td class=\"num\">" << out.metrics.avg_lead_time_h << "</td></tr>"
      << "<tr><td>Средний Cycle Time (ч)</td><td class=\"num\">" << out.metrics.avg_cycle_time_h << "</td></tr>"
      << "<tr><td>Среднее ожидание ревью (ч)</td><td class=\"num\">" << out.metrics.avg_review_wait_h << "</td></tr>"
      << "<tr><td>Доля возвратов (Rework Rate, %)</td><td class=\"num\">" << out.metrics.rework_rate_pct << "%</td></tr>"
      << "<tr><td>Индекс турбулентности доработок (RTI)</td><td class=\"num\">" << out.metrics.rework_turbulence_index << "</td></tr>"
      << "<tr><td>Коэффициент дисбаланса очереди ревью (RQS)</td><td class=\"num\">" << out.metrics.review_queue_skewness << "</td></tr>"
      << "<tr><td>Соответствие To-Be (Token Replay Fitness)</td><td class=\"num\">" << (out.conformance.fitness_score * 100.0) << "%</td></tr></table>";

    h << "<h2>2. Обнаруженные нарушения соответствия (" << out.conformance.violations.size() << ")</h2>"
      << "<table><tr><th>Правило</th><th>Кейс</th><th>Модуль</th><th>Уровень</th><th class=\"num\">Severity</th><th>Описание</th></tr>";
    for (const auto& v : out.conformance.violations) {
      h << "<tr><td>" << v.rule_id << "</td><td>" << v.case_id << "</td><td>" << v.module_name << "</td><td>"
        << v.severity_label << "</td><td class=\"num\">" << v.severity_score << "</td><td>" << v.description << "</td></tr>";
    }
    h << "</table>";

    h << "<h2>3. Граф процесса As-Is (Graphviz DOT)</h2><pre>" << out.as_is_graph.dot_source << "</pre>";
    h << "<h2>4. Результаты What-If симуляций</h2><table><tr><th>Сценарий</th><th>Lead Time (было → стало)</th><th>Ожидание ревью</th><th>Риск</th></tr>";
    for (const auto& s : out.simulations) {
      h << "<tr><td>" << s.title << "</td><td class=\"num\">" << s.baseline_lead_time_h << " → " << s.simulated_lead_time_h
        << " ч</td><td class=\"num\">" << s.baseline_review_wait_h << " → " << s.simulated_review_wait_h
        << " ч</td><td class=\"num\">" << s.baseline_risk_score << " → " << s.simulated_risk_score << "</td></tr>";
    }
    h << "</table></body></html>";
    return h.str();
  }
};

}  // namespace pw
