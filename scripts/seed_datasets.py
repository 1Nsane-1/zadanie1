#!/usr/bin/env python3
"""
Deterministic dataset generator for ProcessWeaver (Group 122ISP).
Creates two real local Git repositories:
  1. data/repos/stable_core  ("устойчивый" проект: Billing & Auth Core)
  2. data/repos/rapid_edge   ("хаотичный" проект: IoT Telemetry Gateway)
And corresponding JSON/CSV issue exports + test fixture repository.
"""

import csv
import json
import os
import shutil
import subprocess
from datetime import datetime, timedelta, timezone
from pathlib import Path

BASE_DIR = Path(__file__).resolve().parent.parent
REPOS_DIR = BASE_DIR / "data" / "repos"
ISSUES_DIR = BASE_DIR / "data" / "issues"
FIXTURE_DIR = BASE_DIR / "cpp" / "tests" / "fixtures"

TZ = timezone(timedelta(hours=3))


def run_git(repo: Path, args: list[str], env_extra: dict[str, str] | None = None) -> str:
    env = os.environ.copy()
    if env_extra:
        env.update(env_extra)
    res = subprocess.run(
        ["git", *args],
        cwd=str(repo),
        env=env,
        capture_output=True,
        text=True,
        check=True,
    )
    return res.stdout.strip()


def init_repo(repo_path: Path) -> None:
    if repo_path.exists():
        shutil.rmtree(repo_path)
    repo_path.mkdir(parents=True, exist_ok=True)
    run_git(repo_path, ["init", "-b", "main"])
    run_git(repo_path, ["config", "user.name", "ProcessWeaver Seed"])
    run_git(repo_path, ["config", "user.email", "seed@processweaver.local"])


def commit_file(
    repo: Path,
    rel_path: str,
    content: str,
    message: str,
    author_name: str,
    author_email: str,
    ts: datetime,
) -> str:
    full = repo / rel_path
    full.parent.mkdir(parents=True, exist_ok=True)
    full.write_text(content, encoding="utf-8")
    run_git(repo, ["add", rel_path])
    iso = ts.astimezone(TZ).isoformat()
    run_git(
        repo,
        ["commit", "-m", message, "--author", f"{author_name} <{author_email}>"],
        env_extra={"GIT_AUTHOR_DATE": iso, "GIT_COMMITTER_DATE": iso},
    )
    return run_git(repo, ["rev-parse", "HEAD"])


def write_issues(prefix: str, issues: list[dict], out_dir: Path) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    json_path = out_dir / f"{prefix}_issues.json"
    json_path.write_text(
        json.dumps({"project": prefix, "exported_at": "2026-01-17T10:00:00+03:00", "issues": issues}, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )

    csv_path = out_dir / f"{prefix}_issues.csv"
    with open(csv_path, "w", encoding="utf-8-sig", newline="") as f:
        writer = csv.writer(f, quoting=csv.QUOTE_ALL)
        writer.writerow(["case_id", "title", "module", "priority", "author", "reviewer", "created_at", "updated_at", "labels", "transitions_json"])
        for it in issues:
            writer.writerow([
                it["case_id"],
                it["title"],
                it["module"],
                it["priority"],
                it["author"],
                it.get("reviewer", ""),
                it["created_at"],
                it["updated_at"],
                ",".join(it.get("labels", [])),
                json.dumps(it["transitions"], ensure_ascii=False),
            ])


def build_stable_core() -> None:
    repo = REPOS_DIR / "stable_core"
    init_repo(repo)
    base_ts = datetime(2026, 1, 2, 9, 0, tzinfo=TZ)

    commit_file(
        repo,
        "README.md",
        "# StableCore Billing Engine\nDeterministic double-entry ledger core.\n",
        "chore: initial repository scaffold",
        "m.kuznetsova",
        "m.kuznetsova@stablecore.local",
        base_ts,
    )

    cases = [
        ("SC-101", "Инициализация таблицы проводок", "src/ledger/journal.cpp", "a.volkov", "e.morozova", 0, False, False),
        ("SC-102", "Валидация JWT-токенов сессии", "src/auth/jwt_guard.cpp", "d.sokolov", "v.smirnov", 1, False, False),
        ("SC-103", "Идемпотентный ключ списания", "src/ledger/idempotency.cpp", "a.volkov", "e.morozova", 2, True, False),
        ("SC-104", "Маршрутизатор REST-шлюза v1", "src/api/router.cpp", "n.orlov", "v.smirnov", 3, False, False),
        ("SC-105", "Юнит-тесты сверки баланса", "tests/ledger_balance_test.cpp", "a.volkov", "e.morozova", 4, False, False),
        ("SC-106", "Ротация ключей подписи", "src/auth/key_rotation.cpp", "d.sokolov", "e.morozova", 5, True, True),
        ("SC-107", "Ограничитель частоты запросов", "src/api/rate_limiter.cpp", "n.orlov", "v.smirnov", 6, False, False),
        ("SC-108", "Агрегация закрытия операционного дня", "src/ledger/eod_close.cpp", "a.volkov", "v.smirnov", 7, False, False),
        ("SC-109", "Тесты ролевой модели доступа", "tests/auth_rbac_test.cpp", "d.sokolov", "e.morozova", 8, False, False),
        ("SC-110", "Экспорт реестра транзакций", "src/api/export_csv.cpp", "n.orlov", "e.morozova", 9, False, False),
    ]

    issues = []
    for idx, (cid, title, fpath, dev, rev, day_off, has_rework, slow_review) in enumerate(cases):
        t0 = base_ts + timedelta(days=day_off, hours=1)
        t_assign = t0 + timedelta(hours=2)
        t_commit = t_assign + timedelta(hours=6)
        t_rev_req = t_commit + timedelta(minutes=25)
        t_ci = t_commit + timedelta(minutes=40)

        branch = f"feat/{cid.lower()}"
        run_git(repo, ["checkout", "-b", branch])
        commit_file(
            repo,
            fpath,
            f"// {cid}: {title}\n#include <cstdint>\nnamespace sc {{ int module_v{idx}() {{ return {idx + 1}; }} }}\n",
            f"feat({cid}): {title}",
            dev,
            f"{dev}@stablecore.local",
            t_commit,
        )

        transitions = [
            {"activity": "IssueCreated", "actor": "o.ivanova", "ts": t0.isoformat()},
            {"activity": "IssueAssigned", "actor": "o.ivanova", "ts": t_assign.isoformat()},
            {"activity": "CommitPushed", "actor": dev, "ts": t_commit.isoformat()},
            {"activity": "ReviewRequested", "actor": rev, "ts": t_rev_req.isoformat()},
            {"activity": "CIPassed", "actor": "m.kuznetsova", "ts": t_ci.isoformat()},
        ]

        cur_t = max(t_rev_req, t_ci)
        if has_rework:
            t_rej = cur_t + timedelta(hours=3)
            t_fix = t_rej + timedelta(hours=4)
            t_rereq = t_fix + timedelta(minutes=20)
            commit_file(
                repo,
                fpath,
                f"// {cid}: {title} (rework fix)\n#include <cstdint>\nnamespace sc {{ int module_v{idx}() {{ return {idx + 101}; }} }}\n",
                f"fix({cid}): address review remarks",
                dev,
                f"{dev}@stablecore.local",
                t_fix,
            )
            transitions.extend([
                {"activity": "ReviewRejected", "actor": rev, "ts": t_rej.isoformat()},
                {"activity": "FixApplied", "actor": dev, "ts": t_fix.isoformat()},
                {"activity": "ReviewRequested", "actor": rev, "ts": t_rereq.isoformat()},
            ])
            cur_t = t_rereq

        rev_wait = timedelta(hours=14) if slow_review else timedelta(hours=3, minutes=30)
        t_app = cur_t + rev_wait
        t_tag = t_app + timedelta(hours=2)
        t_dep = t_tag + timedelta(hours=1, minutes=15)
        t_close = t_dep + timedelta(hours=1)

        run_git(repo, ["checkout", "main"])
        iso_merge = t_app.astimezone(TZ).isoformat()
        run_git(
            repo,
            ["merge", "--no-ff", branch, "-m", f"merge({cid}): integrate {branch}"],
            env_extra={"GIT_AUTHOR_DATE": iso_merge, "GIT_COMMITTER_DATE": iso_merge},
        )
        if idx in (2, 6, 9):
            tag_name = f"v1.{idx // 3}.0"
            iso_tag = t_tag.astimezone(TZ).isoformat()
            run_git(
                repo,
                ["tag", "-a", tag_name, "-m", f"Release {tag_name} ({cid})"],
                env_extra={"GIT_AUTHOR_DATE": iso_tag, "GIT_COMMITTER_DATE": iso_tag},
            )

        transitions.extend([
            {"activity": "ReviewApproved", "actor": rev, "ts": t_app.isoformat()},
            {"activity": "ReleaseTagged", "actor": "m.kuznetsova", "ts": t_tag.isoformat()},
            {"activity": "Deployed", "actor": "m.kuznetsova", "ts": t_dep.isoformat()},
            {"activity": "IssueClosed", "actor": "o.ivanova", "ts": t_close.isoformat()},
        ])

        issues.append({
            "case_id": cid,
            "title": title,
            "module": "BillingLedger" if "ledger" in fpath else ("AuthSecurity" if "auth" in fpath else ("TestSuite" if "tests" in fpath else "ApiGateway")),
            "priority": "High" if ("ledger" in fpath or "auth" in fpath) else "Medium",
            "author": dev,
            "reviewer": rev,
            "created_at": t0.isoformat(),
            "updated_at": t_close.isoformat(),
            "labels": ["core", "verified"] if not has_rework else ["core", "rework"],
            "transitions": transitions,
        })

    write_issues("stable_core", issues, ISSUES_DIR)


def build_rapid_edge() -> None:
    repo = REPOS_DIR / "rapid_edge"
    init_repo(repo)
    base_ts = datetime(2026, 1, 3, 10, 0, tzinfo=TZ)

    commit_file(
        repo,
        "README.md",
        "# RapidEdge IoT Telemetry Gateway\nHigh-throughput edge ingestion service.\n",
        "chore: bootstrap rapid_edge",
        "t.belov",
        "t.belov@rapidedge.local",
        base_ts,
    )

    # Chaotic patterns: skipped review, self-approval, SLA breaches, rework loops, release before CI
    scenarios = [
        ("RE-201", "Парсер бинарных кадров MQTT", "src/parser/mqtt_frame.cpp", "t.belov", "t.belov", 0, "self_approve"),
        ("RE-202", "Буфер входящего потока UDP", "src/ingest/udp_ring.cpp", "n.orlov", "", 1, "skip_review_no_ci"),
        ("RE-203", "Декодер телеметрии датчиков", "src/parser/sensor_decode.cpp", "t.belov", "v.smirnov", 2, "rework_storm"),
        ("RE-204", "Компрессор батчей в WAL", "src/storage/wal_writer.cpp", "a.volkov", "e.morozova", 3, "sla_breach"),
        ("RE-205", "Экстренный хотфикс утечки памяти", "src/ingest/mem_pool.cpp", "t.belov", "", 4, "skip_review_no_ci"),
        ("RE-206", "CLI-диагностика очереди", "src/cli/queue_stat.cpp", "n.orlov", "n.orlov", 5, "self_approve"),
        ("RE-207", "Ротация сегментов хранилища", "src/storage/segment_gc.cpp", "a.volkov", "v.smirnov", 6, "normal_slow"),
        ("RE-208", "Фильтр аномалий телеметрии", "src/ingest/anomaly_gate.cpp", "t.belov", "e.morozova", 7, "rework_storm"),
        ("RE-209", "Интеграционные тесты парсера", "tests/mqtt_fuzz_test.cpp", "n.orlov", "v.smirnov", 8, "out_of_order_ci"),
        ("RE-210", "Срочный патч десериализации", "src/parser/tlv_reader.cpp", "t.belov", "", 9, "unlinked_idle"),
    ]

    issues = []
    for idx, (cid, title, fpath, dev, rev, day_off, mode) in enumerate(scenarios):
        t0 = base_ts + timedelta(days=day_off)
        t_assign = t0 + (timedelta(hours=44) if mode == "unlinked_idle" else timedelta(hours=3))
        t_commit = t_assign + timedelta(hours=8)

        commit_file(
            repo,
            fpath,
            f"// {cid}: {title}\n#include <vector>\nnamespace re {{ int handle_{idx}() {{ return {idx}; }} }}\n",
            f"{cid}: {title}",
            dev,
            f"{dev}@rapidedge.local",
            t_commit,
        )

        transitions = [
            {"activity": "IssueCreated", "actor": "k.petrov", "ts": t0.isoformat()},
            {"activity": "IssueAssigned", "actor": "k.petrov", "ts": t_assign.isoformat()},
            {"activity": "CommitPushed", "actor": dev, "ts": t_commit.isoformat()},
        ]

        cur_t = t_commit
        if mode == "self_approve":
            t_req = cur_t + timedelta(minutes=15)
            t_ci = cur_t + timedelta(minutes=30)
            t_app = t_req + timedelta(minutes=20)
            t_tag = t_app + timedelta(hours=1)
            t_dep = t_tag + timedelta(minutes=45)
            t_close = t_dep + timedelta(hours=1)
            transitions.extend([
                {"activity": "ReviewRequested", "actor": dev, "ts": t_req.isoformat()},
                {"activity": "CIPassed", "actor": "m.kuznetsova", "ts": t_ci.isoformat()},
                {"activity": "ReviewApproved", "actor": dev, "ts": t_app.isoformat()},
                {"activity": "ReleaseTagged", "actor": "m.kuznetsova", "ts": t_tag.isoformat()},
                {"activity": "Deployed", "actor": "m.kuznetsova", "ts": t_dep.isoformat()},
                {"activity": "IssueClosed", "actor": "k.petrov", "ts": t_close.isoformat()},
            ])
        elif mode == "skip_review_no_ci":
            t_tag = cur_t + timedelta(hours=1)
            t_dep = t_tag + timedelta(minutes=30)
            t_close = t_dep + timedelta(hours=1)
            transitions.extend([
                {"activity": "ReleaseTagged", "actor": dev, "ts": t_tag.isoformat()},
                {"activity": "Deployed", "actor": dev, "ts": t_dep.isoformat()},
                {"activity": "IssueClosed", "actor": "k.petrov", "ts": t_close.isoformat()},
            ])
            iso_tag = t_tag.astimezone(TZ).isoformat()
            run_git(
                repo,
                ["tag", "-a", f"v0.9.{idx}-hotfix", "-m", f"Hotfix {cid}"],
                env_extra={"GIT_AUTHOR_DATE": iso_tag, "GIT_COMMITTER_DATE": iso_tag},
            )
        elif mode == "rework_storm":
            t_req = cur_t + timedelta(hours=1)
            t_ci = cur_t + timedelta(hours=2)
            transitions.extend([
                {"activity": "ReviewRequested", "actor": rev, "ts": t_req.isoformat()},
                {"activity": "CIPassed", "actor": "m.kuznetsova", "ts": t_ci.isoformat()},
            ])
            cur_t = t_ci
            for loop_i in range(3):
                t_rej = cur_t + timedelta(hours=6)
                t_fix = t_rej + timedelta(hours=5)
                t_rereq = t_fix + timedelta(minutes=30)
                commit_file(
                    repo,
                    fpath,
                    f"// {cid}: rework iteration {loop_i+1}\nnamespace re {{ int handle_{idx}() {{ return {idx + loop_i + 1}; }} }}\n",
                    f"fix({cid}): iteration {loop_i + 1}",
                    dev,
                    f"{dev}@rapidedge.local",
                    t_fix,
                )
                transitions.extend([
                    {"activity": "ReviewRejected", "actor": rev, "ts": t_rej.isoformat()},
                    {"activity": "FixApplied", "actor": dev, "ts": t_fix.isoformat()},
                    {"activity": "ReviewRequested", "actor": rev, "ts": t_rereq.isoformat()},
                ])
                cur_t = t_rereq
            t_app = cur_t + timedelta(hours=18)
            t_tag = t_app + timedelta(hours=3)
            t_dep = t_tag + timedelta(hours=2)
            t_close = t_dep + timedelta(hours=1)
            transitions.extend([
                {"activity": "ReviewApproved", "actor": rev, "ts": t_app.isoformat()},
                {"activity": "ReleaseTagged", "actor": "m.kuznetsova", "ts": t_tag.isoformat()},
                {"activity": "Deployed", "actor": "m.kuznetsova", "ts": t_dep.isoformat()},
                {"activity": "IssueClosed", "actor": "k.petrov", "ts": t_close.isoformat()},
            ])
        elif mode == "sla_breach":
            t_req = cur_t + timedelta(hours=2)
            t_ci = cur_t + timedelta(hours=3)
            t_app = t_req + timedelta(hours=34)
            t_tag = t_app + timedelta(hours=28)
            t_dep = t_tag + timedelta(hours=4)
            t_close = t_dep + timedelta(hours=2)
            transitions.extend([
                {"activity": "ReviewRequested", "actor": rev, "ts": t_req.isoformat()},
                {"activity": "CIPassed", "actor": "m.kuznetsova", "ts": t_ci.isoformat()},
                {"activity": "ReviewApproved", "actor": rev, "ts": t_app.isoformat()},
                {"activity": "ReleaseTagged", "actor": "m.kuznetsova", "ts": t_tag.isoformat()},
                {"activity": "Deployed", "actor": "m.kuznetsova", "ts": t_dep.isoformat()},
                {"activity": "IssueClosed", "actor": "k.petrov", "ts": t_close.isoformat()},
            ])
        elif mode == "out_of_order_ci":
            t_req = cur_t + timedelta(hours=1)
            t_app = t_req + timedelta(hours=4)
            t_tag = t_app + timedelta(hours=1)
            t_ci = t_tag + timedelta(hours=2)
            t_dep = t_ci + timedelta(hours=1)
            t_close = t_dep + timedelta(hours=1)
            transitions.extend([
                {"activity": "ReviewRequested", "actor": rev, "ts": t_req.isoformat()},
                {"activity": "ReviewApproved", "actor": rev, "ts": t_app.isoformat()},
                {"activity": "ReleaseTagged", "actor": "m.kuznetsova", "ts": t_tag.isoformat()},
                {"activity": "CIPassed", "actor": "m.kuznetsova", "ts": t_ci.isoformat()},
                {"activity": "Deployed", "actor": "m.kuznetsova", "ts": t_dep.isoformat()},
                {"activity": "IssueClosed", "actor": "k.petrov", "ts": t_close.isoformat()},
            ])
        else:  # normal_slow / unlinked_idle
            t_req = cur_t + timedelta(hours=1)
            t_ci = cur_t + timedelta(hours=2)
            t_app = t_req + timedelta(hours=15)
            t_tag = t_app + timedelta(hours=2)
            t_dep = t_tag + timedelta(hours=1)
            t_close = t_dep + timedelta(hours=1)
            transitions.extend([
                {"activity": "ReviewRequested", "actor": rev or "e.morozova", "ts": t_req.isoformat()},
                {"activity": "CIPassed", "actor": "m.kuznetsova", "ts": t_ci.isoformat()},
                {"activity": "ReviewApproved", "actor": rev or "e.morozova", "ts": t_app.isoformat()},
                {"activity": "ReleaseTagged", "actor": "m.kuznetsova", "ts": t_tag.isoformat()},
                {"activity": "Deployed", "actor": "m.kuznetsova", "ts": t_dep.isoformat()},
                {"activity": "IssueClosed", "actor": "k.petrov", "ts": t_close.isoformat()},
            ])

        issues.append({
            "case_id": cid,
            "title": title,
            "module": "TelemetryIngest" if ("ingest" in fpath or "parser" in fpath) else ("StorageEngine" if "storage" in fpath else ("TestSuite" if "tests" in fpath else "ApiGateway")),
            "priority": "Critical" if "ingest" in fpath or "parser" in fpath else "High",
            "author": dev,
            "reviewer": rev,
            "created_at": t0.isoformat(),
            "updated_at": transitions[-1]["ts"],
            "labels": ["iot", mode],
            "transitions": transitions,
        })

    write_issues("rapid_edge", issues, ISSUES_DIR)


def build_test_fixtures() -> None:
    FIXTURE_DIR.mkdir(parents=True, exist_ok=True)
    repo = FIXTURE_DIR / "sample_repo"
    init_repo(repo)
    ts = datetime(2026, 1, 10, 12, 0, tzinfo=TZ)
    commit_file(repo, "src/ledger/core.cpp", "int main() { return 0; }\n", "feat(FIX-1): initial core", "a.volkov", "a@test.local", ts)
    commit_file(repo, "src/auth/login.cpp", "bool ok() { return true; }\n", "fix(FIX-2): auth check", "d.sokolov", "d@test.local", ts + timedelta(hours=2))
    run_git(repo, ["tag", "v0.1.0"])

    # Valid fixture JSON
    valid_issues = [
        {
            "case_id": "FIX-1",
            "title": "Fixture task 1",
            "module": "BillingLedger",
            "priority": "High",
            "author": "a.volkov",
            "reviewer": "e.morozova",
            "created_at": ts.isoformat(),
            "updated_at": (ts + timedelta(hours=5)).isoformat(),
            "labels": ["test"],
            "transitions": [
                {"activity": "IssueCreated", "actor": "o.ivanova", "ts": ts.isoformat()},
                {"activity": "IssueAssigned", "actor": "o.ivanova", "ts": (ts + timedelta(minutes=30)).isoformat()},
                {"activity": "CommitPushed", "actor": "a.volkov", "ts": (ts + timedelta(hours=1)).isoformat()},
                {"activity": "ReviewRequested", "actor": "e.morozova", "ts": (ts + timedelta(hours=2)).isoformat()},
                {"activity": "CIPassed", "actor": "m.kuznetsova", "ts": (ts + timedelta(hours=2, minutes=15)).isoformat()},
                {"activity": "ReviewApproved", "actor": "e.morozova", "ts": (ts + timedelta(hours=3)).isoformat()},
                {"activity": "ReleaseTagged", "actor": "m.kuznetsova", "ts": (ts + timedelta(hours=4)).isoformat()},
                {"activity": "Deployed", "actor": "m.kuznetsova", "ts": (ts + timedelta(hours=4, minutes=30)).isoformat()},
                {"activity": "IssueClosed", "actor": "o.ivanova", "ts": (ts + timedelta(hours=5)).isoformat()},
            ],
        }
    ]
    (FIXTURE_DIR / "valid_issues.json").write_text(json.dumps({"issues": valid_issues}, indent=2), encoding="utf-8")

    # Broken JSON & BOM CSV fixtures
    (FIXTURE_DIR / "broken.json").write_text('{"issues": [{"case_id": "X", }', encoding="utf-8")
    (FIXTURE_DIR / "bom_quoted.csv").write_text(
        '\ufeff"case_id","title","module","priority","author","reviewer","created_at","updated_at","labels","transitions_json"\n'
        '"CSV-1","Quoted, ""Title"" Here","ApiGateway","Medium","n.orlov","v.smirnov","2026-01-10T10:00:00+03:00","2026-01-10T12:00:00+03:00","a,b","[{""activity"":""IssueCreated"",""actor"":""o.ivanova"",""ts"":""2026-01-10T10:00:00+03:00""}]"\n',
        encoding="utf-8",
    )


if __name__ == "__main__":
    build_stable_core()
    build_rapid_edge()
    build_test_fixtures()
    for name in ("stable_core", "rapid_edge"):
        head = run_git(REPOS_DIR / name, ["rev-parse", "HEAD"])
        count = run_git(REPOS_DIR / name, ["rev-list", "--count", "--all"])
        print(f"{name}: HEAD={head}, commits={count}")
