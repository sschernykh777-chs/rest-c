#pragma once
// ============================================================================
// МОДУЛЬ INDIVIDUAL: каркас роута.
// Не содержит математики — только вызовы функций варианта.
// ============================================================================

#include <algorithm>
#include <string>
#include "../../lib/httplib.h"
#include "../../database.hpp"
#include "../../json.hpp"
#include "../../routes/auth.hpp"

#include "variant_mine.hpp"
#include "variant_tests.hpp"

namespace Individual {
    using namespace std;
    using namespace httplib;

    inline constexpr char calc_path[] = "/api/v1.1/works/calc-individual";

    inline void init_routes(Server& svr) {

        // ─── POST /works/calc-individual ────────────────────────────────────
        svr.Post(calc_path, [](const Request& req, Response& res) {
            string role, name;
            int uid = Auth::auth(req, role, name);
            if (!uid) { res.status = 401; return; }

            auto in = TaskVariant::parse(req.body);

            string err = TaskVariant::validate(in);
            if (!err.empty()) {
                JObj o; o.str("error", err);
                res.status = 400;
                res.set_content(o.str(), "application/json");
                return;
            }

            auto out = TaskVariant::calculate(in);
            string result = TaskVariant::to_json(out);

            if (!db_run("INSERT INTO works (user_id,datetime,input_json,result_json) "
                        "VALUES (?,?,?,?);",
                        {to_string(uid), now_iso(), req.body, result})) {
                res.status = 500;
                return;
            }
            res.set_content(result, "application/json");
        });

        // ─── GET /works/history-individual ──────────────────────────────────
        svr.Get("/api/v1.1/works/history-individual", [](const Request& req, Response& res) {
            string role, name;
            int uid = Auth::auth(req, role, name);
            if (!uid) { res.status = 401; return; }

            int limit = MAX_HISTORY_LIMIT;
            if (req.has_param("limit")) {
                try {
                    auto value = req.get_param_value("limit");
                    size_t consumed = 0;
                    int count = stoi(value, &consumed);
                    if (consumed == value.size())
                        limit = clamp(count, 1, MAX_HISTORY_LIMIT);
                }
                catch (...) {}
            }

            JArr arr;
            for (auto& r : db_all(
                "SELECT id,datetime,input_json,result_json FROM works "
                "WHERE user_id=? AND instr(result_json, ?) > 0 "
                "ORDER BY id DESC LIMIT ?;",
                {to_string(uid), "\"тип_треугольника\":", to_string(limit)})) {
                JObj o;
                o.int_("id", stoll(r[0]));
                o.str("datetime", r[1]);
                o.raw("input", r[2]);
                o.raw("result", r[3]);
                arr.add(o.str());
            }
            res.set_content(arr.str(), "application/json");
        });

        svr.Get("/api/v1.1/admin/run-tests-individual",
                [](const Request& req, Response& res) {
            string role, name;
            if (!Auth::auth(req, role, name)) { res.status = 401; return; }
            if (!Auth::admin(role)) { res.status = 403; return; }

            int passed = 0;
            JArr cases;
            auto tests = TaskVariant::run_tests();
            for (const auto& test : tests) {
                if (test.passed) ++passed;
                JObj item;
                item.str("name", test.name);
                item.str("status", test.passed ? "PASSED" : "FAILED");
                cases.add(item.str());
            }
            int total = static_cast<int>(tests.size());
            JObj result;
            result.int_("total_tests", total);
            result.int_("passed", passed);
            result.int_("failed", total - passed);
            result.raw("test_cases", cases.str());
            res.set_content(result.str(), "application/json");
        });
    }
}
