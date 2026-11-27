#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace pw {

using TimePoint = std::chrono::system_clock::time_point;

// Core Event struct required by ProcessWeaver Module 1
struct Event {
  std::string case_id;
  std::string activity;
  std::string role;
  TimePoint ts;
  std::string payload_json;
  uint64_t dedup_hash{0};

  // Enriched metadata for analytics and conformance
  std::string actor;
  std::string module_name;
  std::string source;  // "git" | "issue_json" | "issue_csv"
  std::string ts_iso;
};

struct EventLog {
  std::string project_id;
  std::vector<Event> events;

  [[nodiscard]] std::map<std::string, std::vector<Event>> group_by_case() const {
    std::map<std::string, std::vector<Event>> grouped;
    for (const auto& ev : events) {
      grouped[ev.case_id].push_back(ev);
    }
    for (auto& [cid, vec] : grouped) {
      std::sort(vec.begin(), vec.end(), [](const Event& a, const Event& b) {
        if (a.ts != b.ts) return a.ts < b.ts;
        return a.activity < b.activity;
      });
    }
    return grouped;
  }
};

struct ProcessNode {
  std::string id;
  int frequency{0};
  double avg_duration_hours{0.0};
  std::vector<std::string> roles;
  std::vector<std::string> modules;
};

struct ProcessEdge {
  std::string from;
  std::string to;
  int frequency{0};
  double dependency_score{0.0};
  bool is_parallel{false};
  bool is_rework_loop{false};
  bool is_alternative{false};
  double avg_transition_hours{0.0};
};

struct ProcessGraph {
  std::unordered_map<std::string, ProcessNode> nodes;
  std::vector<ProcessEdge> edges;
  std::vector<std::pair<std::string, std::string>> parallel_pairs;
  std::vector<std::string> rework_activities;
  std::string dot_source;
};

struct SlaPolicy {
  double default_review_wait_h{12.0};
  double critical_module_review_h{6.0};
  double max_lead_time_h{72.0};
  double max_assignment_idle_h{36.0};
  int max_rework_cycles{2};
};

struct ToBeRule {
  enum class Kind { Stage, Parallel, Branch, Join };
  Kind kind{Kind::Stage};
  std::vector<std::string> sources;
  std::vector<std::string> targets;
  std::string condition_label;
  int line{0};
  int column{0};
};

struct ToBeModel {
  std::string name;
  std::string version;
  SlaPolicy sla;
  std::unordered_map<std::string, std::vector<std::string>> role_activities;
  std::vector<ToBeRule> rules;
  std::vector<std::string> all_activities;
};

struct RoleWorkload {
  std::string role;
  int event_count{0};
  int unique_actors{0};
  double share_pct{0.0};
};

struct ModuleMetrics {
  std::string module_name;
  std::string domain;
  bool critical{false};
  int case_count{0};
  int event_count{0};
  double avg_lead_time_h{0.0};
  double rework_rate_pct{0.0};
  int violation_count{0};
};

struct ProcessMetrics {
  int total_cases{0};
  int total_events{0};
  double avg_lead_time_h{0.0};
  double median_lead_time_h{0.0};
  double avg_cycle_time_h{0.0};
  double avg_review_wait_h{0.0};
  double p90_review_wait_h{0.0};
  double rework_rate_pct{0.0};
  double skipped_stage_rate_pct{0.0};
  double avg_wip{0.0};
  // Two author-defined metrics with mathematical formulas
  double rework_turbulence_index{0.0};  // RTI
  double review_queue_skewness{0.0};    // RQS
  std::vector<RoleWorkload> role_workloads;
  std::vector<ModuleMetrics> module_metrics;
};

struct Violation {
  std::string rule_id;
  std::string rule_name;
  std::string category;  // "time" | "role" | "structural"
  std::string case_id;
  std::string module_name;
  std::string severity_label;  // "Critical" | "High" | "Medium" | "Low"
  int severity_score{0};
  std::string description;
  std::string trace_excerpt;
};

struct ConformanceReport {
  double fitness_score{1.0};
  int compliant_cases{0};
  int total_cases{0};
  int missing_steps_count{0};
  int unexpected_steps_count{0};
  int out_of_order_count{0};
  int rework_loop_count{0};
  std::vector<Violation> violations;
};

struct SimulationResult {
  std::string scenario_id;
  std::string title;
  uint64_t seed{42};
  double baseline_lead_time_h{0.0};
  double simulated_lead_time_h{0.0};
  double baseline_review_wait_h{0.0};
  double simulated_review_wait_h{0.0};
  double baseline_queue_len{0.0};
  double simulated_queue_len{0.0};
  double baseline_risk_score{0.0};
  double simulated_risk_score{0.0};
  std::string summary;
};

struct ImprovementAction {
  std::string id;
  std::string title;
  std::string target_area;
  std::string expected_effect;
  std::string implementation_cost;
  std::string adoption_risk;
  int priority_rank{1};
};

struct BenchmarkResult {
  int runs{3};
  double full_import_median_ms{0.0};
  double incremental_import_median_ms{0.0};
  double speedup_factor{1.0};
  int full_events_inserted{0};
  int incremental_events_inserted{0};
};

struct RunManifest {
  std::string run_id;
  std::string project_id;
  std::string timestamp_utc;
  std::string compiler_version;
  std::string cxx_flags;
  std::string git_head_sha;
  int git_commit_count{0};
  std::string issues_sha256;
  std::string roles_sha256;
  std::string modules_sha256;
  std::string dsl_sha256;
  int total_events{0};
  int inserted_events{0};
  bool incremental{false};
};

struct RoleConfig {
  std::unordered_map<std::string, std::string> actor_to_role;
  std::unordered_map<std::string, std::vector<std::string>> role_responsibilities;
};

struct ModuleRule {
  std::string name;
  std::string domain;
  bool critical{false};
  std::vector<std::string> prefixes;
};

struct ModuleConfig {
  std::string default_module{"PlatformCore"};
  std::vector<ModuleRule> rules;

  [[nodiscard]] std::string resolve(std::string_view file_path) const {
    for (const auto& r : rules) {
      for (const auto& p : r.prefixes) {
        if (file_path.find(p) != std::string_view::npos) {
          return r.name;
        }
      }
    }
    return default_module;
  }

  [[nodiscard]] bool is_critical(std::string_view mod_name) const {
    for (const auto& r : rules) {
      if (r.name == mod_name) return r.critical;
    }
    return false;
  }
};

}  // namespace pw
