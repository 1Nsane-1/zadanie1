import { useCallback, useEffect, useState } from 'react';
import {
  Activity,
  BarChart3,
  Database,
  FileText,
  GitBranch,
  RefreshCw,
  ShieldAlert,
} from 'lucide-react';
import { DataAndRunsView } from './components/DataAndRunsView';
import { DocsAndReportView } from './components/DocsAndReportView';
import { DslAndViolationsView } from './components/DslAndViolationsView';
import { MetricsAndKpiView } from './components/MetricsAndKpiView';
import { ProcessGraphCanvas } from './components/ProcessGraphCanvas';
import { SimulationsAndPlanView } from './components/SimulationsAndPlanView';
import type { AnalysisOutput, BenchmarkResult, ProjectId, StoredRunSummary } from './types';

type SectionId = 'graph' | 'metrics' | 'conformance' | 'simulations' | 'runs' | 'docs';

const NAV_ITEMS: { id: SectionId; label: string; icon: typeof GitBranch }[] = [
  { id: 'graph', label: 'Граф процесса', icon: GitBranch },
  { id: 'metrics', label: 'Метрики и KPI', icon: BarChart3 },
  { id: 'conformance', label: 'DSL и нарушения', icon: ShieldAlert },
  { id: 'simulations', label: 'Симуляции и план', icon: Activity },
  { id: 'runs', label: 'Данные и запуски', icon: Database },
  { id: 'docs', label: 'Артефакты и отчёт', icon: FileText },
];

export default function App() {
  const [project, setProject] = useState<ProjectId>('stable_core');
  const [section, setSection] = useState<SectionId>('graph');
  const [analysis, setAnalysis] = useState<AnalysisOutput | null>(null);
  const [runs, setRuns] = useState<StoredRunSummary[]>([]);
  const [comparison, setComparison] = useState<{ stable_core: AnalysisOutput; rapid_edge: AnalysisOutput } | null>(null);
  const [benchmark, setBenchmark] = useState<BenchmarkResult | null>(null);
  const [dslText, setDslText] = useState<string>('');
  const [dslStatus, setDslStatus] = useState<{ ok: boolean; message: string } | null>(null);

  const [loading, setLoading] = useState<boolean>(true);
  const [error, setError] = useState<string | null>(null);
  const [applyingDsl, setApplyingDsl] = useState<boolean>(false);
  const [loadingComparison, setLoadingComparison] = useState<boolean>(false);
  const [runningBenchmark, setRunningBenchmark] = useState<boolean>(false);

  const fetchRuns = useCallback(async () => {
    try {
      const res = await fetch('/api/runs');
      if (res.ok) {
        setRuns(await res.json());
      }
    } catch {
      // Ignore transient errors
    }
  }, []);

  const loadAnalysis = useCallback(
    async (proj: ProjectId) => {
      setLoading(true);
      setError(null);
      try {
        const res = await fetch(`/api/analyze?project=${proj}`);
        if (!res.ok) {
          const errBody = await res.json().catch(() => ({}));
          throw new Error(errBody.error || `Ошибка анализа (${res.status})`);
        }
        const data: AnalysisOutput = await res.json();
        setAnalysis(data);
        await fetchRuns();
      } catch (e: unknown) {
        setError(e instanceof Error ? e.message : 'Неизвестная ошибка анализа');
      } finally {
        setLoading(false);
      }
    },
    [fetchRuns],
  );

  const loadComparison = useCallback(async () => {
    setLoadingComparison(true);
    try {
      const res = await fetch('/api/compare');
      if (res.ok) {
        setComparison(await res.json());
      }
    } finally {
      setLoadingComparison(false);
    }
  }, []);

  const handleRunBenchmark = useCallback(async () => {
    setRunningBenchmark(true);
    try {
      const res = await fetch(`/api/benchmark?project=${project}`);
      if (res.ok) {
        setBenchmark(await res.json());
      }
    } finally {
      setRunningBenchmark(false);
    }
  }, [project]);

  const handleApplyCustomDsl = useCallback(
    async (dsl: string) => {
      setApplyingDsl(true);
      setDslStatus(null);
      try {
        const res = await fetch('/api/analyze/custom', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ project, dsl }),
        });
        const data = await res.json();
        if (!res.ok) {
          const loc = data.line ? `строка ${data.line}, столбец ${data.column}: ` : '';
          setDslStatus({ ok: false, message: `${loc}${data.error || 'Синтаксическая ошибка DSL'}` });
          return;
        }
        setAnalysis(data);
        setDslStatus({
          ok: true,
          message: `Модель "${data.to_be_model.name}" v${data.to_be_model.version} успешно разобрана и применена.`,
        });
        await fetchRuns();
      } catch (e: unknown) {
        setDslStatus({ ok: false, message: e instanceof Error ? e.message : 'Ошибка валидации DSL' });
      } finally {
        setApplyingDsl(false);
      }
    },
    [project, fetchRuns],
  );

  useEffect(() => {
    fetch('/api/configs')
      .then((r) => r.json())
      .then((d) => {
        if (d.dsl) setDslText(d.dsl);
      })
      .catch(() => {});
  }, []);

  useEffect(() => {
    loadAnalysis(project);
  }, [project, loadAnalysis]);

  useEffect(() => {
    if (section === 'simulations' && !comparison) {
      loadComparison();
    }
  }, [section, comparison, loadComparison]);

  const activeNav = NAV_ITEMS.find((n) => n.id === section);

  return (
    <div className="min-h-screen bg-[#F8FAFC] text-slate-900 flex flex-col lg:flex-row">
      {/* Sidebar */}
      <aside className="w-full lg:w-64 lg:shrink-0 border-b lg:border-b-0 lg:border-r border-slate-200 bg-white">
        <div className="flex h-14 items-center border-b border-slate-200 px-5">
          <span className="font-display text-lg font-bold tracking-tight text-slate-900 whitespace-nowrap shrink-0">
            ProcessWeaver
          </span>
        </div>

        <nav className="flex overflow-x-auto lg:flex-col gap-1 p-3">
          {NAV_ITEMS.map((item) => {
            const Icon = item.icon;
            const active = section === item.id;
            return (
              <button
                key={item.id}
                type="button"
                onClick={() => setSection(item.id)}
                className={`flex items-center gap-2.5 rounded-md px-3 py-2 text-left text-sm font-medium transition-colors whitespace-nowrap shrink-0 ${
                  active
                    ? 'bg-blue-50 text-blue-800'
                    : 'text-slate-600 hover:bg-slate-50 hover:text-slate-900'
                }`}
              >
                <Icon className={`h-4 w-4 shrink-0 ${active ? 'text-blue-700' : 'text-slate-400'}`} />
                <span>{item.label}</span>
              </button>
            );
          })}
        </nav>

        {analysis && (
          <div className="hidden lg:block border-t border-slate-200 p-4 text-xs text-slate-600 space-y-1.5">
            <div className="font-medium text-slate-800">Текущий набор данных</div>
            <div className="font-mono text-[11px] text-slate-500 truncate">
              HEAD: {analysis.manifest.git_head_sha.slice(0, 10)}
            </div>
            <div className="tabular-nums text-slate-500">
              {analysis.metrics.total_cases} кейсов · {analysis.metrics.total_events} событий
            </div>
            <div className="tabular-nums text-slate-500">
              Нарушений: {analysis.conformance.violations.length}
            </div>
          </div>
        )}
      </aside>

      {/* Main Content */}
      <div className="flex-1 flex flex-col min-w-0">
        {/* Top Header */}
        <header className="flex flex-wrap items-center justify-between gap-4 border-b border-slate-200 bg-white px-6 py-3 min-h-[56px]">
          <div className="text-xs text-slate-500 flex items-center gap-2 whitespace-nowrap">
            <span>Проекты</span>
            <span aria-hidden="true">/</span>
            <span className="font-medium text-slate-900">
              {project === 'stable_core' ? 'StableCore (Billing)' : 'RapidEdge (IoT Gateway)'}
            </span>
            <span aria-hidden="true">/</span>
            <span className="text-slate-700">{activeNav?.label}</span>
          </div>

          <div className="flex items-center gap-3 shrink-0">
            <div className="flex items-center gap-1 rounded-lg bg-slate-100 p-1">
              <button
                type="button"
                onClick={() => setProject('stable_core')}
                className={`whitespace-nowrap shrink-0 rounded-md px-3 py-1 text-xs font-medium transition-colors ${
                  project === 'stable_core'
                    ? 'bg-white text-slate-900 shadow-sm'
                    : 'text-slate-600 hover:text-slate-900'
                }`}
              >
                StableCore
              </button>
              <button
                type="button"
                onClick={() => setProject('rapid_edge')}
                className={`whitespace-nowrap shrink-0 rounded-md px-3 py-1 text-xs font-medium transition-colors ${
                  project === 'rapid_edge'
                    ? 'bg-white text-slate-900 shadow-sm'
                    : 'text-slate-600 hover:text-slate-900'
                }`}
              >
                RapidEdge
              </button>
            </div>

            <button
              type="button"
              disabled={loading}
              onClick={() => loadAnalysis(project)}
              className="inline-flex items-center gap-1.5 rounded-md bg-blue-700 px-3.5 py-1.5 text-xs font-medium text-white hover:bg-blue-800 disabled:opacity-60 whitespace-nowrap shrink-0"
            >
              <RefreshCw className={`h-3.5 w-3.5 ${loading ? 'animate-spin' : ''}`} />
              Запустить анализ
            </button>
          </div>
        </header>

        {/* Viewport */}
        <main className="flex-1 p-6 lg:p-8 max-w-[1280px] w-full">
          {error ? (
            <div className="rounded-lg border border-red-200 bg-white p-6">
              <h3 className="text-sm font-semibold text-red-800">Ошибка выполнения C++20 ядра</h3>
              <p className="mt-1 font-mono text-xs text-red-700">{error}</p>
              <button
                type="button"
                onClick={() => loadAnalysis(project)}
                className="mt-4 rounded-md bg-blue-700 px-3 py-1.5 text-xs font-medium text-white hover:bg-blue-800"
              >
                Повторить запуск
              </button>
            </div>
          ) : loading && !analysis ? (
            <div className="space-y-4">
              <div className="h-8 w-64 rounded bg-slate-200 animate-pulse" />
              <div className="h-72 w-full rounded-lg border border-slate-200 bg-white animate-pulse" />
            </div>
          ) : analysis ? (
            <>
              {section === 'graph' && (
                <ProcessGraphCanvas graph={analysis.as_is_graph} toBe={analysis.to_be_model} />
              )}
              {section === 'metrics' && (
                <MetricsAndKpiView metrics={analysis.metrics} conformance={analysis.conformance} />
              )}
              {section === 'conformance' && (
                <DslAndViolationsView
                  conformance={analysis.conformance}
                  cases={analysis.cases}
                  dslText={dslText}
                  onDslChange={setDslText}
                  onApplyCustomDsl={handleApplyCustomDsl}
                  dslStatus={dslStatus}
                  applyingDsl={applyingDsl}
                />
              )}
              {section === 'simulations' && (
                <SimulationsAndPlanView
                  simulations={analysis.simulations}
                  improvements={analysis.improvements}
                  comparison={comparison}
                  loadingComparison={loadingComparison}
                  onLoadComparison={loadComparison}
                />
              )}
              {section === 'runs' && (
                <DataAndRunsView
                  project={project}
                  manifest={analysis.manifest}
                  runs={runs}
                  benchmark={benchmark}
                  runningBenchmark={runningBenchmark}
                  onRunBenchmark={handleRunBenchmark}
                  onRerunAnalysis={() => loadAnalysis(project)}
                />
              )}
              {section === 'docs' && <DocsAndReportView project={project} />}
            </>
          ) : null}
        </main>
      </div>
    </div>
  );
}
