import { useMemo, useState } from 'react';
import { Play, AlertTriangle, CheckCircle2, Search } from 'lucide-react';
import type { CaseTrace, ConformanceReport, Violation } from '../types';

interface Props {
  conformance: ConformanceReport;
  cases: CaseTrace[];
  dslText: string;
  onDslChange: (v: string) => void;
  onApplyCustomDsl: (dsl: string) => Promise<void>;
  dslStatus: { ok: boolean; message: string } | null;
  applyingDsl: boolean;
}

export function DslAndViolationsView({
  conformance,
  cases,
  dslText,
  onDslChange,
  onApplyCustomDsl,
  dslStatus,
  applyingDsl,
}: Props) {
  const [catFilter, setCatFilter] = useState<'all' | 'time' | 'role' | 'structural'>('all');
  const [sevFilter, setSevFilter] = useState<'all' | 'Critical' | 'High' | 'Medium' | 'Low'>('all');
  const [query, setQuery] = useState('');
  const [selectedCaseId, setSelectedCaseId] = useState<string | null>(null);

  const filtered = useMemo(() => {
    return conformance.violations.filter((v) => {
      if (catFilter !== 'all' && v.category !== catFilter) return false;
      if (sevFilter !== 'all' && v.severity_label !== sevFilter) return false;
      if (query.trim()) {
        const q = query.toLowerCase();
        return (
          v.case_id.toLowerCase().includes(q) ||
          v.rule_id.toLowerCase().includes(q) ||
          v.description.toLowerCase().includes(q) ||
          v.module_name.toLowerCase().includes(q)
        );
      }
      return true;
    });
  }, [conformance.violations, catFilter, sevFilter, query]);

  const selectedCase = useMemo(
    () => cases.find((c) => c.case_id === selectedCaseId) ?? null,
    [cases, selectedCaseId],
  );

  const sevColor = (label: Violation['severity_label']) => {
    switch (label) {
      case 'Critical':
        return 'text-red-700 font-semibold';
      case 'High':
        return 'text-amber-700 font-semibold';
      case 'Medium':
        return 'text-blue-700 font-medium';
      default:
        return 'text-slate-600';
    }
  };

  return (
    <div className="space-y-8">
      <div className="border-b border-slate-200 pb-4">
        <h2 className="text-xl font-semibold text-slate-900">Модель To-Be DSL и нарушения соответствия</h2>
        <p className="mt-1 text-sm text-slate-600">
          Рекурсивный нисходящий парсер ProcessWeaver DSL (C++20) и проверка 9 правил (SLA, роли, структура).
        </p>
      </div>

      {/* Token Replay summary strip */}
      <div className="grid grid-cols-2 gap-4 sm:grid-cols-5">
        <div className="rounded-lg border border-slate-200 bg-white p-3.5">
          <div className="text-xs text-slate-500">Replay Fitness</div>
          <div className="mt-1 font-mono text-lg font-semibold tabular-nums text-slate-900">
            {(conformance.fitness_score * 100).toFixed(1)}%
          </div>
        </div>
        <div className="rounded-lg border border-slate-200 bg-white p-3.5">
          <div className="text-xs text-slate-500">Пропуски стадий</div>
          <div className="mt-1 font-mono text-lg font-semibold tabular-nums text-slate-900">
            {conformance.missing_steps_count}
          </div>
        </div>
        <div className="rounded-lg border border-slate-200 bg-white p-3.5">
          <div className="text-xs text-slate-500">Лишние шаги</div>
          <div className="mt-1 font-mono text-lg font-semibold tabular-nums text-slate-900">
            {conformance.unexpected_steps_count}
          </div>
        </div>
        <div className="rounded-lg border border-slate-200 bg-white p-3.5">
          <div className="text-xs text-slate-500">Нарушение порядка</div>
          <div className="mt-1 font-mono text-lg font-semibold tabular-nums text-slate-900">
            {conformance.out_of_order_count}
          </div>
        </div>
        <div className="rounded-lg border border-slate-200 bg-white p-3.5">
          <div className="text-xs text-slate-500">Rework-петли</div>
          <div className="mt-1 font-mono text-lg font-semibold tabular-nums text-slate-900">
            {conformance.rework_loop_count}
          </div>
        </div>
      </div>

      {/* DSL Editor + Parser Diagnostics */}
      <div className="rounded-lg border border-slate-200 bg-white">
        <div className="flex flex-wrap items-center justify-between gap-3 border-b border-slate-200 px-4 py-3">
          <div>
            <h3 className="text-sm font-semibold text-slate-900">Редактор целевой модели (process_tobe.pw)</h3>
            <p className="text-xs text-slate-500">
              Измените пороги SLA или переходы и проверьте через C++20 парсер с диагностикой строка:столбец.
            </p>
          </div>
          <button
            type="button"
            disabled={applyingDsl}
            onClick={() => onApplyCustomDsl(dslText)}
            className="inline-flex items-center gap-1.5 rounded-md bg-blue-700 px-4 py-2 text-xs font-medium text-white hover:bg-blue-800 disabled:opacity-60 whitespace-nowrap shrink-0"
          >
            <Play className="h-3.5 w-3.5" />
            {applyingDsl ? 'Проверка...' : 'Проверить и пересчитать'}
          </button>
        </div>
        <textarea
          value={dslText}
          onChange={(e) => onDslChange(e.target.value)}
          spellCheck={false}
          rows={13}
          className="w-full resize-y bg-slate-50/70 p-4 font-mono text-xs leading-relaxed text-slate-900 focus:bg-white focus:outline-none"
        />
        {dslStatus && (
          <div
            className={`flex items-center gap-2 border-t px-4 py-2.5 text-xs ${
              dslStatus.ok
                ? 'border-emerald-200 bg-emerald-50/60 text-emerald-800'
                : 'border-red-200 bg-red-50/70 text-red-800'
            }`}
          >
            {dslStatus.ok ? <CheckCircle2 className="h-4 w-4 shrink-0" /> : <AlertTriangle className="h-4 w-4 shrink-0" />}
            <span className="font-mono">{dslStatus.message}</span>
          </div>
        )}
      </div>

      {/* Violations Filter & Table */}
      <div className="rounded-lg border border-slate-200 bg-white p-5">
        <div className="flex flex-wrap items-center justify-between gap-4 border-b border-slate-200 pb-4">
          <h3 className="text-sm font-semibold text-slate-900">
            Список нарушений соответствия ({filtered.length} из {conformance.violations.length})
          </h3>

          <div className="flex flex-wrap items-center gap-3">
            <div className="relative">
              <Search className="pointer-events-none absolute left-2.5 top-2 h-3.5 w-3.5 text-slate-400" />
              <input
                type="text"
                value={query}
                onChange={(e) => setQuery(e.target.value)}
                placeholder="Поиск кейса, правила..."
                className="rounded-md border border-slate-200 py-1.5 pl-8 pr-3 text-xs text-slate-800 placeholder:text-slate-400 focus:border-blue-600 focus:outline-none"
              />
            </div>

            <div className="flex items-center gap-1 rounded-md bg-slate-100 p-1">
              {(['all', 'time', 'role', 'structural'] as const).map((cat) => (
                <button
                  key={cat}
                  type="button"
                  onClick={() => setCatFilter(cat)}
                  className={`whitespace-nowrap shrink-0 rounded px-2.5 py-1 text-xs font-medium transition-colors ${
                    catFilter === cat ? 'bg-white text-slate-900 shadow-sm' : 'text-slate-600 hover:text-slate-900'
                  }`}
                >
                  {cat === 'all' ? 'Все' : cat === 'time' ? 'SLA / Время' : cat === 'role' ? 'Роли' : 'Структура'}
                </button>
              ))}
            </div>

            <select
              value={sevFilter}
              onChange={(e) => setSevFilter(e.target.value as typeof sevFilter)}
              className="rounded-md border border-slate-200 bg-white px-2.5 py-1.5 text-xs text-slate-700 focus:border-blue-600 focus:outline-none"
            >
              <option value="all">Любой уровень</option>
              <option value="Critical">Critical (80-100)</option>
              <option value="High">High (60-79)</option>
              <option value="Medium">Medium (35-59)</option>
              <option value="Low">Low (0-34)</option>
            </select>
          </div>
        </div>

        {filtered.length === 0 ? (
          <div className="py-10 text-center text-sm text-slate-500">
            Нарушений по выбранному фильтру не обнаружено.
          </div>
        ) : (
          <div className="mt-3 overflow-x-auto">
            <table className="w-full text-left text-xs">
              <thead>
                <tr className="border-b border-slate-200 text-slate-500">
                  <th className="py-2 pr-3 font-medium">Правило</th>
                  <th className="py-2 pr-3 font-medium">Кейс</th>
                  <th className="py-2 pr-3 font-medium">Модуль</th>
                  <th className="py-2 pr-3 font-medium">Уровень</th>
                  <th className="py-2 pr-3 text-right font-medium">Severity</th>
                  <th className="py-2 pr-3 font-medium">Описание</th>
                  <th className="py-2 text-right font-medium">Трасса</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-slate-100">
                {filtered.map((v, idx) => (
                  <tr key={`${v.rule_id}-${v.case_id}-${idx}`} className="hover:bg-slate-50">
                    <td className="py-2.5 pr-3 font-mono text-slate-800 whitespace-nowrap">
                      {v.rule_id}
                      <div className="font-sans text-[11px] text-slate-500">{v.rule_name}</div>
                    </td>
                    <td className="py-2.5 pr-3 font-mono font-medium text-slate-900 whitespace-nowrap">{v.case_id}</td>
                    <td className="py-2.5 pr-3 text-slate-700 whitespace-nowrap">{v.module_name}</td>
                    <td className={`py-2.5 pr-3 whitespace-nowrap ${sevColor(v.severity_label)}`}>{v.severity_label}</td>
                    <td className="py-2.5 pr-3 text-right font-mono font-semibold tabular-nums text-slate-900">
                      {v.severity_score}
                    </td>
                    <td className="py-2.5 pr-3 text-slate-700 max-w-md">{v.description}</td>
                    <td className="py-2.5 text-right whitespace-nowrap">
                      <button
                        type="button"
                        onClick={() => setSelectedCaseId(v.case_id)}
                        className="text-xs font-medium text-blue-700 hover:underline"
                      >
                        Открыть трассу
                      </button>
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}

        {selectedCase && (
          <div className="mt-6 border-t border-slate-200 pt-5">
            <div className="flex items-center justify-between gap-4">
              <div>
                <h4 className="text-sm font-semibold text-slate-900">
                  Инспектор трассы кейса {selectedCase.case_id}
                </h4>
                <p className="text-xs text-slate-500">
                  Модуль: {selectedCase.module_name} · Событий: {selectedCase.event_count} · Lead Time:{' '}
                  {selectedCase.lead_time_h.toFixed(1)} ч
                </p>
              </div>
              <button
                type="button"
                onClick={() => setSelectedCaseId(null)}
                className="text-xs font-medium text-slate-500 hover:text-slate-900"
              >
                Закрыть
              </button>
            </div>
            <div className="mt-3 overflow-x-auto">
              <table className="w-full text-left text-xs">
                <thead>
                  <tr className="border-b border-slate-200 text-slate-500">
                    <th className="py-1.5 pr-3 font-medium">#</th>
                    <th className="py-1.5 pr-3 font-medium">Время (UTC)</th>
                    <th className="py-1.5 pr-3 font-medium">Активность</th>
                    <th className="py-1.5 pr-3 font-medium">Роль</th>
                    <th className="py-1.5 pr-3 font-medium">Исполнитель</th>
                    <th className="py-1.5 font-medium">Источник</th>
                  </tr>
                </thead>
                <tbody className="divide-y divide-slate-100">
                  {selectedCase.events.map((ev, i) => (
                    <tr key={`${ev.activity}-${ev.ts_iso}-${i}`}>
                      <td className="py-1.5 pr-3 font-mono text-slate-400 tabular-nums">{i + 1}</td>
                      <td className="py-1.5 pr-3 font-mono text-slate-700 tabular-nums">{ev.ts_iso}</td>
                      <td className="py-1.5 pr-3 font-medium text-slate-900">{ev.activity}</td>
                      <td className="py-1.5 pr-3 text-slate-700">{ev.role}</td>
                      <td className="py-1.5 pr-3 font-mono text-slate-700">{ev.actor}</td>
                      <td className="py-1.5 font-mono text-slate-500">{ev.source}</td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          </div>
        )}
      </div>
    </div>
  );
}
