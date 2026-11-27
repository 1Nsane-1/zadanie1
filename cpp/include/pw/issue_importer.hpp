#pragma once

#include <stop_token>
#include <string>
#include <vector>

#include "pw/csv_reader.hpp"
#include "pw/json.hpp"
#include "pw/result.hpp"
#include "pw/sha256.hpp"
#include "pw/time_utils.hpp"
#include "pw/types.hpp"

namespace pw {

struct IssueImportOutput {
  std::string max_updated_at;
  std::vector<Event> events;
};

class IssueImporter {
 public:
  [[nodiscard]] static Result<RoleConfig> load_roles(const std::string& path) {
    auto jres = json::parse_file(path);
    if (!jres) return Result<RoleConfig>::fail(jres.error().code, jres.error().message, jres.error().line, jres.error().column);

    const auto* arr = jres.value().find("roles");
    if (!arr || !arr->is_array()) {
      return Result<RoleConfig>::fail(ErrorCode::ValidationError, "roles.json missing 'roles' array");
    }

    RoleConfig cfg;
    for (const auto& item : arr->as_array()) {
      std::string id = item.get_string("id");
      if (id.empty()) continue;
      if (const auto* resp = item.find("responsibilities"); resp && resp->is_array()) {
        for (const auto& r : resp->as_array()) {
          cfg.role_responsibilities[id].push_back(r.as_string());
        }
      }
      if (const auto* actors = item.find("actors"); actors && actors->is_array()) {
        for (const auto& a : actors->as_array()) {
          cfg.actor_to_role[a.as_string()] = id;
        }
      }
    }
    return Result<RoleConfig>::ok(std::move(cfg));
  }

  [[nodiscard]] static Result<ModuleConfig> load_modules(const std::string& path) {
    auto jres = json::parse_file(path);
    if (!jres) return Result<ModuleConfig>::fail(jres.error().code, jres.error().message, jres.error().line, jres.error().column);

    ModuleConfig cfg;
    cfg.default_module = jres.value().get_string("default_module", "PlatformCore");
    const auto* arr = jres.value().find("modules");
    if (!arr || !arr->is_array()) {
      return Result<ModuleConfig>::fail(ErrorCode::ValidationError, "modules.json missing 'modules' array");
    }
    for (const auto& item : arr->as_array()) {
      ModuleRule r;
      r.name = item.get_string("name");
      r.domain = item.get_string("domain");
      r.critical = item.get_bool("critical", false);
      if (const auto* pfx = item.find("path_prefixes"); pfx && pfx->is_array()) {
        for (const auto& p : pfx->as_array()) r.prefixes.push_back(p.as_string());
      }
      if (!r.name.empty()) cfg.rules.push_back(std::move(r));
    }
    return Result<ModuleConfig>::ok(std::move(cfg));
  }

  [[nodiscard]] static Result<IssueImportOutput> import_json(const std::string& path,
                                                             const RoleConfig& roles,
                                                             std::string_view since_updated = "",
                                                             std::stop_token st = {}) {
    auto jres = json::parse_file(path);
    if (!jres) return Result<IssueImportOutput>::fail(jres.error().code, jres.error().message, jres.error().line, jres.error().column);

    const auto* issues_arr = jres.value().find("issues");
    if (!issues_arr || !issues_arr->is_array()) {
      return Result<IssueImportOutput>::fail(ErrorCode::ValidationError, "Issues JSON missing 'issues' array");
    }

    IssueImportOutput out;
    out.max_updated_at = std::string(since_updated);

    for (const auto& issue : issues_arr->as_array()) {
      if (st.stop_requested()) {
        return Result<IssueImportOutput>::fail(ErrorCode::Cancelled, "JSON issue import cancelled");
      }
      std::string case_id = issue.get_string("case_id");
      std::string mod_name = issue.get_string("module", "PlatformCore");
      std::string priority = issue.get_string("priority", "Medium");
      std::string updated_at = issue.get_string("updated_at");

      if (case_id.empty()) {
        return Result<IssueImportOutput>::fail(ErrorCode::ValidationError, "Issue entry missing case_id");
      }
      if (!since_updated.empty() && !updated_at.empty() && updated_at <= since_updated) {
        continue;  // Incremental skip
      }
      if (updated_at > out.max_updated_at) out.max_updated_at = updated_at;

      const auto* trans = issue.find("transitions");
      if (!trans || !trans->is_array()) continue;

      for (const auto& tr : trans->as_array()) {
        std::string activity = tr.get_string("activity");
        std::string actor = tr.get_string("actor");
        std::string ts_str = tr.get_string("ts");
        auto tp_res = time_utils::parse_iso8601(ts_str);
        if (!tp_res) {
          return Result<IssueImportOutput>::fail(tp_res.error().code, tp_res.error().message);
        }

        std::string role = resolve_role(actor, activity, roles);
        json::Object payload;
        payload["priority"] = priority;
        payload["title"] = issue.get_string("title");
        payload["author"] = issue.get_string("author");
        payload["reviewer"] = issue.get_string("reviewer");

        Event ev;
        ev.case_id = case_id;
        ev.activity = activity;
        ev.role = role;
        ev.actor = actor;
        ev.module_name = mod_name;
        ev.source = "issue_json";
        ev.ts = tp_res.value();
        ev.ts_iso = time_utils::to_iso8601_utc(ev.ts);
        ev.payload_json = json::Value(std::move(payload)).dump();
        ev.dedup_hash = Sha256::fnv1a_64("issue|" + case_id + "|" + activity + "|" + actor + "|" + ev.ts_iso);
        out.events.push_back(std::move(ev));
      }
    }
    return Result<IssueImportOutput>::ok(std::move(out));
  }

  [[nodiscard]] static Result<IssueImportOutput> import_csv(const std::string& path,
                                                            const RoleConfig& roles,
                                                            std::string_view since_updated = "",
                                                            std::stop_token st = {}) {
    auto csv_res = CsvReader::parse_file(path);
    if (!csv_res) return Result<IssueImportOutput>::fail(csv_res.error().code, csv_res.error().message, csv_res.error().line, csv_res.error().column);

    const auto& tbl = csv_res.value();
    int c_id = tbl.column_index("case_id");
    int c_mod = tbl.column_index("module");
    int c_pri = tbl.column_index("priority");
    int c_upd = tbl.column_index("updated_at");
    int c_tr = tbl.column_index("transitions_json");
    if (c_id < 0 || c_tr < 0) {
      return Result<IssueImportOutput>::fail(ErrorCode::ValidationError, "CSV missing required columns case_id/transitions_json");
    }

    IssueImportOutput out;
    out.max_updated_at = std::string(since_updated);
    for (const auto& row : tbl.rows) {
      if (st.stop_requested()) return Result<IssueImportOutput>::fail(ErrorCode::Cancelled, "CSV import cancelled");
      std::string case_id = row[static_cast<size_t>(c_id)];
      std::string mod_name = c_mod >= 0 ? row[static_cast<size_t>(c_mod)] : "PlatformCore";
      std::string priority = c_pri >= 0 ? row[static_cast<size_t>(c_pri)] : "Medium";
      std::string updated_at = c_upd >= 0 ? row[static_cast<size_t>(c_upd)] : "";
      if (!since_updated.empty() && !updated_at.empty() && updated_at <= since_updated) continue;
      if (updated_at > out.max_updated_at) out.max_updated_at = updated_at;

      auto tr_json = json::parse(row[static_cast<size_t>(c_tr)]);
      if (!tr_json || !tr_json.value().is_array()) {
        return Result<IssueImportOutput>::fail(ErrorCode::ParseError, "Invalid transitions_json in CSV for case " + case_id);
      }
      for (const auto& tr : tr_json.value().as_array()) {
        std::string activity = tr.get_string("activity");
        std::string actor = tr.get_string("actor");
        auto tp_res = time_utils::parse_iso8601(tr.get_string("ts"));
        if (!tp_res) return Result<IssueImportOutput>::fail(tp_res.error().code, tp_res.error().message);
        Event ev;
        ev.case_id = case_id;
        ev.activity = activity;
        ev.role = resolve_role(actor, activity, roles);
        ev.actor = actor;
        ev.module_name = mod_name;
        ev.source = "issue_csv";
        ev.ts = tp_res.value();
        ev.ts_iso = time_utils::to_iso8601_utc(ev.ts);
        ev.payload_json = "{\"priority\":\"" + priority + "\"}";
        ev.dedup_hash = Sha256::fnv1a_64("issue|" + case_id + "|" + activity + "|" + actor + "|" + ev.ts_iso);
        out.events.push_back(std::move(ev));
      }
    }
    return Result<IssueImportOutput>::ok(std::move(out));
  }

 private:
  [[nodiscard]] static std::string resolve_role(const std::string& actor,
                                                const std::string& activity,
                                                const RoleConfig& roles) {
    if (auto it = roles.actor_to_role.find(actor); it != roles.actor_to_role.end()) {
      // Check if actor has multiple roles or if activity specifies expected role
      if (activity == "ReviewRequested" || activity == "ReviewApproved" || activity == "ReviewRejected") {
        // Only assign Reviewer if actor actually holds Reviewer, otherwise keep mapped role to catch role violations!
        for (const auto& r : roles.role_responsibilities) {
          if (r.first == "Reviewer") {
            return it->second;
          }
        }
      }
      return it->second;
    }
    return "Unknown";
  }
};

}  // namespace pw
