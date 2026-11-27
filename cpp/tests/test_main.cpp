#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stop_token>
#include <string>
#include <vector>

#include "pw/conformance.hpp"
#include "pw/csv_reader.hpp"
#include "pw/dsl_parser.hpp"
#include "pw/engine.hpp"
#include "pw/git_importer.hpp"
#include "pw/issue_importer.hpp"
#include "pw/json.hpp"
#include "pw/process_miner.hpp"
#include "pw/sha256.hpp"
#include "pw/simulator.hpp"
#include "pw/sqlite_store.hpp"
#include "pw/time_utils.hpp"

#ifndef PW_SOURCE_DIR
#define PW_SOURCE_DIR "cpp"
#endif

namespace {

int g_passed = 0;
int g_failed = 0;

struct TestCase {
  std::string name;
  void (*fn)();
};

std::vector<TestCase>& registry() {
  static std::vector<TestCase> r;
  return r;
}

struct Registrar {
  Registrar(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};

#define PW_TEST(suite, name)                               \
  static void test_##suite##_##name();                     \
  static Registrar reg_##suite##_##name(#suite "." #name, test_##suite##_##name); \
  static void test_##suite##_##name()

#define EXPECT_TRUE(cond)                                                               \
  do {                                                                                  \
    if (!(cond)) {                                                                      \
      throw std::runtime_error(std::string("EXPECT_TRUE failed: ") + #cond + " at line " + std::to_string(__LINE__)); \
    }                                                                                   \
  } while (0)

#define EXPECT_FALSE(cond) EXPECT_TRUE(!(cond))

#define EXPECT_EQ(a, b)                                                                 \
  do {                                                                                  \
    if (!((a) == (b))) {                                                                \
      std::ostringstream oss;                                                           \
      oss << "EXPECT_EQ failed at line " << __LINE__;                                   \
      throw std::runtime_error(oss.str());                                              \
    }                                                                                   \
  } while (0)

#define EXPECT_NEAR(a, b, eps)                                                          \
  do {                                                                                  \
    if (std::abs((a) - (b)) > (eps)) {                                                  \
      std::ostringstream oss;                                                           \
      oss << "EXPECT_NEAR failed: " << (a) << " vs " << (b) << " at line " << __LINE__; \
      throw std::runtime_error(oss.str());                                              \
    }                                                                                   \
  } while (0)

pw::Event make_ev(const std::string& cid, const std::string& act, const std::string& role,
                  const std::string& actor, const std::string& mod, int hour_offset) {
  pw::Event ev;
  ev.case_id = cid;
  ev.activity = act;
  ev.role = role;
  ev.actor = actor;
  ev.module_name = mod;
  ev.source = "unit";
  auto base = pw::time_utils::parse_iso8601("2026-01-10T08:00:00+00:00").value();
  ev.ts = base + std::chrono::hours(hour_offset);
  ev.ts_iso = pw::time_utils::to_iso8601_utc(ev.ts);
  ev.dedup_hash = pw::Sha256::fnv1a_64(cid + "|" + act + "|" + actor + "|" + std::to_string(hour_offset));
  return ev;
}

}  // namespace

// 1-2: SHA-256 tests
PW_TEST(Sha256, StandardVectorAbc) {
  EXPECT_EQ(pw::Sha256::hash_string("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

PW_TEST(Sha256, Fnv1aDeterministic) {
  EXPECT_EQ(pw::Sha256::fnv1a_64("SC-101|CommitPushed"), pw::Sha256::fnv1a_64("SC-101|CommitPushed"));
  EXPECT_TRUE(pw::Sha256::fnv1a_64("A") != pw::Sha256::fnv1a_64("B"));
}

// 3-5: JSON Parser tests
PW_TEST(Json, ParsesNestedObjectsAndArrays) {
  auto res = pw::json::parse(R"({"name":"ProcessWeaver","count":42,"ok":true,"arr":[1,"two"]})");
  EXPECT_TRUE(res.has_value());
  EXPECT_EQ(res.value().get_string("name"), "ProcessWeaver");
  EXPECT_EQ(res.value().find("count")->as_int(), 42);
  EXPECT_TRUE(res.value().get_bool("ok"));
  EXPECT_EQ(res.value().find("arr")->as_array().size(), size_t{2});
}

PW_TEST(Json, ReportsLineColOnBrokenJson) {
  auto res = pw::json::parse("{\n  \"a\": [1, 2,\n}");
  EXPECT_FALSE(res.has_value());
  EXPECT_TRUE(res.error().line >= 2);
}

PW_TEST(Json, BrokenFixtureFileHandledGracefully) {
  std::string path = std::string(PW_SOURCE_DIR) + "/tests/fixtures/broken.json";
  auto res = pw::json::parse_file(path);
  EXPECT_FALSE(res.has_value());
  EXPECT_EQ(res.error().code, pw::ErrorCode::ParseError);
}

// 6-8: CSV Reader tests
PW_TEST(Csv, StripsUtf8BomAndParsesQuotedCommas) {
  std::string path = std::string(PW_SOURCE_DIR) + "/tests/fixtures/bom_quoted.csv";
  auto res = pw::CsvReader::parse_file(path);
  EXPECT_TRUE(res.has_value());
  EXPECT_EQ(res.value().headers[0], "case_id");
  EXPECT_EQ(res.value().rows.size(), size_t{1});
  EXPECT_EQ(res.value().rows[0][1], "Quoted, \"Title\" Here");
}

PW_TEST(Csv, RejectsUnterminatedQuotes) {
  auto res = pw::CsvReader::parse_string("a,b\n\"unterminated,2");
  EXPECT_FALSE(res.has_value());
  EXPECT_EQ(res.error().code, pw::ErrorCode::ParseError);
}

PW_TEST(Csv, RejectsColumnCountMismatch) {
  auto res = pw::CsvReader::parse_string("a,b,c\n1,2");
  EXPECT_FALSE(res.has_value());
}

// 9-10: TimeUtils tests
PW_TEST(TimeUtils, ParsesIso8601WithTimezoneOffset) {
  auto t1 = pw::time_utils::parse_iso8601("2026-01-10T12:00:00+03:00");
  auto t2 = pw::time_utils::parse_iso8601("2026-01-10T09:00:00Z");
  EXPECT_TRUE(t1.has_value());
  EXPECT_TRUE(t2.has_value());
  EXPECT_NEAR(pw::time_utils::hours_between(t1.value(), t2.value()), 0.0, 0.001);
}

PW_TEST(TimeUtils, RejectsMalformedDate) {
  auto res = pw::time_utils::parse_iso8601("not-a-date");
  EXPECT_FALSE(res.has_value());
}

// 11-16: To-Be DSL Recursive-Descent Parser tests
PW_TEST(DslParser, ParsesFullProductionDsl) {
  auto res = pw::DslParser::parse_file("data/configs/process_tobe.pw");
  EXPECT_TRUE(res.has_value());
  EXPECT_EQ(res.value().name, "StandardDeliveryToBe");
  EXPECT_EQ(res.value().version, "1.2");
  EXPECT_NEAR(res.value().sla.default_review_wait_h, 12.0, 0.01);
  EXPECT_NEAR(res.value().sla.critical_module_review_h, 6.0, 0.01);
  EXPECT_EQ(res.value().sla.max_rework_cycles, 2);
  EXPECT_TRUE(res.value().rules.size() >= 7);
}

PW_TEST(DslParser, ParsesParallelAndJoinGateways) {
  auto res = pw::DslParser::parse_string(R"(
    process "GateTest" {
      parallel A -> [B, C];
      join [B, C] -> D;
    }
  )");
  EXPECT_TRUE(res.has_value());
  EXPECT_EQ(res.value().rules.size(), size_t{2});
  EXPECT_EQ(res.value().rules[0].kind, pw::ToBeRule::Kind::Parallel);
  EXPECT_EQ(res.value().rules[1].kind, pw::ToBeRule::Kind::Join);
}

PW_TEST(DslParser, ParsesBranchReworkChain) {
  auto res = pw::DslParser::parse_string(R"(
    process "BranchTest" {
      branch Review -> {
        when "ok" => Approve;
        when "fix" => Rework -> Review;
      }
    }
  )");
  EXPECT_TRUE(res.has_value());
  EXPECT_EQ(res.value().rules.size(), size_t{3});
}

PW_TEST(DslParser, ReportsExactLineColOnSyntaxError) {
  auto res = pw::DslParser::parse_string("process \"Bad\" {\n  stage A -> ;\n}");
  EXPECT_FALSE(res.has_value());
  EXPECT_EQ(res.error().line, 2);
  EXPECT_TRUE(res.error().column > 1);
}

PW_TEST(DslParser, RejectsUnknownSlaMetric) {
  auto res = pw::DslParser::parse_string("process \"BadSla\" {\n  sla unknown_metric = 10h;\n}");
  EXPECT_FALSE(res.has_value());
  EXPECT_EQ(res.error().code, pw::ErrorCode::ValidationError);
}

PW_TEST(DslParser, RejectsParallelWithSingleTarget) {
  auto res = pw::DslParser::parse_string("process \"BadPar\" {\n  parallel A -> [B];\n}");
  EXPECT_FALSE(res.has_value());
}

// 17-19: SQLite Store & Incremental Deduplication tests
PW_TEST(SqliteStore, DeduplicatesEventsAndTracksCheckpoints) {
  std::string db_path = "/tmp/pw_unit_test_store.db";
  std::error_code ec;
  std::filesystem::remove(db_path, ec);

  auto store_res = pw::EventStore::create(db_path);
  EXPECT_TRUE(store_res.has_value());
  auto& store = store_res.value();

  std::vector<pw::Event> evs = {
      make_ev("C-1", "IssueCreated", "ProductOwner", "o.ivanova", "BillingLedger", 0),
      make_ev("C-1", "CommitPushed", "Developer", "a.volkov", "BillingLedger", 2),
  };
  pw::RunManifest m1{"run-1", "unit", "2026-01-10T10:00:00Z", "GCC", "-std=c++20", "abc123", 1, "h1", "h2", "h3", "h4", 2, 2, false};
  auto ins1 = store.insert_events_incremental("run-1", "unit", evs, {"abc123", "2026-01-10T10:00:00Z"}, m1);
  EXPECT_TRUE(ins1.has_value());
  EXPECT_EQ(ins1.value(), 2);

  // Second insert of identical events must insert 0 rows via INSERT OR IGNORE + UNIQUE INDEX
  pw::RunManifest m2{"run-2", "unit", "2026-01-10T10:05:00Z", "GCC", "-std=c++20", "abc123", 1, "h1", "h2", "h3", "h4", 2, 0, true};
  auto ins2 = store.insert_events_incremental("run-2", "unit", evs, {"abc123", "2026-01-10T10:00:00Z"}, m2);
  EXPECT_TRUE(ins2.has_value());
  EXPECT_EQ(ins2.value(), 0);

  auto cp = store.get_checkpoint("unit");
  EXPECT_TRUE(cp.has_value());
  EXPECT_EQ(cp.value().last_commit_sha, "abc123");
}

PW_TEST(SqliteStore, ListsStoredRuns) {
  auto store_res = pw::EventStore::create("/tmp/pw_unit_test_store.db");
  EXPECT_TRUE(store_res.has_value());
  auto runs = store_res.value().list_runs("unit");
  EXPECT_TRUE(runs.has_value());
  EXPECT_EQ(runs.value().size(), size_t{2});
}

PW_TEST(Importers, GitAndJsonFixturesAndStopToken) {
  auto roles = pw::IssueImporter::load_roles("data/configs/roles.json").value();
  auto mods = pw::IssueImporter::load_modules("data/configs/modules.json").value();

  std::string repo = std::string(PW_SOURCE_DIR) + "/tests/fixtures/sample_repo";
  auto g1 = pw::GitImporter::import_repo(repo, roles, mods);
  EXPECT_TRUE(g1.has_value());
  EXPECT_EQ(g1.value().commit_count, 2);

  // Incremental short-circuit with HEAD SHA
  auto g2 = pw::GitImporter::import_repo(repo, roles, mods, g1.value().head_sha);
  EXPECT_TRUE(g2.has_value());
  EXPECT_EQ(g2.value().events.size(), size_t{0});

  // Cancellation via std::stop_token
  std::stop_source ss;
  ss.request_stop();
  auto g_cancel = pw::GitImporter::import_repo(repo, roles, mods, "", ss.get_token());
  EXPECT_FALSE(g_cancel.has_value());
  EXPECT_EQ(g_cancel.error().code, pw::ErrorCode::Cancelled);

  auto iss = pw::IssueImporter::import_json(std::string(PW_SOURCE_DIR) + "/tests/fixtures/valid_issues.json", roles);
  EXPECT_TRUE(iss.has_value());
  EXPECT_EQ(iss.value().events.size(), size_t{9});
}

// 20-23: ProcessMiner & Metrics tests
PW_TEST(ProcessMiner, DetectsParallelBranchesAndReworkLoops) {
  pw::EventLog log;
  log.project_id = "miner_test";
  // Case 1: ReviewRequested -> CIPassed
  log.events.push_back(make_ev("M-1", "CommitPushed", "Developer", "a.volkov", "BillingLedger", 0));
  log.events.push_back(make_ev("M-1", "ReviewRequested", "Reviewer", "e.morozova", "BillingLedger", 1));
  log.events.push_back(make_ev("M-1", "CIPassed", "ReleaseManager", "m.kuznetsova", "BillingLedger", 2));
  log.events.push_back(make_ev("M-1", "ReviewApproved", "Reviewer", "e.morozova", "BillingLedger", 3));
  // Case 2: CIPassed -> ReviewRequested + Rework loop
  log.events.push_back(make_ev("M-2", "CommitPushed", "Developer", "a.volkov", "BillingLedger", 0));
  log.events.push_back(make_ev("M-2", "CIPassed", "ReleaseManager", "m.kuznetsova", "BillingLedger", 1));
  log.events.push_back(make_ev("M-2", "ReviewRequested", "Reviewer", "e.morozova", "BillingLedger", 2));
  log.events.push_back(make_ev("M-2", "ReviewRejected", "Reviewer", "e.morozova", "BillingLedger", 3));
  log.events.push_back(make_ev("M-2", "FixApplied", "Developer", "a.volkov", "BillingLedger", 4));
  log.events.push_back(make_ev("M-2", "ReviewRequested", "Reviewer", "e.morozova", "BillingLedger", 5));
  log.events.push_back(make_ev("M-2", "ReviewApproved", "Reviewer", "e.morozova", "BillingLedger", 6));
  // Case 3: ReviewRequested -> CIPassed
  log.events.push_back(make_ev("M-3", "CIPassed", "ReleaseManager", "m.kuznetsova", "BillingLedger", 0));
  log.events.push_back(make_ev("M-3", "ReviewRequested", "Reviewer", "e.morozova", "BillingLedger", 1));
  log.events.push_back(make_ev("M-3", "CIPassed", "ReleaseManager", "m.kuznetsova", "BillingLedger", 2));
  log.events.push_back(make_ev("M-3", "ReviewRequested", "Reviewer", "e.morozova", "BillingLedger", 3));

  auto g = pw::ProcessMiner::discover(log);
  EXPECT_FALSE(g.parallel_pairs.empty());
  EXPECT_FALSE(g.rework_activities.empty());
  EXPECT_TRUE(g.dot_source.find("digraph ProcessAsIs") != std::string::npos);
}

PW_TEST(ProcessMiner, ComputesLeadTimeReviewWaitAndAuthorMetrics) {
  auto mods = pw::IssueImporter::load_modules("data/configs/modules.json").value();
  pw::EventLog log;
  log.events = {
      make_ev("K-1", "IssueCreated", "ProductOwner", "o.ivanova", "BillingLedger", 0),
      make_ev("K-1", "CommitPushed", "Developer", "a.volkov", "BillingLedger", 4),
      make_ev("K-1", "ReviewRequested", "Reviewer", "e.morozova", "BillingLedger", 5),
      make_ev("K-1", "CIPassed", "ReleaseManager", "m.kuznetsova", "BillingLedger", 6),
      make_ev("K-1", "ReviewRejected", "Reviewer", "e.morozova", "BillingLedger", 9),
      make_ev("K-1", "FixApplied", "Developer", "a.volkov", "BillingLedger", 11),
      make_ev("K-1", "ReviewRequested", "Reviewer", "e.morozova", "BillingLedger", 12),
      make_ev("K-1", "ReviewApproved", "Reviewer", "e.morozova", "BillingLedger", 16),
      make_ev("K-1", "ReleaseTagged", "ReleaseManager", "m.kuznetsova", "BillingLedger", 20),
  };

  auto m = pw::ProcessMiner::compute_metrics(log, mods);
  EXPECT_EQ(m.total_cases, 1);
  EXPECT_NEAR(m.avg_lead_time_h, 20.0, 0.1);
  EXPECT_NEAR(m.avg_cycle_time_h, 16.0, 0.1);
  EXPECT_NEAR(m.avg_review_wait_h, 4.0, 0.1);
  EXPECT_NEAR(m.rework_rate_pct, 100.0, 0.1);
  EXPECT_TRUE(m.rework_turbulence_index > 0.0);
}

PW_TEST(ProcessMiner, AggregatesMetricsByModule) {
  auto mods = pw::IssueImporter::load_modules("data/configs/modules.json").value();
  EXPECT_EQ(mods.resolve("src/ledger/journal.cpp"), "BillingLedger");
  EXPECT_EQ(mods.resolve("src/ingest/udp.cpp"), "TelemetryIngest");
  EXPECT_TRUE(mods.is_critical("BillingLedger"));
  EXPECT_FALSE(mods.is_critical("ApiGateway"));
}

PW_TEST(Conformance, SeverityScorerBoundsAndLabels) {
  int s_crit = pw::SeverityScorer::compute(82, true, 1);
  EXPECT_EQ(s_crit, 100);
  EXPECT_EQ(pw::SeverityScorer::label(s_crit), "Critical");
  int s_med = pw::SeverityScorer::compute(40, false, 1);
  EXPECT_EQ(s_med, 40);
  EXPECT_EQ(pw::SeverityScorer::label(s_med), "Medium");
}

// 24-30: Individual Conformance Rules tests (9 rules)
PW_TEST(Rules, R01NoSelfApprovalDetectsSameActor) {
  auto mods = pw::IssueImporter::load_modules("data/configs/modules.json").value();
  auto tobe = pw::DslParser::parse_file("data/configs/process_tobe.pw").value();
  pw::EventLog log;
  log.events = {
      make_ev("X-1", "CommitPushed", "Developer", "t.belov", "TelemetryIngest", 1),
      make_ev("X-1", "ReviewApproved", "Developer", "t.belov", "TelemetryIngest", 2),
  };
  pw::NoSelfApprovalRule rule;
  auto v = rule.check(log, {}, tobe, mods);
  EXPECT_EQ(v.size(), size_t{1});
  EXPECT_EQ(v[0].rule_id, "R01_NoSelfApproval");
}

PW_TEST(Rules, R02UnauthorizedRoleDetectsMismatch) {
  auto mods = pw::IssueImporter::load_modules("data/configs/modules.json").value();
  auto tobe = pw::DslParser::parse_file("data/configs/process_tobe.pw").value();
  pw::EventLog log;
  log.events = {make_ev("X-2", "ReleaseTagged", "Developer", "t.belov", "ApiGateway", 1)};
  pw::UnauthorizedRoleRule rule;
  auto v = rule.check(log, {}, tobe, mods);
  EXPECT_EQ(v.size(), size_t{1});
}

PW_TEST(Rules, R03ReviewWaitSlaDetectsBreach) {
  auto mods = pw::IssueImporter::load_modules("data/configs/modules.json").value();
  auto tobe = pw::DslParser::parse_file("data/configs/process_tobe.pw").value();
  pw::EventLog log;
  log.events = {
      make_ev("X-3", "ReviewRequested", "Reviewer", "e.morozova", "BillingLedger", 0),
      make_ev("X-3", "ReviewApproved", "Reviewer", "e.morozova", "BillingLedger", 10),
  };
  pw::ReviewWaitSlaRule rule;
  auto v = rule.check(log, {}, tobe, mods);
  EXPECT_EQ(v.size(), size_t{1});
}

PW_TEST(Rules, R04LeadTimeSlaAndR05AssignmentIdle) {
  auto mods = pw::IssueImporter::load_modules("data/configs/modules.json").value();
  auto tobe = pw::DslParser::parse_file("data/configs/process_tobe.pw").value();
  pw::EventLog log;
  log.events = {
      make_ev("X-4", "IssueCreated", "ProductOwner", "k.petrov", "ApiGateway", 0),
      make_ev("X-4", "IssueAssigned", "ProductOwner", "k.petrov", "ApiGateway", 40),
      make_ev("X-4", "IssueClosed", "ProductOwner", "k.petrov", "ApiGateway", 90),
  };
  pw::LeadTimeSlaRule r4;
  pw::AssignmentIdleSlaRule r5;
  EXPECT_EQ(r4.check(log, {}, tobe, mods).size(), size_t{1});
  EXPECT_EQ(r5.check(log, {}, tobe, mods).size(), size_t{1});
}

PW_TEST(Rules, R06SkippedReviewAndR07ReleaseBeforeCi) {
  auto mods = pw::IssueImporter::load_modules("data/configs/modules.json").value();
  auto tobe = pw::DslParser::parse_file("data/configs/process_tobe.pw").value();
  pw::EventLog log;
  log.events = {
      make_ev("X-6", "CommitPushed", "Developer", "n.orlov", "TelemetryIngest", 1),
      make_ev("X-6", "ReleaseTagged", "ReleaseManager", "m.kuznetsova", "TelemetryIngest", 2),
      make_ev("X-6", "CIPassed", "ReleaseManager", "m.kuznetsova", "TelemetryIngest", 4),
  };
  pw::SkippedReviewRule r6;
  pw::ReleaseBeforeCiRule r7;
  EXPECT_EQ(r6.check(log, {}, tobe, mods).size(), size_t{1});
  EXPECT_EQ(r7.check(log, {}, tobe, mods).size(), size_t{1});
}

PW_TEST(Rules, R08ExcessiveReworkAndR09UnlinkedCommit) {
  auto mods = pw::IssueImporter::load_modules("data/configs/modules.json").value();
  auto tobe = pw::DslParser::parse_file("data/configs/process_tobe.pw").value();
  pw::EventLog log;
  log.events = {
      make_ev("UNLINKED", "CommitPushed", "Developer", "t.belov", "ApiGateway", 1),
      make_ev("UNLINKED", "ReviewRejected", "Reviewer", "v.smirnov", "ApiGateway", 2),
      make_ev("UNLINKED", "ReviewRejected", "Reviewer", "v.smirnov", "ApiGateway", 4),
      make_ev("UNLINKED", "ReviewRejected", "Reviewer", "v.smirnov", "ApiGateway", 6),
  };
  pw::ExcessiveReworkRule r8;
  pw::UnlinkedCommitRule r9;
  EXPECT_EQ(r8.check(log, {}, tobe, mods).size(), size_t{1});
  EXPECT_EQ(r9.check(log, {}, tobe, mods).size(), size_t{1});
}

PW_TEST(Conformance, TokenReplayFitnessScorePerfectTrace) {
  auto mods = pw::IssueImporter::load_modules("data/configs/modules.json").value();
  auto tobe = pw::DslParser::parse_file("data/configs/process_tobe.pw").value();
  pw::EventLog log;
  log.events = {
      make_ev("OK-1", "IssueCreated", "ProductOwner", "o.ivanova", "ApiGateway", 0),
      make_ev("OK-1", "IssueAssigned", "ProductOwner", "o.ivanova", "ApiGateway", 1),
      make_ev("OK-1", "CommitPushed", "Developer", "n.orlov", "ApiGateway", 2),
      make_ev("OK-1", "ReviewRequested", "Reviewer", "v.smirnov", "ApiGateway", 3),
      make_ev("OK-1", "CIPassed", "ReleaseManager", "m.kuznetsova", "ApiGateway", 4),
      make_ev("OK-1", "ReviewApproved", "Reviewer", "v.smirnov", "ApiGateway", 5),
      make_ev("OK-1", "ReleaseTagged", "ReleaseManager", "m.kuznetsova", "ApiGateway", 6),
  };
  auto g = pw::ProcessMiner::discover(log);
  auto conf = pw::ConformanceChecker::evaluate(log, g, tobe, mods);
  EXPECT_NEAR(conf.fitness_score, 1.0, 0.01);
  EXPECT_EQ(conf.violations.size(), size_t{0});
}

// 31-32: DES Simulator tests
PW_TEST(Simulator, FixedSeedIsDeterministic) {
  auto a = pw::DiscreteSimulator::run_des(40, 2, false, 8.0, 4.0, 0.25, 12345ULL);
  auto b = pw::DiscreteSimulator::run_des(40, 2, false, 8.0, 4.0, 0.25, 12345ULL);
  EXPECT_NEAR(a.avg_lead_time_h, b.avg_lead_time_h, 1e-9);
  EXPECT_NEAR(a.avg_review_wait_h, b.avg_review_wait_h, 1e-9);
  EXPECT_NEAR(a.risk_score, b.risk_score, 1e-9);
}

PW_TEST(Simulator, AddingReviewerReducesWaitAndProducesSixActions) {
  auto base = pw::DiscreteSimulator::run_des(60, 1, true, 8.0, 6.0, 0.20, 777ULL);
  auto scaled = pw::DiscreteSimulator::run_des(60, 3, true, 8.0, 6.0, 0.20, 777ULL);
  EXPECT_TRUE(scaled.avg_review_wait_h < base.avg_review_wait_h);
  auto plan = pw::DiscreteSimulator::build_improvement_plan();
  EXPECT_TRUE(plan.size() >= 6);
}

// 33-34: End-to-end integration tests on StableCore and RapidEdge + Incremental import
PW_TEST(Integration, EndToEndStableCoreAndIncrementalImport) {
  std::string db = "/tmp/pw_int_stable.db";
  std::error_code ec;
  std::filesystem::remove(db, ec);

  pw::ProjectInputs in{"stable_core",
                       "data/repos/stable_core",
                       "data/issues/stable_core_issues.json",
                       "",
                       "data/configs/roles.json",
                       "data/configs/modules.json",
                       "data/configs/process_tobe.pw",
                       db};
  auto r1 = pw::ProcessWeaverEngine::analyze(in);
  EXPECT_TRUE(r1.has_value());
  EXPECT_TRUE(r1.value().manifest.inserted_events > 50);
  EXPECT_FALSE(r1.value().manifest.incremental);
  EXPECT_TRUE(r1.value().conformance.fitness_score > 0.90);

  // Second run must be incremental with 0 newly inserted events
  auto r2 = pw::ProcessWeaverEngine::analyze(in);
  EXPECT_TRUE(r2.has_value());
  EXPECT_TRUE(r2.value().manifest.incremental);
  EXPECT_EQ(r2.value().manifest.inserted_events, 0);
}

PW_TEST(Integration, EndToEndRapidEdgeDetectsChaoticViolations) {
  std::string db = "/tmp/pw_int_rapid.db";
  std::error_code ec;
  std::filesystem::remove(db, ec);

  pw::ProjectInputs in{"rapid_edge",
                       "data/repos/rapid_edge",
                       "data/issues/rapid_edge_issues.json",
                       "",
                       "data/configs/roles.json",
                       "data/configs/modules.json",
                       "data/configs/process_tobe.pw",
                       db};
  auto r = pw::ProcessWeaverEngine::analyze(in);
  EXPECT_TRUE(r.has_value());
  EXPECT_TRUE(r.value().conformance.violations.size() >= 10);
  EXPECT_TRUE(r.value().metrics.rework_turbulence_index > 0.5);
  std::string html = pw::ProcessWeaverEngine::export_html_report(r.value());
  EXPECT_TRUE(html.find("rapid_edge") != std::string::npos);
}

int main() {
  pw::Logger::instance().set_quiet(true);
  for (const auto& tc : registry()) {
    try {
      tc.fn();
      ++g_passed;
      std::cout << "[PASS] " << tc.name << '\n';
    } catch (const std::exception& ex) {
      ++g_failed;
      std::cout << "[FAIL] " << tc.name << ": " << ex.what() << '\n';
    }
  }
  std::cout << "\nTotal: " << (g_passed + g_failed) << " | Passed: " << g_passed << " | Failed: " << g_failed << '\n';
  return g_failed == 0 ? 0 : 1;
}
