import type { AnalysisOutput, ImprovementAction, SimulationResult } from '../types';

interface Props {
  simulations: SimulationResult[];
  improvements: ImprovementAction[];
  comparison: { stable_core: AnalysisOutput; rapid_edge: AnalysisOutput } | null;
  loadingComparison: boolean;
  onLoadComparison: () => void;
}

export function SimulationsAndPlanView({
  simulations,
  improvements,
  comparison,
  loadingComparison,
  onLoadComparison,
}: Props) {
  return (
    <div className="space-y-8">
      <div className="border-b border-slate-200 pb-4">
        <h2 className="text-xl font-semibold text-slate-900">What-If симуляции, план улучшений и сравнение проектов</h2>
        <p className="mt-1 text-sm text-slate-600">
          Дискретно-событийная симуляция (DES) на C++20 с std::priority_queue и фиксированным seed для воспроизводимости.
        </p>
      </div>

      {/* 2 DES Simulations */}
      <div className="grid grid-cols-1 gap-6 lg:grid-cols-2">
        {simulations.map((s) => {
          const ltDelta =
            s.baseline_lead_time_h > 0
              ? (((s.simulated_lead_time_h - s.baseline_lead_time_h) / s.baseline_lead_time_h) * 100).toFixed(1)
              : '0.0';
          const rwDelta =
            s.baseline_review_wait_h > 0
              ? (((s.simulated_review_wait_h - s.baseline_review_wait_h) / s.baseline_review_wait_h) * 100).toFixed(1)
              : '0.0';
          const riskDelta =
            s.baseline_risk_score > 0
              ? (((s.simulated_risk_score - s.baseline_risk_score) / s.baseline_risk_score) * 100).toFixed(1)
              : '0.0';

          return (
            <div key={s.scenario_id} className="rounded-lg border border-slate-200 bg-white p-5">
              <div className="flex items-baseline justify-between gap-4">
                <h3 className="text-sm font-semibold text-slate-900">{s.title}</h3>
                <span className="font-mono text-xs text-slate-500">seed={s.seed}</span>
              </div>
              <p className="mt-2 text-xs leading-relaxed text-slate-600">{s.summary}</p>

              <div className="mt-4 overflow-x-auto">
                <table className="w-full text-left text-xs">
                  <thead>
                    <tr className="border-b border-slate-200 text-slate-500">
                      <th className="py-1.5 pr-2 font-medium">Показатель</th>
                      <th className="py-1.5 pr-2 text-right font-medium">Было</th>
                      <th className="py-1.5 pr-2 text-right font-medium">Прогноз</th>
                      <th className="py-1.5 text-right font-medium">Изменение</th>
                    </tr>
                  </thead>
                  <tbody className="divide-y divide-slate-100 font-mono tabular-nums">
                    <tr>
                      <td className="py-2 pr-2 font-sans text-slate-700">Lead Time (ч)</td>
                      <td className="py-2 pr-2 text-right text-slate-600">{s.baseline_lead_time_h.toFixed(1)}</td>
                      <td className="py-2 pr-2 text-right font-semibold text-slate-900">
                        {s.simulated_lead_time_h.toFixed(1)}
                      </td>
                      <td
                        className={`py-2 text-right ${
                          Number(ltDelta) <= 0 ? 'text-emerald-700' : 'text-amber-700'
                        }`}
                      >
                        {Number(ltDelta) > 0 ? `+${ltDelta}%` : `${ltDelta}%`}
                      </td>
                    </tr>
                    <tr>
                      <td className="py-2 pr-2 font-sans text-slate-700">Ожидание ревью (ч)</td>
                      <td className="py-2 pr-2 text-right text-slate-600">{s.baseline_review_wait_h.toFixed(1)}</td>
                      <td className="py-2 pr-2 text-right font-semibold text-slate-900">
                        {s.simulated_review_wait_h.toFixed(1)}
                      </td>
                      <td
                        className={`py-2 text-right ${
                          Number(rwDelta) <= 0 ? 'text-emerald-700' : 'text-amber-700'
                        }`}
                      >
                        {Number(rwDelta) > 0 ? `+${rwDelta}%` : `${rwDelta}%`}
                      </td>
                    </tr>
                    <tr>
                      <td className="py-2 pr-2 font-sans text-slate-700">Длина очереди ревью</td>
                      <td className="py-2 pr-2 text-right text-slate-600">{s.baseline_queue_len.toFixed(2)}</td>
                      <td className="py-2 pr-2 text-right font-semibold text-slate-900">
                        {s.simulated_queue_len.toFixed(2)}
                      </td>
                      <td className="py-2 text-right text-slate-600">—</td>
                    </tr>
                    <tr>
                      <td className="py-2 pr-2 font-sans text-slate-700">Индекс релизного риска</td>
                      <td className="py-2 pr-2 text-right text-slate-600">{s.baseline_risk_score.toFixed(1)}</td>
                      <td className="py-2 pr-2 text-right font-semibold text-slate-900">
                        {s.simulated_risk_score.toFixed(1)}
                      </td>
                      <td className="py-2 text-right text-emerald-700">
                        {Number(riskDelta) > 0 ? `+${riskDelta}%` : `${riskDelta}%`}
                      </td>
                    </tr>
                  </tbody>
                </table>
              </div>
            </div>
          );
        })}
      </div>

      {/* 6 Improvement Actions */}
      <div className="rounded-lg border border-slate-200 bg-white p-5">
        <h3 className="text-sm font-semibold text-slate-900">План корректирующих действий (6 мероприятий)</h3>
        <div className="mt-3 overflow-x-auto">
          <table className="w-full text-left text-xs">
            <thead>
              <tr className="border-b border-slate-200 text-slate-500">
                <th className="py-2 pr-3 font-medium">Приоритет</th>
                <th className="py-2 pr-3 font-medium">Мероприятие</th>
                <th className="py-2 pr-3 font-medium">Область</th>
                <th className="py-2 pr-3 font-medium">Ожидаемый эффект</th>
                <th className="py-2 pr-3 font-medium">Стоимость</th>
                <th className="py-2 font-medium">Риск внедрения</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-slate-100">
              {improvements.map((a) => (
                <tr key={a.id} className="hover:bg-slate-50">
                  <td className="py-2.5 pr-3 font-mono font-semibold text-blue-700 whitespace-nowrap">
                    #{a.priority_rank} · {a.id}
                  </td>
                  <td className="py-2.5 pr-3 font-medium text-slate-900">{a.title}</td>
                  <td className="py-2.5 pr-3 text-slate-600 whitespace-nowrap">{a.target_area}</td>
                  <td className="py-2.5 pr-3 text-slate-700">{a.expected_effect}</td>
                  <td className="py-2.5 pr-3 text-slate-600">{a.implementation_cost}</td>
                  <td className="py-2.5 text-slate-600">{a.adoption_risk}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </div>

      {/* Two-Project Comparison */}
      <div className="rounded-lg border border-slate-200 bg-white p-5">
        <div className="flex flex-wrap items-center justify-between gap-4 border-b border-slate-200 pb-3">
          <div>
            <h3 className="text-sm font-semibold text-slate-900">
              Сравнение проектов: StableCore («устойчивый») vs RapidEdge («хаотичный»)
            </h3>
            <p className="text-xs text-slate-500">Сопоставление по 8 ключевым показателям процесса и соответствия.</p>
          </div>
          <button
            type="button"
            disabled={loadingComparison}
            onClick={onLoadComparison}
            className="rounded-md border border-slate-200 bg-white px-3 py-1.5 text-xs font-medium text-slate-800 hover:bg-slate-50 disabled:opacity-60 whitespace-nowrap shrink-0"
          >
            {loadingComparison ? 'Сравнение...' : 'Обновить сравнение'}
          </button>
        </div>

        {!comparison ? (
          <div className="py-8 text-center text-xs text-slate-500">Загрузка сравнительных данных из C++20 ядра...</div>
        ) : (
          <div className="mt-3 overflow-x-auto">
            <table className="w-full text-left text-xs">
              <thead>
                <tr className="border-b border-slate-200 text-slate-500">
                  <th className="py-2 pr-4 font-medium">Показатель</th>
                  <th className="py-2 pr-4 text-right font-medium">StableCore (устойчивый)</th>
                  <th className="py-2 pr-4 text-right font-medium">RapidEdge (хаотичный)</th>
                  <th className="py-2 text-right font-medium">Разница / Вывод</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-slate-100 font-mono tabular-nums">
                {[
                  {
                    label: 'Средний Lead Time (ч)',
                    a: comparison.stable_core.metrics.avg_lead_time_h,
                    b: comparison.rapid_edge.metrics.avg_lead_time_h,
                    fmt: (x: number) => `${x.toFixed(1)} ч`,
                    note: 'Увеличение цикла из-за возвратов и очередей',
                  },
                  {
                    label: 'Ожидание ревью (ч)',
                    a: comparison.stable_core.metrics.avg_review_wait_h,
                    b: comparison.rapid_edge.metrics.avg_review_wait_h,
                    fmt: (x: number) => `${x.toFixed(1)} ч`,
                    note: 'Соблюдение SLA 12 ч в StableCore',
                  },
                  {
                    label: 'Доля возвратов (Rework Rate)',
                    a: comparison.stable_core.metrics.rework_rate_pct,
                    b: comparison.rapid_edge.metrics.rework_rate_pct,
                    fmt: (x: number) => `${x.toFixed(1)}%`,
                    note: 'Rework-штормы в RapidEdge',
                  },
                  {
                    label: 'Пропуск обязательных стадий',
                    a: comparison.stable_core.metrics.skipped_stage_rate_pct,
                    b: comparison.rapid_edge.metrics.skipped_stage_rate_pct,
                    fmt: (x: number) => `${x.toFixed(1)}%`,
                    note: 'Прямые релизы в обход CI и ревью',
                  },
                  {
                    label: 'Индекс турбулентности доработок (RTI)',
                    a: comparison.stable_core.metrics.rework_turbulence_index,
                    b: comparison.rapid_edge.metrics.rework_turbulence_index,
                    fmt: (x: number) => x.toFixed(3),
                    note: 'Авторская метрика каскадных доработок',
                  },
                  {
                    label: 'Дисбаланс очереди ревью (RQS)',
                    a: comparison.stable_core.metrics.review_queue_skewness,
                    b: comparison.rapid_edge.metrics.review_queue_skewness,
                    fmt: (x: number) => x.toFixed(3),
                    note: 'Авторская метрика хвоста задержек',
                  },
                  {
                    label: 'Token Replay Fitness',
                    a: comparison.stable_core.conformance.fitness_score * 100,
                    b: comparison.rapid_edge.conformance.fitness_score * 100,
                    fmt: (x: number) => `${x.toFixed(1)}%`,
                    note: 'Соответствие модели To-Be DSL',
                  },
                  {
                    label: 'Нарушения правил (шт.)',
                    a: comparison.stable_core.conformance.violations.length,
                    b: comparison.rapid_edge.conformance.violations.length,
                    fmt: (x: number) => `${x}`,
                    note: 'Преобладают R01, R06, R07, R08',
                  },
                ].map((row) => (
                  <tr key={row.label} className="hover:bg-slate-50">
                    <td className="py-2.5 pr-4 font-sans font-medium text-slate-900">{row.label}</td>
                    <td className="py-2.5 pr-4 text-right text-emerald-700 font-semibold">{row.fmt(row.a)}</td>
                    <td className="py-2.5 pr-4 text-right text-red-700 font-semibold">{row.fmt(row.b)}</td>
                    <td className="py-2.5 text-right font-sans text-slate-600">{row.note}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
      </div>
    </div>
  );
}
