import type { ConformanceReport, ProcessMetrics } from '../types';

interface Props {
  metrics: ProcessMetrics;
  conformance: ConformanceReport;
}

export function MetricsAndKpiView({ metrics, conformance }: Props) {
  const kpis = [
    { label: 'Средний Lead Time', value: `${metrics.avg_lead_time_h.toFixed(1)} ч`, sub: `Медиана: ${metrics.median_lead_time_h.toFixed(1)} ч` },
    { label: 'Средний Cycle Time', value: `${metrics.avg_cycle_time_h.toFixed(1)} ч`, sub: 'От CommitPushed до релиза' },
    { label: 'Ожидание ревью', value: `${metrics.avg_review_wait_h.toFixed(1)} ч`, sub: `P90: ${metrics.p90_review_wait_h.toFixed(1)} ч` },
    { label: 'Доля возвратов (Rework)', value: `${metrics.rework_rate_pct.toFixed(1)}%`, sub: `Пропуски стадий: ${metrics.skipped_stage_rate_pct.toFixed(1)}%` },
    { label: 'Средний WIP', value: metrics.avg_wip.toFixed(2), sub: `${metrics.total_cases} кейсов · ${metrics.total_events} событий` },
    { label: 'Token Replay Fitness', value: `${(conformance.fitness_score * 100).toFixed(1)}%`, sub: `${conformance.compliant_cases} из ${conformance.total_cases} без нарушений` },
  ];

  return (
    <div className="space-y-8">
      <div className="border-b border-slate-200 pb-4">
        <h2 className="text-xl font-semibold text-slate-900">Метрики процесса и обогащение по модулям</h2>
        <p className="mt-1 text-sm text-slate-600">
          Временные показатели потока, распределение ролей, авторские метрики RTI/RQS и агрегация по модулям кода.
        </p>
      </div>

      {/* KPI Strip */}
      <div className="grid grid-cols-1 gap-4 sm:grid-cols-2 lg:grid-cols-3">
        {kpis.map((k) => (
          <div key={k.label} className="rounded-lg border border-slate-200 bg-white p-4">
            <div className="text-xs font-medium text-slate-500">{k.label}</div>
            <div className="mt-1.5 font-mono text-2xl font-semibold tabular-nums text-slate-900">{k.value}</div>
            <div className="mt-1 text-xs text-slate-500 tabular-nums">{k.sub}</div>
          </div>
        ))}
      </div>

      {/* Two Author Metrics */}
      <div className="grid grid-cols-1 gap-4 lg:grid-cols-2">
        <div className="rounded-lg border border-slate-200 bg-white p-5">
          <div className="flex items-baseline justify-between gap-4">
            <h3 className="text-sm font-semibold text-slate-900">Авторская метрика 1: Индекс турбулентности доработок (RTI)</h3>
            <span className="font-mono text-xl font-semibold tabular-nums text-blue-700">
              {metrics.rework_turbulence_index.toFixed(3)}
            </span>
          </div>
          <div className="mt-2 rounded bg-slate-50 px-3 py-2 font-mono text-xs text-slate-700">
            RTI = Σ(r_c · w_crit(c)) / (|C| · max(1, L_avg / 8))
          </div>
          <p className="mt-2 text-xs leading-relaxed text-slate-600">
            Оценивает каскадную стоимость возвратов на доработку с учётом коэффициента критичности модуля (w_crit = 1.5 для критических модулей). Значение &lt; 0.35 соответствует устойчивому потоку, &gt; 0.80 — высокой турбулентности.
          </p>
        </div>

        <div className="rounded-lg border border-slate-200 bg-white p-5">
          <div className="flex items-baseline justify-between gap-4">
            <h3 className="text-sm font-semibold text-slate-900">Авторская метрика 2: Дисбаланс очереди ревью (RQS)</h3>
            <span className="font-mono text-xl font-semibold tabular-nums text-blue-700">
              {metrics.review_queue_skewness.toFixed(3)}
            </span>
          </div>
          <div className="mt-2 rounded bg-slate-50 px-3 py-2 font-mono text-xs text-slate-700">
            RQS = ((P90 - P50) / (P50 + 0.5)) · (1 + σ(load) / μ(load))
          </div>
          <p className="mt-2 text-xs leading-relaxed text-slate-600">
            Измеряет риск «хвоста задержек» код-ревью, взвешенный на неравномерность нагрузки между ревьюерами. Показывает скрытые узкие места, не видимые по среднему значению.
          </p>
        </div>
      </div>

      {/* Role Workload + Module Enrichment */}
      <div className="grid grid-cols-1 gap-6 lg:grid-cols-12">
        <div className="rounded-lg border border-slate-200 bg-white p-5 lg:col-span-5">
          <h3 className="text-sm font-semibold text-slate-900">Распределение нагрузки по ролям</h3>
          <div className="mt-4 space-y-3">
            {metrics.role_workloads.map((rw) => (
              <div key={rw.role} className="space-y-1">
                <div className="flex items-center justify-between text-xs">
                  <span className="font-medium text-slate-800">
                    {rw.role} <span className="text-slate-400">· {rw.unique_actors} уч.</span>
                  </span>
                  <span className="font-mono tabular-nums text-slate-700">
                    {rw.event_count} соб. ({rw.share_pct.toFixed(1)}%)
                  </span>
                </div>
                <div className="h-2 w-full overflow-hidden rounded-full bg-slate-100">
                  <div className="h-full bg-blue-700" style={{ width: `${Math.min(100, rw.share_pct)}%` }} />
                </div>
              </div>
            ))}
          </div>
        </div>

        <div className="rounded-lg border border-slate-200 bg-white p-5 lg:col-span-7">
          <h3 className="text-sm font-semibold text-slate-900">Агрегация метрик по модулям кода</h3>
          <div className="mt-3 overflow-x-auto">
            <table className="w-full text-left text-xs">
              <thead>
                <tr className="border-b border-slate-200 text-slate-500">
                  <th className="py-2 pr-3 font-medium">Модуль</th>
                  <th className="py-2 pr-3 font-medium">Класс</th>
                  <th className="py-2 pr-3 text-right font-medium">Кейсы</th>
                  <th className="py-2 pr-3 text-right font-medium">Lead Time</th>
                  <th className="py-2 pr-3 text-right font-medium">Rework</th>
                  <th className="py-2 text-right font-medium">Нарушения</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-slate-100">
                {metrics.module_metrics.map((mm) => (
                  <tr key={mm.module_name} className="hover:bg-slate-50">
                    <td className="py-2.5 pr-3 font-medium text-slate-900">
                      {mm.module_name}
                      <div className="text-[11px] font-normal text-slate-500">{mm.domain || 'Базовый модуль'}</div>
                    </td>
                    <td className="py-2.5 pr-3 text-slate-600">{mm.critical ? 'Критический' : 'Стандартный'}</td>
                    <td className="py-2.5 pr-3 text-right font-mono tabular-nums text-slate-700">{mm.case_count}</td>
                    <td className="py-2.5 pr-3 text-right font-mono tabular-nums text-slate-700">
                      {mm.avg_lead_time_h.toFixed(1)} ч
                    </td>
                    <td className="py-2.5 pr-3 text-right font-mono tabular-nums text-slate-700">
                      {mm.rework_rate_pct.toFixed(0)}%
                    </td>
                    <td
                      className={`py-2.5 text-right font-mono font-semibold tabular-nums ${
                        mm.violation_count > 0 ? 'text-red-600' : 'text-emerald-700'
                      }`}
                    >
                      {mm.violation_count}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </div>
      </div>
    </div>
  );
}
