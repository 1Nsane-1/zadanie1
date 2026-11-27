#pragma once

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "pw/time_utils.hpp"
#include "pw/types.hpp"

namespace pw {

class ProcessMiner {
 public:
  // Hybrid Heuristic Miner supporting concurrency (a || b), rework loops, and XOR alternatives
  [[nodiscard]] static ProcessGraph discover(const EventLog& log) {
    ProcessGraph graph;
    auto grouped = log.group_by_case();

    std::unordered_map<std::string, std::unordered_map<std::string, int>> dfg_counts;
    std::unordered_map<std::string, std::unordered_map<std::string, double>> dfg_hours_sum;
    std::unordered_map<std::string, std::set<std::string>> node_roles;
    std::unordered_map<std::string, std::set<std::string>> node_modules;
    std::unordered_map<std::string, double> node_dur_sum;
    std::unordered_map<std::string, int> node_dur_cnt;

    for (const auto& [cid, trace] : grouped) {
      for (size_t i = 0; i < trace.size(); ++i) {
        const auto& ev = trace[i];
        auto& node = graph.nodes[ev.activity];
        node.id = ev.activity;
        node.frequency++;
        if (!ev.role.empty()) node_roles[ev.activity].insert(ev.role);
        if (!ev.module_name.empty()) node_modules[ev.activity].insert(ev.module_name);

        if (i + 1 < trace.size()) {
          const auto& nxt = trace[i + 1];
          double dt = std::max(0.0, time_utils::hours_between(ev.ts, nxt.ts));
          dfg_counts[ev.activity][nxt.activity]++;
          dfg_hours_sum[ev.activity][nxt.activity] += dt;
          node_dur_sum[ev.activity] += dt;
          node_dur_cnt[ev.activity]++;
        }
      }
    }

    for (auto& [id, node] : graph.nodes) {
      if (node_dur_cnt[id] > 0) {
        node.avg_duration_hours = node_dur_sum[id] / static_cast<double>(node_dur_cnt[id]);
      }
      for (const auto& r : node_roles[id]) node.roles.push_back(r);
      for (const auto& m : node_modules[id]) node.modules.push_back(m);
    }

    std::set<std::pair<std::string, std::string>> seen_parallel;
    std::set<std::string> rework_set;

    for (const auto& [from, targets] : dfg_counts) {
      int out_edges_count = static_cast<int>(targets.size());
      for (const auto& [to, ab] : targets) {
        int ba = 0;
        if (auto it = dfg_counts.find(to); it != dfg_counts.end()) {
          if (auto it2 = it->second.find(from); it2 != it->second.end()) {
            ba = it2->second;
          }
        }

        double dep = (from == to)
                         ? static_cast<double>(ab) / static_cast<double>(ab + 1)
                         : static_cast<double>(ab - ba) / static_cast<double>(ab + ba + 1);

        // Concurrency heuristic: bidirectional balanced transitions (e.g. ReviewRequested <-> CIPassed)
        bool is_parallel = false;
        if (from != to && ab >= 2 && ba >= 2) {
          double asym = std::abs(static_cast<double>(ab - ba)) / static_cast<double>(ab + ba);
          if (asym <= 0.65) {
            is_parallel = true;
            std::pair<std::string, std::string> p = from < to ? std::make_pair(from, to) : std::make_pair(to, from);
            if (seen_parallel.insert(p).second) {
              graph.parallel_pairs.push_back(p);
            }
          }
        }

        bool is_rework = (from == to) ||
                         (from == "ReviewRejected" && to == "FixApplied") ||
                         (from == "FixApplied" && to == "ReviewRequested") ||
                         (from == "ReviewRequested" && to == "ReviewRejected");
        if (is_rework) {
          rework_set.insert(from);
          rework_set.insert(to);
        }

        bool is_alt = (!is_parallel && out_edges_count > 1);

        ProcessEdge edge;
        edge.from = from;
        edge.to = to;
        edge.frequency = ab;
        edge.dependency_score = dep;
        edge.is_parallel = is_parallel;
        edge.is_rework_loop = is_rework;
        edge.is_alternative = is_alt;
        edge.avg_transition_hours = dfg_hours_sum[from][to] / static_cast<double>(ab);
        graph.edges.push_back(std::move(edge));
      }
    }

    for (const auto& r : rework_set) graph.rework_activities.push_back(r);
    graph.dot_source = export_dot(graph);
    return graph;
  }

  [[nodiscard]] static std::string export_dot(const ProcessGraph& g) {
    std::ostringstream oss;
    oss << "digraph ProcessAsIs {\n"
        << "  rankdir=LR;\n"
        << "  node [shape=box, style=\"rounded,filled\", fillcolor=\"#F8FAFC\", color=\"#CBD5E1\", fontname=\"Manrope\"];\n"
        << "  edge [fontname=\"JetBrains Mono\", fontsize=10];\n";
    for (const auto& [id, node] : g.nodes) {
      oss << "  \"" << id << "\" [label=\"" << id << "\\n(n=" << node.frequency << ")\"];\n";
    }
    for (const auto& e : g.edges) {
      std::string color = "#64748B";
      std::string style = "solid";
      if (e.is_rework_loop) {
        color = "#DC2626";
        style = "dashed";
      } else if (e.is_parallel) {
        color = "#1D4ED8";
        style = "bold";
      } else if (e.is_alternative) {
        color = "#D97706";
      }
      oss << "  \"" << e.from << "\" -> \"" << e.to << "\" [label=\"" << e.frequency
          << "\", color=\"" << color << "\", style=\"" << style << "\"];\n";
    }
    oss << "}\n";
    return oss.str();
  }

  [[nodiscard]] static ProcessMetrics compute_metrics(const EventLog& log,
                                                      const ModuleConfig& modules,
                                                      const std::vector<Violation>& violations = {}) {
    ProcessMetrics m;
    auto grouped = log.group_by_case();
    m.total_cases = static_cast<int>(grouped.size());
    m.total_events = static_cast<int>(log.events.size());

    std::vector<double> lead_times;
    std::vector<double> cycle_times;
    std::vector<double> review_waits;
    int rework_cases = 0;
    int skipped_cases = 0;

    std::unordered_map<std::string, int> role_counts;
    std::unordered_map<std::string, std::set<std::string>> role_actors;
    std::unordered_map<std::string, int> reviewer_load;
    std::unordered_map<std::string, std::vector<double>> mod_leads;
    std::unordered_map<std::string, int> mod_reworks;
    std::unordered_map<std::string, int> mod_events;

    double total_active_span_h = 0.0;
    TimePoint global_min = TimePoint::max();
    TimePoint global_max = TimePoint::min();

    double rti_numerator = 0.0;

    for (const auto& [cid, trace] : grouped) {
      if (trace.empty()) continue;
      TimePoint first_ts = trace.front().ts;
      TimePoint last_ts = trace.back().ts;
      global_min = std::min(global_min, first_ts);
      global_max = std::max(global_max, last_ts);

      double lt = std::max(0.1, time_utils::hours_between(first_ts, last_ts));
      lead_times.push_back(lt);
      total_active_span_h += lt;

      // Cycle time: first CommitPushed to ReleaseTagged/Deployed/last
      TimePoint work_start = first_ts;
      for (const auto& ev : trace) {
        if (ev.activity == "CommitPushed") {
          work_start = ev.ts;
          break;
        }
      }
      cycle_times.push_back(std::max(0.1, time_utils::hours_between(work_start, last_ts)));

      bool has_rework = false;
      bool has_review_app = false;
      bool has_ci = false;
      int rework_count = 0;
      std::string primary_mod = trace.front().module_name;
      for (const auto& ev : trace) {
        role_counts[ev.role]++;
        if (!ev.actor.empty()) role_actors[ev.role].insert(ev.actor);
        mod_events[ev.module_name]++;
        if (ev.module_name != modules.default_module) primary_mod = ev.module_name;

        if (ev.activity == "ReviewRejected" || ev.activity == "FixApplied") {
          has_rework = true;
          ++rework_count;
        }
        if (ev.activity == "ReviewApproved") {
          has_review_app = true;
          if (!ev.actor.empty()) reviewer_load[ev.actor]++;
        }
        if (ev.activity == "CIPassed") has_ci = true;
      }

      // Compute review waits within trace
      for (size_t i = 0; i < trace.size(); ++i) {
        if (trace[i].activity == "ReviewRequested") {
          for (size_t j = i + 1; j < trace.size(); ++j) {
            if (trace[j].activity == "ReviewApproved" || trace[j].activity == "ReviewRejected") {
              review_waits.push_back(std::max(0.05, time_utils::hours_between(trace[i].ts, trace[j].ts)));
              break;
            }
          }
        }
      }

      if (has_rework) ++rework_cases;
      if (!has_review_app || !has_ci) ++skipped_cases;

      double w_crit = modules.is_critical(primary_mod) ? 1.5 : 1.0;
      rti_numerator += static_cast<double>(std::max(0, rework_count)) * w_crit;

      mod_leads[primary_mod].push_back(lt);
      if (has_rework) mod_reworks[primary_mod]++;
    }

    auto mean_vec = [](const std::vector<double>& v) {
      if (v.empty()) return 0.0;
      double s = 0.0;
      for (double x : v) s += x;
      return s / static_cast<double>(v.size());
    };
    auto percentile_vec = [](std::vector<double> v, double p) {
      if (v.empty()) return 0.0;
      std::sort(v.begin(), v.end());
      size_t idx = static_cast<size_t>(std::floor(p * static_cast<double>(v.size() - 1)));
      return v[idx];
    };

    m.avg_lead_time_h = mean_vec(lead_times);
    m.median_lead_time_h = percentile_vec(lead_times, 0.50);
    m.avg_cycle_time_h = mean_vec(cycle_times);
    m.avg_review_wait_h = mean_vec(review_waits);
    m.p90_review_wait_h = percentile_vec(review_waits, 0.90);

    if (m.total_cases > 0) {
      m.rework_rate_pct = 100.0 * static_cast<double>(rework_cases) / static_cast<double>(m.total_cases);
      m.skipped_stage_rate_pct = 100.0 * static_cast<double>(skipped_cases) / static_cast<double>(m.total_cases);
    }

    if (global_max > global_min) {
      double span_h = std::max(1.0, time_utils::hours_between(global_min, global_max));
      m.avg_wip = total_active_span_h / span_h;
    }

    // Author Metric 1: Rework Turbulence Index (RTI)
    double avg_stages = m.total_cases > 0 ? static_cast<double>(m.total_events) / static_cast<double>(m.total_cases) : 1.0;
    double norm_stages = std::max(1.0, avg_stages / 8.0);
    m.rework_turbulence_index = m.total_cases > 0 ? (rti_numerator / (static_cast<double>(m.total_cases) * norm_stages)) : 0.0;

    // Author Metric 2: Review Queue Skewness (RQS)
    double p50_rw = percentile_vec(review_waits, 0.50);
    double tail_ratio = (m.p90_review_wait_h - p50_rw) / (p50_rw + 0.5);
    std::vector<double> loads;
    for (const auto& [act, cnt] : reviewer_load) loads.push_back(static_cast<double>(cnt));
    double mu_l = mean_vec(loads);
    double var_l = 0.0;
    for (double x : loads) var_l += (x - mu_l) * (x - mu_l);
    double sigma_l = loads.empty() ? 0.0 : std::sqrt(var_l / static_cast<double>(loads.size()));
    double cv_l = mu_l > 0.0 ? sigma_l / mu_l : 0.0;
    m.review_queue_skewness = tail_ratio * (1.0 + cv_l);

    for (const auto& [r, cnt] : role_counts) {
      RoleWorkload rw;
      rw.role = r;
      rw.event_count = cnt;
      rw.unique_actors = static_cast<int>(role_actors[r].size());
      rw.share_pct = m.total_events > 0 ? 100.0 * static_cast<double>(cnt) / static_cast<double>(m.total_events) : 0.0;
      m.role_workloads.push_back(std::move(rw));
    }
    std::sort(m.role_workloads.begin(), m.role_workloads.end(),
              [](const RoleWorkload& a, const RoleWorkload& b) { return a.event_count > b.event_count; });

    std::unordered_map<std::string, int> mod_viol;
    for (const auto& v : violations) mod_viol[v.module_name]++;

    for (const auto& [mod_name, leads] : mod_leads) {
      ModuleMetrics mm;
      mm.module_name = mod_name;
      mm.critical = modules.is_critical(mod_name);
      for (const auto& r : modules.rules) {
        if (r.name == mod_name) {
          mm.domain = r.domain;
          break;
        }
      }
      mm.case_count = static_cast<int>(leads.size());
      mm.event_count = mod_events[mod_name];
      mm.avg_lead_time_h = mean_vec(leads);
      mm.rework_rate_pct = mm.case_count > 0 ? 100.0 * static_cast<double>(mod_reworks[mod_name]) / static_cast<double>(mm.case_count) : 0.0;
      mm.violation_count = mod_viol[mod_name];
      m.module_metrics.push_back(std::move(mm));
    }
    std::sort(m.module_metrics.begin(), m.module_metrics.end(),
              [](const ModuleMetrics& a, const ModuleMetrics& b) { return a.case_count > b.case_count; });

    return m;
  }
};

}  // namespace pw
