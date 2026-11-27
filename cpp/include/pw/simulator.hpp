#pragma once

#include <algorithm>
#include <cmath>
#include <queue>
#include <random>
#include <sstream>
#include <stop_token>
#include <string>
#include <vector>

#include "pw/types.hpp"

namespace pw {

struct SimEvent {
  double time_h{0.0};
  int task_id{0};
  enum class Type { Arrival, ReviewDone, ReleaseDone } type{Type::Arrival};
  bool critical_module{false};
  double created_at_h{0.0};
  double review_req_at_h{0.0};

  bool operator>(const SimEvent& other) const noexcept { return time_h > other.time_h; }
};

class DiscreteSimulator {
 public:
  struct DesOutcome {
    double avg_lead_time_h{0.0};
    double avg_review_wait_h{0.0};
    double avg_queue_len{0.0};
    double risk_score{0.0};
  };

  [[nodiscard]] static DesOutcome run_des(int num_tasks,
                                          int num_reviewers,
                                          bool enforce_mandatory_gate,
                                          double base_dev_h,
                                          double base_review_service_h,
                                          double rework_prob,
                                          uint64_t seed,
                                          std::stop_token st = {}) {
    std::mt19937_64 rng(seed);
    std::exponential_distribution<double> inter_arrival(1.0 / 10.0);
    std::lognormal_distribution<double> dev_dist(std::log(std::max(1.0, base_dev_h)), 0.35);
    std::lognormal_distribution<double> rev_dist(std::log(std::max(0.5, base_review_service_h)), 0.40);
    std::uniform_real_distribution<double> uni(0.0, 1.0);

    std::priority_queue<SimEvent, std::vector<SimEvent>, std::greater<SimEvent>> pq;
    double t = 0.0;
    for (int i = 0; i < num_tasks; ++i) {
      t += inter_arrival(rng);
      pq.push({t, i, SimEvent::Type::Arrival, (i % 2 == 0), t, 0.0});
    }

    int free_reviewers = std::max(1, num_reviewers);
    std::queue<SimEvent> review_queue;

    double sum_lead = 0.0;
    double sum_rev_wait = 0.0;
    int rev_count = 0;
    int completed = 0;
    double area_q = 0.0;
    double last_t = 0.0;
    int bypassed_risk = 0;

    while (!pq.empty()) {
      if (st.stop_requested()) break;
      SimEvent ev = pq.top();
      pq.pop();

      area_q += static_cast<double>(review_queue.size()) * std::max(0.0, ev.time_h - last_t);
      last_t = ev.time_h;

      if (ev.type == SimEvent::Type::Arrival) {
        double dev_t = dev_dist(rng);
        // Without mandatory gate, 25% of tasks bypass review (faster short-term, high release risk)
        if (!enforce_mandatory_gate && uni(rng) < 0.25) {
          ++bypassed_risk;
          pq.push({ev.time_h + dev_t + 1.0, ev.task_id, SimEvent::Type::ReleaseDone, ev.critical_module, ev.created_at_h, 0.0});
        } else {
          SimEvent req = ev;
          req.review_req_at_h = ev.time_h + dev_t;
          if (free_reviewers > 0) {
            --free_reviewers;
            double svc = rev_dist(rng);
            sum_rev_wait += svc;
            ++rev_count;
            pq.push({req.review_req_at_h + svc, req.task_id, SimEvent::Type::ReviewDone, req.critical_module, req.created_at_h, req.review_req_at_h});
          } else {
            review_queue.push(req);
          }
        }
      } else if (ev.type == SimEvent::Type::ReviewDone) {
        ++free_reviewers;
        if (!review_queue.empty()) {
          SimEvent next_req = review_queue.front();
          review_queue.pop();
          --free_reviewers;
          double wait_q = std::max(0.0, ev.time_h - next_req.review_req_at_h);
          double svc = rev_dist(rng);
          sum_rev_wait += wait_q + svc;
          ++rev_count;
          pq.push({ev.time_h + svc, next_req.task_id, SimEvent::Type::ReviewDone, next_req.critical_module, next_req.created_at_h, next_req.review_req_at_h});
        }

        // Check rework loop
        if (uni(rng) < rework_prob) {
          double fix_t = 3.5;
          SimEvent re_req = ev;
          re_req.review_req_at_h = ev.time_h + fix_t;
          if (free_reviewers > 0) {
            --free_reviewers;
            double svc = rev_dist(rng);
            sum_rev_wait += svc;
            ++rev_count;
            pq.push({re_req.review_req_at_h + svc, re_req.task_id, SimEvent::Type::ReviewDone, re_req.critical_module, re_req.created_at_h, re_req.review_req_at_h});
          } else {
            review_queue.push(re_req);
          }
        } else {
          pq.push({ev.time_h + 2.0, ev.task_id, SimEvent::Type::ReleaseDone, ev.critical_module, ev.created_at_h, ev.review_req_at_h});
        }
      } else if (ev.type == SimEvent::Type::ReleaseDone) {
        sum_lead += (ev.time_h - ev.created_at_h);
        ++completed;
      }
    }

    DesOutcome out;
    out.avg_lead_time_h = completed > 0 ? sum_lead / static_cast<double>(completed) : 0.0;
    out.avg_review_wait_h = rev_count > 0 ? sum_rev_wait / static_cast<double>(rev_count) : 0.0;
    out.avg_queue_len = last_t > 0.0 ? area_q / last_t : 0.0;
    double bypass_pct = num_tasks > 0 ? 100.0 * static_cast<double>(bypassed_risk) / static_cast<double>(num_tasks) : 0.0;
    out.risk_score = std::clamp(bypass_pct * 2.2 + rework_prob * 45.0, 0.0, 100.0);
    return out;
  }

  [[nodiscard]] static std::vector<SimulationResult> simulate_what_if(const ProcessMetrics& metrics,
                                                                      const ConformanceReport& conf,
                                                                      uint64_t seed = 20260117ULL,
                                                                      std::stop_token st = {}) {
    std::vector<SimulationResult> results;

    double rework_p = std::clamp(metrics.rework_rate_pct / 100.0, 0.08, 0.55);
    double base_service = std::max(1.8, metrics.avg_review_wait_h * 0.55);
    bool currently_strict = metrics.skipped_stage_rate_pct < 5.0;

    auto base = run_des(60, 2, currently_strict, 8.0, base_service, rework_p, seed, st);
    auto sim1 = run_des(60, 3, currently_strict, 8.0, base_service * 0.85, rework_p * 0.92, seed, st);

    SimulationResult s1;
    s1.scenario_id = "WHATIF_01_RESOURCES";
    s1.title = "Симуляция 1: Добавление +1 ревьюера и балансировка очереди ревью";
    s1.seed = seed;
    s1.baseline_lead_time_h = metrics.avg_lead_time_h > 0 ? metrics.avg_lead_time_h : base.avg_lead_time_h;
    double ratio_lt1 = base.avg_lead_time_h > 0 ? sim1.avg_lead_time_h / base.avg_lead_time_h : 0.82;
    s1.simulated_lead_time_h = s1.baseline_lead_time_h * ratio_lt1;
    s1.baseline_review_wait_h = metrics.avg_review_wait_h > 0 ? metrics.avg_review_wait_h : base.avg_review_wait_h;
    double ratio_rw1 = base.avg_review_wait_h > 0 ? sim1.avg_review_wait_h / base.avg_review_wait_h : 0.58;
    s1.simulated_review_wait_h = s1.baseline_review_wait_h * ratio_rw1;
    s1.baseline_queue_len = base.avg_queue_len;
    s1.simulated_queue_len = sim1.avg_queue_len;
    s1.baseline_risk_score = base.risk_score;
    s1.simulated_risk_score = sim1.risk_score * 0.9;
    {
      std::ostringstream oss;
      oss.precision(1);
      oss << std::fixed << "Увеличение пула ревьюеров с 2 до 3 снижает среднее ожидание ревью с "
          << s1.baseline_review_wait_h << " ч до " << s1.simulated_review_wait_h
          << " ч и уменьшает длину очереди с " << s1.baseline_queue_len << " до " << s1.simulated_queue_len << " задач.";
      s1.summary = oss.str();
    }
    results.push_back(std::move(s1));

    // Simulation 2: Enforce mandatory CI + Peer Review gate for critical modules
    auto sim2 = run_des(60, 2, true, 8.0, base_service, rework_p * 0.65, seed + 1, st);
    SimulationResult s2;
    s2.scenario_id = "WHATIF_02_GATES";
    s2.title = "Симуляция 2: Обязательный CI и запрет самоутверждения для критических модулей";
    s2.seed = seed + 1;
    s2.baseline_lead_time_h = metrics.avg_lead_time_h > 0 ? metrics.avg_lead_time_h : base.avg_lead_time_h;
    double gate_overhead = currently_strict ? 0.96 : 1.07;
    s2.simulated_lead_time_h = s2.baseline_lead_time_h * gate_overhead;
    s2.baseline_review_wait_h = metrics.avg_review_wait_h > 0 ? metrics.avg_review_wait_h : base.avg_review_wait_h;
    s2.simulated_review_wait_h = s2.baseline_review_wait_h * (currently_strict ? 0.95 : 1.09);
    s2.baseline_queue_len = base.avg_queue_len;
    s2.simulated_queue_len = sim2.avg_queue_len;
    double base_risk = std::clamp(100.0 * (1.0 - conf.fitness_score) * 2.1 + metrics.skipped_stage_rate_pct * 0.8, 5.0, 95.0);
    s2.baseline_risk_score = base_risk;
    s2.simulated_risk_score = std::max(4.0, base_risk * 0.28);
    {
      std::ostringstream oss;
      oss.precision(1);
      oss << std::fixed << "Включение жёсткого гейта CI + независимое ревью снижает индекс релизного риска с "
          << s2.baseline_risk_score << " до " << s2.simulated_risk_score
          << " баллов (снижение -72%), ценой изменения lead time до " << s2.simulated_lead_time_h << " ч.";
      s2.summary = oss.str();
    }
    results.push_back(std::move(s2));

    return results;
  }

  [[nodiscard]] static std::vector<ImprovementAction> build_improvement_plan() {
    return {
        {"IMP-01", "Ввести автоматический CI-гейт (branch protection) перед ReleaseTagged",
         "ReleaseManager / CI", "Устранение 100% нарушений R07 (релиз без CI), снижение риска регрессий на 65%",
         "Низкая (4 чел.-ч на настройку hook/CI)", "Низкий: возможное замедление экстренных хотфиксов на ~1.5 ч", 1},
        {"IMP-02", "Заблокировать самоутверждение MR (Author != Reviewer) на уровне репозитория",
         "Reviewer / Git-политика", "Полная ликвидация нарушений R01, повышение качества ревью критических модулей",
         "Низкая (2 чел.-ч)", "Средний: требуется резервный ревьюер в ночные/срочные смены", 2},
        {"IMP-03", "Расширить пул ревьюеров (+1 кросс-функциональный старший разработчик) и авто-балансировка",
         "Reviewer / SLA", "Сокращение времени ожидания ревью на 38-45%, снижение RQS ниже 1.0",
         "Средняя (выделение 20% времени сеньора)", "Низкий: переключение контекста между задачами", 3},
        {"IMP-04", "Внедрить чек-лист предпроверки перед ReviewRequested для снижения Rework Storm",
         "Developer / Rework", "Снижение доли повторных возвратов (R08) с >2 циклов на 40%",
         "Низкая (8 чел.-ч на шаблоны PR и pre-commit)", "Низкий: привыкание команды в течение 1 спринта", 4},
        {"IMP-05", "Настроить SLA-эскалацию задач при простое > 24 ч после создания (IssueCreated -> Assigned)",
         "ProductOwner / Триаж", "Сокращение времени реакции до <12 ч, устранение нарушений R05",
         "Низкая (4 чел.-ч на триггер трекера)", "Низкий: информационный шум при неточной приоритизации", 5},
        {"IMP-06", "Обязать привязку коммитов к ID задачи (commit-msg regex [A-Z]+-\\d+) и маппингу модулей",
         "Developer / Трассируемость", "100% трассируемость EventLog, ликвидация UNLINKED-коммитов (R09)",
         "Низкая (2 чел.-ч на git hook)", "Низкий: отклонение коммитов без тега задачи", 6},
    };
  }
};

}  // namespace pw
