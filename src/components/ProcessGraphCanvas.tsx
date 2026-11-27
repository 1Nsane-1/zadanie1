import { useMemo, useState } from 'react';
import { Copy, Check } from 'lucide-react';
import type { ProcessGraph, ToBeModel } from '../types';

interface Props {
  graph: ProcessGraph;
  toBe: ToBeModel;
}

interface PositionedNode {
  id: string;
  x: number;
  y: number;
  frequency: number;
  avg_duration_hours: number;
  roles: string[];
  modules: string[];
}

const STAGE_LAYOUT: Record<string, { col: number; row: number }> = {
  IssueCreated: { col: 0, row: 1 },
  IssueAssigned: { col: 1, row: 1 },
  CommitPushed: { col: 2, row: 1 },
  ReviewRequested: { col: 3, row: 0 },
  CIPassed: { col: 3, row: 2 },
  ReviewRejected: { col: 4, row: 0 },
  FixApplied: { col: 4, row: 2 },
  ReviewApproved: { col: 5, row: 1 },
  ReleaseTagged: { col: 6, row: 1 },
  Deployed: { col: 7, row: 1 },
  IssueClosed: { col: 8, row: 1 },
};

export function ProcessGraphCanvas({ graph, toBe }: Props) {
  const [mode, setMode] = useState<'as_is' | 'to_be' | 'dot'>('as_is');
  const [selectedNode, setSelectedNode] = useState<string | null>(null);
  const [copied, setCopied] = useState(false);

  const positioned = useMemo(() => {
    const map = new Map<string, PositionedNode>();
    let extraIdx = 0;
    const colSpacing = 148;
    const rowSpacing = 122;

    for (const n of graph.nodes) {
      const preset = STAGE_LAYOUT[n.id];
      const col = preset ? preset.col : 3 + (extraIdx % 4);
      const row = preset ? preset.row : 2.6 + Math.floor(extraIdx++ / 4);
      map.set(n.id, {
        ...n,
        x: 78 + col * colSpacing,
        y: 80 + row * rowSpacing,
      });
    }
    return map;
  }, [graph.nodes]);

  const toBeNodes = useMemo(() => {
    const names = new Set<string>();
    for (const r of toBe.rules) {
      r.sources.forEach((s) => names.add(s));
      r.targets.forEach((t) => names.add(t));
    }
    const map = new Map<string, { id: string; x: number; y: number }>();
    let extra = 0;
    for (const id of names) {
      const preset = STAGE_LAYOUT[id];
      const col = preset ? preset.col : 3 + (extra++ % 4);
      const row = preset ? preset.row : 2.5;
      map.set(id, { id, x: 78 + col * 148, y: 80 + row * 122 });
    }
    return map;
  }, [toBe.rules]);

  const toBeEdges = useMemo(() => {
    const list: { from: string; to: string; kind: string; label: string }[] = [];
    for (const r of toBe.rules) {
      for (const s of r.sources) {
        for (const t of r.targets) {
          list.push({
            from: s,
            to: t,
            kind: r.kind,
            label: r.kind === 'parallel' ? 'parallel' : r.kind === 'join' ? 'join' : r.condition || '',
          });
        }
      }
    }
    return list;
  }, [toBe.rules]);

  const activeNode = selectedNode ? positioned.get(selectedNode) : null;

  const handleCopyDot = () => {
    navigator.clipboard.writeText(graph.dot_source);
    setCopied(true);
    setTimeout(() => setCopied(false), 1800);
  };

  return (
    <div className="space-y-6">
      <div className="flex flex-wrap items-center justify-between gap-4 border-b border-slate-200 pb-4">
        <div>
          <h2 className="text-xl font-semibold text-slate-900">Реконструкция графа процесса</h2>
          <p className="mt-1 text-sm text-slate-600">
            Гибридный эвристический граф As-Is с параллельными ветвями, петлями доработок и альтернативными переходами.
          </p>
        </div>

        <div className="flex items-center gap-1 rounded-lg bg-slate-100 p-1">
          <button
            type="button"
            onClick={() => setMode('as_is')}
            className={`whitespace-nowrap shrink-0 rounded-md px-3 py-1.5 text-xs font-medium transition-colors ${
              mode === 'as_is' ? 'bg-white text-slate-900 shadow-sm' : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            Граф As-Is
          </button>
          <button
            type="button"
            onClick={() => setMode('to_be')}
            className={`whitespace-nowrap shrink-0 rounded-md px-3 py-1.5 text-xs font-medium transition-colors ${
              mode === 'to_be' ? 'bg-white text-slate-900 shadow-sm' : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            Модель To-Be
          </button>
          <button
            type="button"
            onClick={() => setMode('dot')}
            className={`whitespace-nowrap shrink-0 rounded-md px-3 py-1.5 text-xs font-medium transition-colors ${
              mode === 'dot' ? 'bg-white text-slate-900 shadow-sm' : 'text-slate-600 hover:text-slate-900'
            }`}
          >
            Graphviz DOT
          </button>
        </div>
      </div>

      {mode === 'dot' ? (
        <div className="rounded-lg border border-slate-200 bg-white">
          <div className="flex items-center justify-between border-b border-slate-200 px-4 py-3">
            <span className="text-xs font-medium text-slate-600">Сгенерированный исходный код Graphviz DOT</span>
            <button
              type="button"
              onClick={handleCopyDot}
              className="inline-flex items-center gap-1.5 rounded-md border border-slate-200 bg-white px-3 py-1.5 text-xs font-medium text-slate-700 hover:bg-slate-50 whitespace-nowrap shrink-0"
            >
              {copied ? <Check className="h-3.5 w-3.5 text-emerald-600" /> : <Copy className="h-3.5 w-3.5" />}
              {copied ? 'Скопировано' : 'Копировать DOT'}
            </button>
          </div>
          <pre className="max-h-[480px] overflow-auto p-4 font-mono text-xs leading-relaxed text-slate-800">
            {graph.dot_source}
          </pre>
        </div>
      ) : (
        <div className="rounded-lg border border-slate-200 bg-white p-4">
          <div className="mb-3 flex flex-wrap items-center justify-between gap-4 text-xs text-slate-600">
            <div className="flex flex-wrap items-center gap-4">
              <span className="inline-flex items-center gap-1.5">
                <span className="h-0.5 w-5 bg-slate-400" /> Последовательный переход
              </span>
              <span className="inline-flex items-center gap-1.5">
                <span className="h-0.5 w-5 bg-blue-700" /> Параллелизм (a || b)
              </span>
              <span className="inline-flex items-center gap-1.5">
                <span className="h-0.5 w-5 border-t-2 border-dashed border-red-600" /> Возврат / Rework-петля
              </span>
              <span className="inline-flex items-center gap-1.5">
                <span className="h-0.5 w-5 bg-amber-600" /> Альтернатива (XOR)
              </span>
            </div>
            {graph.parallel_pairs.length > 0 && mode === 'as_is' && (
              <span className="font-mono text-slate-700">
                Обнаружен параллелизм: {graph.parallel_pairs.map((p) => `${p[0]} || ${p[1]}`).join(', ')}
              </span>
            )}
          </div>

          <div className="overflow-x-auto rounded border border-slate-100 bg-slate-50/50">
            <svg viewBox="0 0 1360 400" className="min-w-[1040px] w-full h-[380px]">
              <defs>
                <marker id="arrow-seq" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto">
                  <path d="M 0 1 L 10 5 L 0 9 z" fill="#64748B" />
                </marker>
                <marker id="arrow-par" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto">
                  <path d="M 0 1 L 10 5 L 0 9 z" fill="#1D4ED8" />
                </marker>
                <marker id="arrow-rew" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto">
                  <path d="M 0 1 L 10 5 L 0 9 z" fill="#DC2626" />
                </marker>
                <marker id="arrow-alt" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto">
                  <path d="M 0 1 L 10 5 L 0 9 z" fill="#D97706" />
                </marker>
              </defs>

              {mode === 'as_is'
                ? graph.edges.map((e, idx) => {
                    const src = positioned.get(e.from);
                    const dst = positioned.get(e.to);
                    if (!src || !dst) return null;

                    const isSelf = src.id === dst.id;
                    const stroke = e.is_rework_loop
                      ? '#DC2626'
                      : e.is_parallel
                        ? '#1D4ED8'
                        : e.is_alternative
                          ? '#D97706'
                          : '#64748B';
                    const marker = e.is_rework_loop
                      ? 'url(#arrow-rew)'
                      : e.is_parallel
                        ? 'url(#arrow-par)'
                        : e.is_alternative
                          ? 'url(#arrow-alt)'
                          : 'url(#arrow-seq)';

                    if (isSelf) {
                      return (
                        <g key={`${e.from}-${e.to}-${idx}`}>
                          <path
                            d={`M ${src.x - 15} ${src.y - 24} C ${src.x - 30} ${src.y - 68}, ${src.x + 30} ${src.y - 68}, ${src.x + 15} ${src.y - 24}`}
                            fill="none"
                            stroke={stroke}
                            strokeWidth={1.75}
                            strokeDasharray="4 3"
                            markerEnd={marker}
                          />
                          <text x={src.x} y={src.y - 58} textAnchor="middle" className="fill-red-700 font-mono text-[10px]">
                            ×{e.frequency}
                          </text>
                        </g>
                      );
                    }

                    const dx = dst.x - src.x;
                    const dy = dst.y - src.y;
                    const curveOffset = e.is_rework_loop ? -42 : e.is_parallel ? 22 : dx < 0 ? 48 : 0;
                    const mx = (src.x + dst.x) / 2;
                    const my = (src.y + dst.y) / 2 + curveOffset;
                    const pathD = `M ${src.x} ${src.y} Q ${mx} ${my} ${dst.x} ${dst.y}`;

                    return (
                      <g key={`${e.from}-${e.to}-${idx}`}>
                        <path
                          d={pathD}
                          fill="none"
                          stroke={stroke}
                          strokeWidth={Math.min(3.5, 1.3 + e.frequency * 0.16)}
                          strokeDasharray={e.is_rework_loop ? '5 3' : undefined}
                          markerEnd={marker}
                          opacity={selectedNode && selectedNode !== e.from && selectedNode !== e.to ? 0.22 : 0.88}
                        />
                        <text
                          x={mx}
                          y={my - 5}
                          textAnchor="middle"
                          className="fill-slate-700 font-mono text-[10px] font-medium"
                        >
                          {e.frequency}
                        </text>
                      </g>
                    );
                  })
                : toBeEdges.map((e, idx) => {
                    const src = toBeNodes.get(e.from);
                    const dst = toBeNodes.get(e.to);
                    if (!src || !dst) return null;
                    const stroke = e.kind === 'parallel' ? '#1D4ED8' : e.kind === 'branch' ? '#D97706' : '#475569';
                    const marker =
                      e.kind === 'parallel'
                        ? 'url(#arrow-par)'
                        : e.kind === 'branch'
                          ? 'url(#arrow-alt)'
                          : 'url(#arrow-seq)';
                    const mx = (src.x + dst.x) / 2;
                    const my = (src.y + dst.y) / 2 + (e.from === 'FixApplied' ? 35 : 0);
                    return (
                      <g key={`${e.from}-${e.to}-${idx}`}>
                        <path
                          d={`M ${src.x} ${src.y} Q ${mx} ${my} ${dst.x} ${dst.y}`}
                          fill="none"
                          stroke={stroke}
                          strokeWidth={1.8}
                          markerEnd={marker}
                        />
                        {e.label && (
                          <text x={mx} y={my - 6} textAnchor="middle" className="fill-slate-600 font-mono text-[10px]">
                            {e.label}
                          </text>
                        )}
                      </g>
                    );
                  })}

              {mode === 'as_is'
                ? Array.from(positioned.values()).map((n) => {
                    const isSel = selectedNode === n.id;
                    const isRework = n.id === 'ReviewRejected' || n.id === 'FixApplied';
                    return (
                      <g
                        key={n.id}
                        transform={`translate(${n.x - 62}, ${n.y - 24})`}
                        onClick={() => setSelectedNode(isSel ? null : n.id)}
                        className="cursor-pointer"
                      >
                        <rect
                          width={124}
                          height={48}
                          rx={6}
                          fill={isSel ? '#EFF6FF' : '#FFFFFF'}
                          stroke={isSel ? '#1D4ED8' : isRework ? '#FCA5A5' : '#CBD5E1'}
                          strokeWidth={isSel ? 2 : 1.25}
                        />
                        <text x={62} y={20} textAnchor="middle" className="fill-slate-900 font-sans text-[11px] font-semibold">
                          {n.id}
                        </text>
                        <text x={62} y={36} textAnchor="middle" className="fill-slate-500 font-mono text-[10px]">
                          n={n.frequency} · {n.avg_duration_hours.toFixed(1)}ч
                        </text>
                      </g>
                    );
                  })
                : Array.from(toBeNodes.values()).map((n) => (
                    <g key={n.id} transform={`translate(${n.x - 62}, ${n.y - 22})`}>
                      <rect width={124} height={44} rx={6} fill="#FFFFFF" stroke="#94A3B8" strokeWidth={1.25} />
                      <text x={62} y={26} textAnchor="middle" className="fill-slate-900 font-sans text-[11px] font-semibold">
                        {n.id}
                      </text>
                    </g>
                  ))}
            </svg>
          </div>

          {activeNode && mode === 'as_is' && (
            <div className="mt-4 flex flex-wrap items-center justify-between gap-4 border-t border-slate-200 pt-3 text-xs text-slate-700">
              <div>
                <span className="font-semibold text-slate-900">{activeNode.id}</span>
                <span className="mx-2 text-slate-300">·</span>
                <span>Частота: {activeNode.frequency}</span>
                <span className="mx-2 text-slate-300">·</span>
                <span>Средняя длительность до след. шага: {activeNode.avg_duration_hours.toFixed(2)} ч</span>
              </div>
              <div className="font-mono text-slate-600">
                Роли: {activeNode.roles.join(', ')} · Модули: {activeNode.modules.join(', ')}
              </div>
            </div>
          )}
        </div>
      )}
    </div>
  );
}
