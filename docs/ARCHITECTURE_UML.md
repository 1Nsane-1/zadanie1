# Архитектура и UML-диаграммы системы ProcessWeaver

## 1. Компонентная диаграмма (C4 Container / Component)

```mermaid
flowchart TB
  UI["Веб-интерфейс ProcessWeaver<br/>(React 19 + TypeScript + SVG)"] -->|HTTP /api/*| API["Локальный REST-слой<br/>(Express / server.ts)"]
  API -->|spawn / JSON| CLI["Ядро ProcessWeaver (C++20)<br/>processweaver_cli"]

  subgraph Core["C++20 Analytical Core (include/pw/*)"]
    Engine["ProcessWeaverEngine<br/>(std::jthread + std::stop_token + ProgressQueue)"]
    GitImp["GitImporter<br/>(PipeHandle RAII + git log)"]
    IssImp["IssueImporter<br/>(JsonParser + CsvReader)"]
    Store["EventStore<br/>(SqliteDb / SqliteStmt / SqliteTx RAII)"]
    Miner["ProcessMiner<br/>(Heuristic DFG + RTI/RQS + DOT)"]
    Dsl["DslParser<br/>(Lexer + Recursive Descent)"]
    Conf["ConformanceChecker<br/>(Token Replay + 9 Rules)"]
    Sim["DiscreteSimulator<br/>(std::priority_queue + mt19937_64)"]
  end

  CLI --> Engine
  Engine --> GitImp
  Engine --> IssImp
  Engine --> Store
  Engine --> Miner
  Engine --> Dsl
  Engine --> Conf
  Engine --> Sim
  Store -->|SQLite WAL| DB[("~/.local/share/ProcessWeaver/processweaver.db")]
```

## 2. Диаграмма классов ядра (с указанием RAII-обёрток)

```mermaid
classDiagram
  class Result~T~ {
    -variant~T, Error~ storage_
    +has_value() bool
    +value() T
    +error() Error
  }

  class SqliteDb {
    -sqlite3* db_
    +open(path) Result~SqliteDb~
    +exec(sql) Result~void~
    +prepare(sql) Result~SqliteStmt~
    +~SqliteDb()
  }

  class SqliteStmt {
    -sqlite3_stmt* stmt_
    +bind_text(idx, val)
    +step() int
    +~SqliteStmt()
  }

  class SqliteTx {
    -const SqliteDb& db_
    -bool active_
    -bool committed_
    +begin_immediate() Result~void~
    +commit() Result~void~
    +~SqliteTx()
  }

  class PipeHandle {
    -FILE* pipe_
    +is_open() bool
    +close() int
    +~PipeHandle()
  }

  class EventStore {
    -SqliteDb db_
    +get_checkpoint(project_id) Result~SourceCheckpoint~
    +insert_events_incremental(...) Result~int~
    +load_events(project_id) Result~EventLog~
  }

  class Rule {
    <<abstract>>
    +id()* string
    +check(log, model, tobe, modules)* vector~Violation~
  }

  class NoSelfApprovalRule
  class ReviewWaitSlaRule
  class SkippedReviewRule

  EventStore *-- SqliteDb
  SqliteDb ..> SqliteStmt : creates
  SqliteTx o-- SqliteDb : guards
  Rule <|-- NoSelfApprovalRule
  Rule <|-- ReviewWaitSlaRule
  Rule <|-- SkippedReviewRule
```

## 3. Диаграмма последовательности: «Загрузка → Анализ → Отчёт»

```mermaid
sequenceDiagram
  actor User as Инженер / Преподаватель
  participant UI as Web UI
  participant Engine as ProcessWeaverEngine (jthread)
  participant Importers as GitImporter & IssueImporter
  participant Store as EventStore (SQLite)
  participant Analytics as Miner & Conformance & DES

  User->>UI: Выбор проекта и запуск анализа
  UI->>Engine: analyze_async(ProjectInputs, ProgressQueue)
  Engine->>Store: get_checkpoint(project_id)
  Store-->>Engine: last_commit_sha, last_issue_updated_at
  Engine->>Importers: import_repo(since_sha, stop_token) & import_json()
  Importers-->>Engine: new_events + SHA-256 хэши
  Engine->>Store: BEGIN IMMEDIATE + INSERT OR IGNORE (dedup_hash) + COMMIT
  Store-->>Engine: inserted_events count
  Engine->>Store: load_events(project_id)
  Store-->>Engine: Полный EventLog
  Engine->>Analytics: discover(As-Is) -> parse(To-Be DSL) -> check(9 Rules) -> DES(What-If)
  Analytics-->>Engine: ProcessGraph, Metrics, Violations, Simulations
  Engine-->>UI: AnalysisOutput + RunManifest (manifest.json)
  User->>UI: Экспорт HTML/PDF отчёта
```
