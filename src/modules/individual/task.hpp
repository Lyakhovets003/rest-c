#pragma once
// ============================================================================
// МОДУЛЬ INDIVIDUAL: каркас роута.
// Не содержит математики — только вызовы функций варианта.
// ============================================================================

#include <string>
#include "../../lib/httplib.h"
#include "../../database.hpp"
#include "../../json.hpp"
#include "../../routes/auth.hpp"

// ────────────────────────────────────────────────────────────────────────────
// ПОДКЛЮЧИТЕ СВОЙ ВАРИАНТ ЗДЕСЬ (замените одну строку).
// ────────────────────────────────────────────────────────────────────────────
// #include "variant_roi.hpp"
#include "variant_mine.hpp"

namespace Individual {
    using namespace std;
    using namespace httplib;

    inline void init_routes(Server& svr) {

        // ─── POST /works/calc-individual ────────────────────────────────────
        svr.Post("/api/v1.1/works/calc-individual", [](const Request& req, Response& res) {
            string role, name;
            int uid = Auth::auth(req, role, name);
            if (!uid) { res.status = 401; return; }

            auto in = TaskVariant::parse(req.body);

            string err = TaskVariant::validate(in);
            if (!err.empty()) {
                write_log("VALIDATION", err);              // [FIX]
                JObj o; o.str("error", err);
                res.status = 400;
                res.set_content(o.str(), "application/json");
                return;
            }

            auto out = TaskVariant::calculate(in);
            string result = TaskVariant::to_json(out);

            db_run("INSERT INTO works (user_id,datetime,input_json,result_json) "
                   "VALUES (?,?,?,?);",
                   {to_string(uid), now_iso(), req.body, result});
            res.set_content(result, "application/json");
        });

        // ─── GET /admin/run-tests-individual: автотесты модуля варианта ─────
        svr.Get("/api/v1.1/admin/run-tests-individual", [](const Request& req, Response& res) {
            string role, name;
            if (!Auth::auth(req, role, name)) { res.status = 401; return; }
            if (!Auth::admin(role))           { res.status = 403; return; }

            const TaskVariant::Input base{500,100,60, 100,20,40, 25,40,10,20, 150,100,5,3,12};
            auto out = TaskVariant::calculate(base);
            auto bad = [&](double TaskVariant::Input::*field, double value) {
                auto in = base;
                in.*field = value;
                return !TaskVariant::validate(in).empty();
            };
            vector<pair<string,bool>> tests = {
                {"valid input accepted",  TaskVariant::validate(base).empty()},
                {"deal price",            fabs(out.deal.deal_price - 1000) < 1e-6},
                {"npv",                   fabs(out.deal.npv - 29.2568) < 1e-3},
                {"max premium",           fabs(out.max_premium - 28.6571) < 1e-3},
                {"verdict",               out.deal.verdict == 1},
                {"premium out of range",  bad(&TaskVariant::Input::premium, 201)},
                {"zero buyer profit",     bad(&TaskVariant::Input::buyer_profit, 0)},
                {"zero shares",           bad(&TaskVariant::Input::buyer_shares, 0)},
                {"ramp above horizon",    bad(&TaskVariant::Input::ramp, 6)},
                {"missing field",         !TaskVariant::validate(TaskVariant::parse("{}")).empty()},
            };
            int passed = 0;
            JArr cases;
            for (auto& t : tests) {
                passed += t.second;
                JObj c; c.str("name", t.first); c.str("status", t.second ? "PASSED" : "FAILED");
                cases.add(c.str());
            }
            JObj o;
            o.int_("total_tests", tests.size());
            o.int_("passed", passed);
            o.raw("test_cases", cases.str());
            res.set_content(o.str(), "application/json");
        });

        // ─── GET /works/history-individual ──────────────────────────────────
        svr.Get("/api/v1.1/works/history-individual", [](const Request& req, Response& res) {
            string role, name;
            int uid = Auth::auth(req, role, name);
            if (!uid) { res.status = 401; return; }

            int limit = MAX_HISTORY_LIMIT;
            if (req.has_param("limit")) {
                try { limit = min(stoi(req.get_param_value("limit")), limit); }
                catch (...) {}
            }

            JArr arr;
            for (auto& r : db_all(
                "SELECT id,datetime,input_json,result_json FROM works "
                "WHERE user_id=" + to_string(uid) +
                " AND input_json LIKE '%\"buyer_profit\"%'"   // [FIX] только записи варианта
                " ORDER BY id DESC LIMIT " + to_string(limit) + ";")) {
                JObj o;
                o.int_("id", stoll(r[0]));
                o.str("datetime", r[1]);
                o.raw("input", r[2]);
                o.raw("result", r[3]);
                arr.add(o.str());
            }
            res.set_content(arr.str(), "application/json");
        });
    }
}