#pragma once

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "pw/time_utils.hpp"
#include "pw/types.hpp"

namespace pw {

struct SeverityScorer {
  [[nodiscard]] static int compute(int base_weight, bool critical_module, int recurrence_count = 1) noexcept {
    double m_mod = critical_module ? 1.25 : 1.0;
    double m_rec = 1.0 + 0.15 * static_cast<double>(std::min(std::max(0, recurrence_count - 1), 3));
    int score = static_cast<int>(std::round(static_cast<double>(base_weight) * m_mod * m_rec));
    return std::clamp(score, 0, 100);
  }

  [[nodiscard]] static std::string label(int score) {
    if (score >= 80) return "Critical";
    if (score >= 60) return "High";
    if (score >= 35) return "Medium";
    return "Low";
  }
};

inline std::string build_trace_excerpt(const std::vector<Event>& trace) {
  std::ostringstream oss;
  for (size_t i = 0; i < trace.size(); ++i) {
    if (i > 0) oss << " -> ";
    oss << trace[i].activity;
    if (!trace[i].actor.empty()) oss << "(" << trace[i].actor << ")";
  }
  return oss.str();
}

// Abstract rule interface required by Module 3
class Rule {
 public:
  virtual ~Rule() = default;
  [[nodiscard]] virtual std::string id() const = 0;
  [[nodiscard]] virtual std::string name() const = 0;
  [[nodiscard]] virtual std::string category() const = 0;
  [[nodiscard]] virtual std::vector<Violation> check(const EventLog& log,
                                                     const ProcessGraph& model,
                                                     const ToBeModel& tobe,
                                                     const ModuleConfig& modules) const = 0;
};

// 1. Role/Author Rule: Author of CommitPushed cannot approve own review
class NoSelfApprovalRule final : public Rule {
 public:
  [[nodiscard]] std::string id() const override { return "R01_NoSelfApproval"; }
  [[nodiscard]] std::string name() const override { return "Запрет самоутверждения (Author != Reviewer)"; }
  [[nodiscard]] std::string category() const override { return "role"; }

  [[nodiscard]] std::vector<Violation> check(const EventLog& log, const ProcessGraph&, const ToBeModel&,
                                             const ModuleConfig& modules) const override {
    std::vector<Violation> out;
    for (const auto& [cid, trace] : log.group_by_case()) {
      std::set<std::string> commit_authors;
      std::string mod = "PlatformCore";
      for (const auto& ev : trace) {
        if (ev.module_name != modules.default_module) mod = ev.module_name;
        if (ev.activity == "CommitPushed" && !ev.actor.empty()) {
          commit_authors.insert(ev.actor);
        }
      }
      for (const auto& ev : trace) {
        if (ev.activity == "ReviewApproved" && !ev.actor.empty() && commit_authors.count(ev.actor)) {
          int sc = SeverityScorer::compute(76, modules.is_critical(mod), 1);
          out.push_back({id(), name(), category(), cid, mod, SeverityScorer::label(sc), sc,
                         "Автор коммита '" + ev.actor + "' самостоятельно утвердил ревью (ReviewApproved).",
                         build_trace_excerpt(trace)});
        }
      }
    }
    return out;
  }
};

// 2. Role/Author Rule: Activity performed by role not authorized in To-Be DSL
class UnauthorizedRoleRule final : public Rule {
 public:
  [[nodiscard]] std::string id() const override { return "R02_UnauthorizedRole"; }
  [[nodiscard]] std::string name() const override { return "Нарушение ролевой матрицы ответственности"; }
  [[nodiscard]] std::string category() const override { return "role"; }

  [[nodiscard]] std::vector<Violation> check(const EventLog& log, const ProcessGraph&, const ToBeModel& tobe,
                                             const ModuleConfig& modules) const override {
    std::unordered_map<std::string, std::set<std::string>> allowed_roles;
    for (const auto& [role, acts] : tobe.role_activities) {
      for (const auto& a : acts) allowed_roles[a].insert(role);
    }

    std::vector<Violation> out;
    for (const auto& [cid, trace] : log.group_by_case()) {
      std::string mod = trace.empty() ? "PlatformCore" : trace.front().module_name;
      for (const auto& ev : trace) {
        auto it = allowed_roles.find(ev.activity);
        if (it != allowed_roles.end() && !it->second.empty() && !it->second.count(ev.role)) {
          int sc = SeverityScorer::compute(55, modules.is_critical(ev.module_name), 1);
          out.push_back({id(), name(), category(), cid, ev.module_name, SeverityScorer::label(sc), sc,
                         "Стадия '" + ev.activity + "' выполнена ролью '" + ev.role + "' (" + ev.actor +
                             "), не закреплённой в To-Be DSL.",
                         build_trace_excerpt(trace)});
          break;
        }
      }
    }
    return out;
  }
};

// 3. Time/SLA Rule: Review wait time exceeds SLA (12h default, 6h critical)
class ReviewWaitSlaRule final : public Rule {
 public:
  [[nodiscard]] std::string id() const override { return "R03_ReviewWaitSla"; }
  [[nodiscard]] std::string name() const override { return "Превышение SLA ожидания ревью"; }
  [[nodiscard]] std::string category() const override { return "time"; }

  [[nodiscard]] std::vector<Violation> check(const EventLog& log, const ProcessGraph&, const ToBeModel& tobe,
                                             const ModuleConfig& modules) const override {
    std::vector<Violation> out;
    for (const auto& [cid, trace] : log.group_by_case()) {
      std::string mod = "PlatformCore";
      for (const auto& ev : trace) {
        if (ev.module_name != modules.default_module) mod = ev.module_name;
      }
      bool crit = modules.is_critical(mod);
      double threshold = crit ? tobe.sla.critical_module_review_h : tobe.sla.default_review_wait_h;

      for (size_t i = 0; i < trace.size(); ++i) {
        if (trace[i].activity == "ReviewRequested") {
          for (size_t j = i + 1; j < trace.size(); ++j) {
            if (trace[j].activity == "ReviewApproved" || trace[j].activity == "ReviewRejected") {
              double wait_h = time_utils::hours_between(trace[i].ts, trace[j].ts);
              if (wait_h > threshold) {
                int sc = SeverityScorer::compute(52, crit, wait_h > threshold * 2.0 ? 2 : 1);
                std::ostringstream desc;
                desc.precision(1);
                desc << std::fixed << "Время ожидания ревью составило " << wait_h << " ч при пороге SLA "
                     << threshold << " ч.";
                out.push_back({id(), name(), category(), cid, mod, SeverityScorer::label(sc), sc,
                               desc.str(), build_trace_excerpt(trace)});
              }
              break;
            }
          }
        }
      }
    }
    return out;
  }
};

// 4. Time/SLA Rule: Total case lead time exceeds max_lead_time
class LeadTimeSlaRule final : public Rule {
 public:
  [[nodiscard]] std::string id() const override { return "R04_LeadTimeSla"; }
  [[nodiscard]] std::string name() const override { return "Превышение SLA полного цикла (Lead Time)"; }
  [[nodiscard]] std::string category() const override { return "time"; }

  [[nodiscard]] std::vector<Violation> check(const EventLog& log, const ProcessGraph&, const ToBeModel& tobe,
                                             const ModuleConfig& modules) const override {
    std::vector<Violation> out;
    for (const auto& [cid, trace] : log.group_by_case()) {
      if (trace.size() < 2) continue;
      double lt = time_utils::hours_between(trace.front().ts, trace.back().ts);
      if (lt > tobe.sla.max_lead_time_h) {
        std::string mod = trace.front().module_name;
        int sc = SeverityScorer::compute(62, modules.is_critical(mod), lt > tobe.sla.max_lead_time_h * 1.5 ? 2 : 1);
        std::ostringstream desc;
        desc.precision(1);
        desc << std::fixed << "Lead time задачи " << lt << " ч превышает SLA " << tobe.sla.max_lead_time_h << " ч.";
        out.push_back({id(), name(), category(), cid, mod, SeverityScorer::label(sc), sc,
                       desc.str(), build_trace_excerpt(trace)});
      }
    }
    return out;
  }
};

// 5. Time/SLA Rule: Delay between IssueCreated and IssueAssigned / CommitPushed exceeds threshold
class AssignmentIdleSlaRule final : public Rule {
 public:
  [[nodiscard]] std::string id() const override { return "R05_AssignmentIdleSla"; }
  [[nodiscard]] std::string name() const override { return "Задержка взятия задачи в работу (SLA)"; }
  [[nodiscard]] std::string category() const override { return "time"; }

  [[nodiscard]] std::vector<Violation> check(const EventLog& log, const ProcessGraph&, const ToBeModel& tobe,
                                             const ModuleConfig& modules) const override {
    std::vector<Violation> out;
    for (const auto& [cid, trace] : log.group_by_case()) {
      const Event* created = nullptr;
      const Event* assigned = nullptr;
      for (const auto& ev : trace) {
        if (ev.activity == "IssueCreated" && !created) created = &ev;
        if (ev.activity == "IssueAssigned" && !assigned) assigned = &ev;
      }
      if (created && assigned) {
        double idle_h = time_utils::hours_between(created->ts, assigned->ts);
        if (idle_h > tobe.sla.max_assignment_idle_h) {
          int sc = SeverityScorer::compute(42, modules.is_critical(assigned->module_name), 1);
          std::ostringstream desc;
          desc.precision(1);
          desc << std::fixed << "Задача ожидала назначения " << idle_h << " ч (SLA <= "
               << tobe.sla.max_assignment_idle_h << " ч).";
          out.push_back({id(), name(), category(), cid, assigned->module_name, SeverityScorer::label(sc), sc,
                         desc.str(), build_trace_excerpt(trace)});
        }
      }
    }
    return out;
  }
};

// 6. Structural Rule: ReleaseTagged / Deployed without ReviewApproved
class SkippedReviewRule final : public Rule {
 public:
  [[nodiscard]] std::string id() const override { return "R06_SkippedReview"; }
  [[nodiscard]] std::string name() const override { return "Релиз без обязательного этапа ReviewApproved"; }
  [[nodiscard]] std::string category() const override { return "structural"; }

  [[nodiscard]] std::vector<Violation> check(const EventLog& log, const ProcessGraph&, const ToBeModel&,
                                             const ModuleConfig& modules) const override {
    std::vector<Violation> out;
    for (const auto& [cid, trace] : log.group_by_case()) {
      bool has_rel = false;
      bool has_app = false;
      std::string mod = "PlatformCore";
      for (const auto& ev : trace) {
        if (ev.module_name != modules.default_module) mod = ev.module_name;
        if (ev.activity == "ReleaseTagged" || ev.activity == "Deployed") has_rel = true;
        if (ev.activity == "ReviewApproved") has_app = true;
      }
      if (has_rel && !has_app) {
        int sc = SeverityScorer::compute(82, modules.is_critical(mod), 1);
        out.push_back({id(), name(), category(), cid, mod, SeverityScorer::label(sc), sc,
                       "Выполнен релиз/деплой в обход обязательного код-ревью (отсутствует ReviewApproved).",
                       build_trace_excerpt(trace)});
      }
    }
    return out;
  }
};

// 7. Structural Rule: ReleaseTagged occurred without prior CIPassed (missing or out-of-order)
class ReleaseBeforeCiRule final : public Rule {
 public:
  [[nodiscard]] std::string id() const override { return "R07_ReleaseBeforeCI"; }
  [[nodiscard]] std::string name() const override { return "Нарушение порядка: релиз до прохождения CI"; }
  [[nodiscard]] std::string category() const override { return "structural"; }

  [[nodiscard]] std::vector<Violation> check(const EventLog& log, const ProcessGraph&, const ToBeModel&,
                                             const ModuleConfig& modules) const override {
    std::vector<Violation> out;
    for (const auto& [cid, trace] : log.group_by_case()) {
      int ci_idx = -1;
      int rel_idx = -1;
      std::string mod = "PlatformCore";
      for (size_t i = 0; i < trace.size(); ++i) {
        if (trace[i].module_name != modules.default_module) mod = trace[i].module_name;
        if (trace[i].activity == "CIPassed" && ci_idx < 0) ci_idx = static_cast<int>(i);
        if (trace[i].activity == "ReleaseTagged" && rel_idx < 0) rel_idx = static_cast<int>(i);
      }
      if (rel_idx >= 0 && (ci_idx < 0 || ci_idx > rel_idx)) {
        int sc = SeverityScorer::compute(78, modules.is_critical(mod), 1);
        std::string reason = (ci_idx < 0) ? "Этап CIPassed полностью пропущен перед ReleaseTagged."
                                          : "Этап CIPassed выполнен уже после ReleaseTagged (out-of-order).";
        out.push_back({id(), name(), category(), cid, mod, SeverityScorer::label(sc), sc, reason,
                       build_trace_excerpt(trace)});
      }
    }
    return out;
  }
};

// 8. Structural Rule: Excessive rework loops exceeding max_rework_cycles
class ExcessiveReworkRule final : public Rule {
 public:
  [[nodiscard]] std::string id() const override { return "R08_ExcessiveRework"; }
  [[nodiscard]] std::string name() const override { return "Аномальная петля доработок (Rework Storm)"; }
  [[nodiscard]] std::string category() const override { return "structural"; }

  [[nodiscard]] std::vector<Violation> check(const EventLog& log, const ProcessGraph&, const ToBeModel& tobe,
                                             const ModuleConfig& modules) const override {
    std::vector<Violation> out;
    for (const auto& [cid, trace] : log.group_by_case()) {
      int loops = 0;
      std::string mod = "PlatformCore";
      for (const auto& ev : trace) {
        if (ev.module_name != modules.default_module) mod = ev.module_name;
        if (ev.activity == "ReviewRejected") ++loops;
      }
      if (loops > tobe.sla.max_rework_cycles) {
        int sc = SeverityScorer::compute(48, modules.is_critical(mod), loops);
        out.push_back({id(), name(), category(), cid, mod, SeverityScorer::label(sc), sc,
                       "Число циклов возврата на доработку (" + std::to_string(loops) + ") превышает порог (" +
                           std::to_string(tobe.sla.max_rework_cycles) + ").",
                       build_trace_excerpt(trace)});
      }
    }
    return out;
  }
};

// 9. Traceability Rule: Commit without IssueCreated / IssueAssigned
class UnlinkedCommitRule final : public Rule {
 public:
  [[nodiscard]] std::string id() const override { return "R09_UnlinkedCommit"; }
  [[nodiscard]] std::string name() const override { return "Коммит без привязки к постановке задачи"; }
  [[nodiscard]] std::string category() const override { return "structural"; }

  [[nodiscard]] std::vector<Violation> check(const EventLog& log, const ProcessGraph&, const ToBeModel&,
                                             const ModuleConfig& modules) const override {
    std::vector<Violation> out;
    for (const auto& [cid, trace] : log.group_by_case()) {
      bool has_issue = false;
      bool has_commit = false;
      std::string mod = "PlatformCore";
      for (const auto& ev : trace) {
        if (ev.module_name != modules.default_module) mod = ev.module_name;
        if (ev.activity == "IssueCreated") has_issue = true;
        if (ev.activity == "CommitPushed") has_commit = true;
      }
      if (cid == "UNLINKED" || (has_commit && !has_issue)) {
        int sc = SeverityScorer::compute(40, modules.is_critical(mod), 1);
        out.push_back({id(), name(), category(), cid, mod, SeverityScorer::label(sc), sc,
                       "Изменения в коде зафиксированы без предшествующей регистрации IssueCreated.",
                       build_trace_excerpt(trace)});
      }
    }
    return out;
  }
};

class ConformanceChecker {
 public:
  [[nodiscard]] static ConformanceReport evaluate(const EventLog& log,
                                                  const ProcessGraph& as_is,
                                                  const ToBeModel& tobe,
                                                  const ModuleConfig& modules) {
    ConformanceReport rep;
    auto grouped = log.group_by_case();
    rep.total_cases = static_cast<int>(grouped.size());

    // Build expected To-Be dependency map for token replay
    std::set<std::string> mandatory_stages = {"IssueCreated", "IssueAssigned", "CommitPushed",
                                              "ReviewRequested", "CIPassed", "ReviewApproved", "ReleaseTagged"};
    std::set<std::string> allowed_activities(tobe.all_activities.begin(), tobe.all_activities.end());

    // Token replay per trace
    double sum_fitness = 0.0;
    std::set<std::string> non_compliant_cases;

    for (const auto& [cid, trace] : grouped) {
      int produced = 1;  // start token
      int consumed = 0;
      int missing = 0;
      int remaining = 0;

      std::set<std::string> seen;
      int local_reworks = 0;
      for (const auto& ev : trace) {
        seen.insert(ev.activity);
        if (!allowed_activities.empty() && !allowed_activities.count(ev.activity)) {
          rep.unexpected_steps_count++;
          remaining++;
        } else {
          produced++;
          consumed++;
        }
        if (ev.activity == "ReviewRejected" || ev.activity == "FixApplied") {
          local_reworks++;
        }
      }

      if (local_reworks > 0) rep.rework_loop_count += local_reworks;

      for (const auto& req : mandatory_stages) {
        if (!seen.count(req)) {
          missing++;
          rep.missing_steps_count++;
        }
      }

      // Check ordering: CIPassed after ReleaseTagged
      int ci_pos = -1, rel_pos = -1;
      for (size_t i = 0; i < trace.size(); ++i) {
        if (trace[i].activity == "CIPassed" && ci_pos < 0) ci_pos = static_cast<int>(i);
        if (trace[i].activity == "ReleaseTagged" && rel_pos < 0) rel_pos = static_cast<int>(i);
      }
      if (ci_pos >= 0 && rel_pos >= 0 && ci_pos > rel_pos) {
        rep.out_of_order_count++;
        missing++;
      }

      double c_part = produced > 0 ? 1.0 - std::min(1.0, static_cast<double>(missing) / static_cast<double>(produced)) : 1.0;
      double r_part = produced > 0 ? 1.0 - std::min(1.0, static_cast<double>(remaining) / static_cast<double>(produced)) : 1.0;
      sum_fitness += 0.5 * c_part + 0.5 * r_part;
    }

    if (rep.total_cases > 0) {
      rep.fitness_score = sum_fitness / static_cast<double>(rep.total_cases);
    }

    // Run all 9 conformance rules via polymorphic Rule interface
    std::vector<std::unique_ptr<Rule>> rules;
    rules.push_back(std::make_unique<NoSelfApprovalRule>());
    rules.push_back(std::make_unique<UnauthorizedRoleRule>());
    rules.push_back(std::make_unique<ReviewWaitSlaRule>());
    rules.push_back(std::make_unique<LeadTimeSlaRule>());
    rules.push_back(std::make_unique<AssignmentIdleSlaRule>());
    rules.push_back(std::make_unique<SkippedReviewRule>());
    rules.push_back(std::make_unique<ReleaseBeforeCiRule>());
    rules.push_back(std::make_unique<ExcessiveReworkRule>());
    rules.push_back(std::make_unique<UnlinkedCommitRule>());

    for (const auto& rule : rules) {
      auto v = rule->check(log, as_is, tobe, modules);
      for (auto& item : v) {
        non_compliant_cases.insert(item.case_id);
        rep.violations.push_back(std::move(item));
      }
    }

    std::sort(rep.violations.begin(), rep.violations.end(),
              [](const Violation& a, const Violation& b) { return a.severity_score > b.severity_score; });

    rep.compliant_cases = std::max(0, rep.total_cases - static_cast<int>(non_compliant_cases.size()));
    return rep;
  }
};

}  // namespace pw
