# Модель данных и схема БД SQLite (ER-диаграмма)

База данных располагается в профиле пользователя (`~/.local/share/ProcessWeaver/processweaver.db` на Linux или `%APPDATA%/ProcessWeaver/processweaver.db` на Windows) и работает в режиме журналирования `WAL` (`PRAGMA journal_mode=WAL`).

## 1. ER-диаграмма

```mermaid
erDiagram
  SOURCES {
    TEXT project_id PK
    TEXT last_commit_sha
    TEXT last_issue_updated_at
    TEXT updated_at
  }

  RUNS {
    INTEGER id PK
    TEXT run_id UK
    TEXT project_id FK
    TEXT started_at
    TEXT git_head_sha
    TEXT issues_sha256
    TEXT dsl_sha256
    INTEGER total_events
    INTEGER inserted_events
    INTEGER incremental
  }

  EVENTS {
    INTEGER id PK
    TEXT project_id
    TEXT run_id FK
    TEXT case_id
    TEXT activity
    TEXT role
    TEXT actor
    TEXT module_name
    TEXT source
    INTEGER ts_epoch
    TEXT ts_iso
    TEXT payload_json
    INTEGER dedup_hash
  }

  SOURCES ||--o{ RUNS : tracks
  RUNS ||--o{ EVENTS : produces
```

## 2. Индексы дедупликации и версионирования
- `idx_events_dedup`: `CREATE UNIQUE INDEX IF NOT EXISTS idx_events_dedup ON events(project_id, dedup_hash);` — гарантирует идемпотентность инкрементальной вставки через `INSERT OR IGNORE`.
- `idx_events_case`: `CREATE INDEX IF NOT EXISTS idx_events_case ON events(project_id, case_id, ts_epoch);` — ускоряет группировку трасс по `case_id` в хронологическом порядке.
- `sources(project_id)`: хранит инкрементальный курсор `last_commit_sha` и `last_issue_updated_at` для пропуска повторного парсинга неизменённых артефактов.
