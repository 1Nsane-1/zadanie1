import { useState } from 'react';
import { Gauge, Play, CheckCircle2, XCircle } from 'lucide-react';
import type { BenchmarkResult, ProjectId, RunManifest, StoredRunSummary } from '../types';

interface Props {
  project: ProjectId;
  manifest: RunManifest;
  runs: StoredRunSummary[];
  benchmark: BenchmarkResult | null;
  runningBenchmark: boolean;
  onRunBenchmark: () => void;
  onRerunAnalysis: () => void;
}

interface TestItem {
  status: string;
  name: string;
}

export function DataAndRunsView({
  project,
  manifest,
  runs,
  benchmark,
  runningBenchmark,
  onRunBenchmark,
  onRerunAnalysis,
}: Props) {
  const [tests, setTests] = useState<TestItem[] | null>(null);
  const [loadingTests, setLoadingTests] = useState(false);

  const handleRunTests = async () => {
    setLoadingTests(true);
    try {
      const res = await fetch('/api/tests');
      const data = await res.json();
      setTests(data.tests ?? []);
    } finally {
      setLoadingTests(false);
    }
  };

  return (
    <div className="space-y-8">
      <div className="flex flex-wrap items-center justify-between gap-4 border-b border-slate-200 pb-4">
        <div>
          <h2 className="text-xl font-semibold text-slate-900">Данные, SQLite-история запусков и бенчмарк</h2>
          <p className="mt-1 text-sm text-slate-600">
            Фиксация SHA-256 версий входных данных, история прогонов и замер ускорения инкрементального импорта.
          </p>
        </div>

        <button
          type="button"
          onClick={onRerunAnalysis}
          className="inline-flex items-center gap-1.5 rounded-md bg-blue-700 px-4 py-2 text-xs font-medium text-white hover:bg-blue-800 whitespace-nowrap shrink-0"
        >
          <Play className="h-3.5 w-3.5" />
          Повторный инкрементальный запуск
        </button>
      </div>

      {/* Manifest.json card */}
      <div className="rounded-lg border border-slate-200 bg-white p-5">
        <div className="flex flex-wrap items-center justify-between gap-3 border-b border-slate-200 pb-3">
          <h3 className="text-sm font-semibold text-slate-900">Манифест воспроизводимости (manifest.json)</h3>
          <a
            href={`/api/manifest/${project}`}
            target="_blank"
            rel="noreferrer"
            className="text-xs font-medium text-blue-700 hover:underline"
          >
            Скачать manifest.json
          </a>
        </div>

        <div className="mt-4 grid grid-cols-1 gap-4 sm:grid-cols-2 text-xs">
          <div className="space-y-2">
            <div>
              <span className="text-slate-500">Run ID: </span>
              <span className="font-mono text-slate-900">{manifest.run_id}</span>
            </div>
            <div>
              <span className="text-slate-500">Режим импорта: </span>
              <span className="font-medium text-slate-900">
                {manifest.incremental ? 'Инкрементальный (INSERT OR IGNORE)' : 'Первичный полный импорт'}
              </span>
            </div>
            <div>
              <span className="text-slate-500">Вставлено событий / всего в EventLog: </span>
              <span className="font-mono font-semibold tabular-nums text-slate-900">
                +{manifest.inserted_events} / {manifest.total_events}
              </span>
            </div>
            <div>
              <span className="text-slate-500">Компилятор и флаги: </span>
              <span className="font-mono text-slate-700">
                {manifest.compiler_version} ({manifest.cxx_flags})
              </span>
            </div>
          </div>

          <div className="space-y-1.5 font-mono text-[11px] text-slate-700">
            <div className="truncate">
              <span className="text-slate-500">Git HEAD: </span>
              {manifest.git_head_sha} ({manifest.git_commit_count} коммитов)
            </div>
            <div className="truncate">
              <span className="text-slate-500">issues SHA-256: </span>
              {manifest.issues_sha256}
            </div>
            <div className="truncate">
              <span className="text-slate-500">roles SHA-256: </span>
              {manifest.roles_sha256}
            </div>
            <div className="truncate">
              <span className="text-slate-500">modules SHA-256: </span>
              {manifest.modules_sha256}
            </div>
            <div className="truncate">
              <span className="text-slate-500">to-be DSL SHA-256: </span>
              {manifest.dsl_sha256}
            </div>
          </div>
        </div>
      </div>

      {/* Benchmark + Unit Tests */}
      <div className="grid grid-cols-1 gap-6 lg:grid-cols-2">
        <div className="rounded-lg border border-slate-200 bg-white p-5">
          <div className="flex items-center justify-between gap-3 border-b border-slate-200 pb-3">
            <h3 className="text-sm font-semibold text-slate-900">Замер: Полный vs Инкрементальный импорт</h3>
            <button
              type="button"
              disabled={runningBenchmark}
              onClick={onRunBenchmark}
              className="inline-flex items-center gap-1.5 rounded-md border border-slate-200 bg-white px-3 py-1.5 text-xs font-medium text-slate-800 hover:bg-slate-50 disabled:opacity-60 whitespace-nowrap shrink-0"
            >
              <Gauge className="h-3.5 w-3.5" />
              {runningBenchmark ? 'Замер (3 прогона)...' : 'Запустить бенчмарк'}
            </button>
          </div>

          {!benchmark ? (
            <p className="mt-4 text-xs text-slate-500">
              Нажмите «Запустить бенчмарк» для измерения медианы по 3 прогонам через std::chrono::high_resolution_clock.
            </p>
          ) : (
            <div className="mt-4 overflow-x-auto">
              <table className="w-full text-left text-xs">
                <thead>
                  <tr className="border-b border-slate-200 text-slate-500">
                    <th className="py-1.5 font-medium">Режим (медиана {benchmark.runs} прогонов)</th>
                    <th className="py-1.5 text-right font-medium">Время (мс)</th>
                    <th className="py-1.5 text-right font-medium">Вставлено событий</th>
                  </tr>
                </thead>
                <tbody className="divide-y divide-slate-100 font-mono tabular-nums">
                  <tr>
                    <td className="py-2 font-sans text-slate-800">Полный импорт (холодный старт)</td>
                    <td className="py-2 text-right text-slate-900">{benchmark.full_import_median_ms.toFixed(2)} мс</td>
                    <td className="py-2 text-right text-slate-700">{benchmark.full_events_inserted}</td>
                  </tr>
                  <tr>
                    <td className="py-2 font-sans text-slate-800">Инкрементальный (повторный запуск)</td>
                    <td className="py-2 text-right font-semibold text-emerald-700">
                      {benchmark.incremental_import_median_ms.toFixed(2)} мс
                    </td>
                    <td className="py-2 text-right text-slate-700">{benchmark.incremental_events_inserted}</td>
                  </tr>
                  <tr>
                    <td className="py-2 font-sans font-medium text-slate-900">Ускорение</td>
                    <td className="py-2 text-right font-semibold text-blue-700" colSpan={2}>
                      ×{benchmark.speedup_factor.toFixed(2)}
                    </td>
                  </tr>
                </tbody>
              </table>
            </div>
          )}
        </div>

        <div className="rounded-lg border border-slate-200 bg-white p-5">
          <div className="flex items-center justify-between gap-3 border-b border-slate-200 pb-3">
            <h3 className="text-sm font-semibold text-slate-900">Набор тестов C++20 (Unit + Integration)</h3>
            <button
              type="button"
              disabled={loadingTests}
              onClick={handleRunTests}
              className="rounded-md border border-slate-200 bg-white px-3 py-1.5 text-xs font-medium text-slate-800 hover:bg-slate-50 disabled:opacity-60 whitespace-nowrap shrink-0"
            >
              {loadingTests ? 'Выполнение...' : 'Запустить тесты (34)'}
            </button>
          </div>

          {!tests ? (
            <p className="mt-4 text-xs text-slate-500">
              Вызовите бинарный тестовый раннер processweaver_tests для проверки парсера DSL, правил соответствия и SQLite-дедупликации.
            </p>
          ) : (
            <div className="mt-3 max-h-56 overflow-y-auto space-y-1 font-mono text-[11px]">
              {tests.map((t) => (
                <div key={t.name} className="flex items-center justify-between py-0.5 border-b border-slate-50">
                  <span className="truncate text-slate-800">{t.name}</span>
                  <span className={`inline-flex items-center gap-1 shrink-0 ${t.status === 'PASS' ? 'text-emerald-700' : 'text-red-700'}`}>
                    {t.status === 'PASS' ? <CheckCircle2 className="h-3 w-3" /> : <XCircle className="h-3 w-3" />}
                    {t.status}
                  </span>
                </div>
              ))}
            </div>
          )}
        </div>
      </div>

      {/* SQLite Run History */}
      <div className="rounded-lg border border-slate-200 bg-white p-5">
        <h3 className="text-sm font-semibold text-slate-900">История запусков анализа в SQLite (таблица runs)</h3>
        <div className="mt-3 overflow-x-auto">
          <table className="w-full text-left text-xs">
            <thead>
              <tr className="border-b border-slate-200 text-slate-500">
                <th className="py-2 pr-3 font-medium">Run ID</th>
                <th className="py-2 pr-3 font-medium">Проект</th>
                <th className="py-2 pr-3 font-medium">Время (UTC)</th>
                <th className="py-2 pr-3 font-medium">Git HEAD</th>
                <th className="py-2 pr-3 text-right font-medium">Всего</th>
                <th className="py-2 pr-3 text-right font-medium">Добавлено</th>
                <th className="py-2 text-right font-medium">Режим</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-slate-100 font-mono tabular-nums">
              {runs.map((r) => (
                <tr key={r.run_id} className="hover:bg-slate-50">
                  <td className="py-2 pr-3 text-slate-900">{r.run_id}</td>
                  <td className="py-2 pr-3 font-sans text-slate-700">{r.project_id}</td>
                  <td className="py-2 pr-3 text-slate-600">{r.started_at}</td>
                  <td className="py-2 pr-3 text-slate-600">{r.git_head_sha.slice(0, 10)}</td>
                  <td className="py-2 pr-3 text-right text-slate-800">{r.total_events}</td>
                  <td className="py-2 pr-3 text-right text-slate-800">+{r.inserted_events}</td>
                  <td className="py-2 text-right font-sans text-slate-600">
                    {r.incremental ? 'Инкрементальный' : 'Полный'}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </div>
    </div>
  );
}
