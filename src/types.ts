export type ProjectId = 'stable_core' | 'rapid_edge';

export interface RunManifest {
  run_id: string;
  project_id: string;
  timestamp_utc: string;
  compiler_version: string;
  cxx_flags: string;
  git_head_sha: string;
  git_commit_count: number;
  issues_sha256: string;
  roles_sha256: string;
  modules_sha256: string;
  dsl_sha256: string;
  total_events: number;
  inserted_events: number;
  incremental: boolean;
}

export interface RoleWorkload {
  role: string;
  event_count: number;
  unique_actors: number;
  share_pct: number;
}

export interface ModuleMetric {
  module_name: string;
  domain: string;
  critical: boolean;
  case_count: number;
  event_count: number;
  avg_lead_time_h: number;
  rework_rate_pct: number;
  violation_count: number;
}

export interface ProcessMetrics {
  total_cases: number;
  total_events: number;
  avg_lead_time_h: number;
  median_lead_time_h: number;
  avg_cycle_time_h: number;
  avg_review_wait_h: number;
  p90_review_wait_h: number;
  rework_rate_pct: number;
  skipped_stage_rate_pct: number;
  avg_wip: number;
  rework_turbulence_index: number;
  review_queue_skewness: number;
  role_workloads: RoleWorkload[];
  module_metrics: ModuleMetric[];
}

export interface ProcessNode {
  id: string;
  frequency: number;
  avg_duration_hours: number;
  roles: string[];
  modules: string[];
}

export interface ProcessEdge {
  from: string;
  to: string;
  frequency: number;
  dependency_score: number;
  is_parallel: boolean;
  is_rework_loop: boolean;
  is_alternative: boolean;
  avg_transition_hours: number;
}

export interface ProcessGraph {
  dot_source: string;
  nodes: ProcessNode[];
  edges: ProcessEdge[];
  parallel_pairs: [string, string][];
}

export interface ToBeRule {
  kind: 'stage' | 'parallel' | 'branch' | 'join';
  sources: string[];
  targets: string[];
  condition: string;
}

export interface ToBeModel {
  name: string;
  version: string;
  sla: {
    default_review_wait_h: number;
    critical_module_review_h: number;
    max_lead_time_h: number;
    max_assignment_idle_h: number;
    max_rework_cycles: number;
  };
  rules: ToBeRule[];
}

export interface Violation {
  rule_id: string;
  rule_name: string;
  category: 'time' | 'role' | 'structural';
  case_id: string;
  module_name: string;
  severity_label: 'Critical' | 'High' | 'Medium' | 'Low';
  severity_score: number;
  description: string;
  trace_excerpt: string;
}

export interface ConformanceReport {
  fitness_score: number;
  compliant_cases: number;
  total_cases: number;
  missing_steps_count: number;
  unexpected_steps_count: number;
  out_of_order_count: number;
  rework_loop_count: number;
  violations: Violation[];
}

export interface CaseEvent {
  activity: string;
  role: string;
  actor: string;
  ts_iso: string;
  source: string;
}

export interface CaseTrace {
  case_id: string;
  module_name: string;
  event_count: number;
  lead_time_h: number;
  events: CaseEvent[];
}

export interface SimulationResult {
  scenario_id: string;
  title: string;
  seed: number;
  baseline_lead_time_h: number;
  simulated_lead_time_h: number;
  baseline_review_wait_h: number;
  simulated_review_wait_h: number;
  baseline_queue_len: number;
  simulated_queue_len: number;
  baseline_risk_score: number;
  simulated_risk_score: number;
  summary: string;
}

export interface ImprovementAction {
  id: string;
  title: string;
  target_area: string;
  expected_effect: string;
  implementation_cost: string;
  adoption_risk: string;
  priority_rank: number;
}

export interface AnalysisOutput {
  manifest: RunManifest;
  metrics: ProcessMetrics;
  as_is_graph: ProcessGraph;
  to_be_model: ToBeModel;
  conformance: ConformanceReport;
  cases: CaseTrace[];
  simulations: SimulationResult[];
  improvements: ImprovementAction[];
}

export interface StoredRunSummary {
  run_id: string;
  project_id: string;
  started_at: string;
  git_head_sha: string;
  total_events: number;
  inserted_events: number;
  incremental: boolean;
}

export interface BenchmarkResult {
  project_id: string;
  runs: number;
  full_import_median_ms: number;
  incremental_import_median_ms: number;
  speedup_factor: number;
  full_events_inserted: number;
  incremental_events_inserted: number;
}
