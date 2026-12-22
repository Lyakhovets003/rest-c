#pragma once
// Вариант: калькулятор эффективности слияний и поглощений.
// Суммы - млн руб., акции - млн шт., цена акции - руб., ставки - %.

#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>
#include <vector>
#include "../../json.hpp"

namespace TaskVariant {

    const double EPS = 1e-9;

    struct Input {
        double buyer_profit, buyer_shares, buyer_price;
        double target_profit, target_shares, target_price;
        double premium, cash_share, debt_rate, tax;
        double synergy, integration_cost, horizon, ramp, discount;
    };

    struct Deal {
        double offer_price, deal_price, premium_amount, cash, stock;
        double new_shares, debt_cost, eps_before, pv_synergy, npv;
        std::vector<double> eps_year, accretion_year;   // прирост в %
        int verdict;
    };

    struct Output {
        Deal deal;
        bool has_max_premium;
        double max_premium;
        std::vector<double> premiums;
        std::vector<Deal> compare;
    };

    // Отсутствующее или нечисловое поле получает NaN и не проходит validate().
    inline Input parse(const std::string& body) {
        auto get = [&](const std::string& key) -> double {
            const double bad = std::numeric_limits<double>::quiet_NaN();
            auto p = body.find("\"" + key + "\"");
            if (p == std::string::npos) return bad;
            p = body.find_first_not_of(" \t\r\n", p + key.size() + 2);
            if (p == std::string::npos || body[p] != ':') return bad;
            const char* start = body.c_str() + p + 1;
            char* end = nullptr;
            double v = std::strtod(start, &end);
            if (end == start) return bad;
            while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') ++end;
            return (*end == ',' || *end == '}') ? v : bad;
        };
        return Input{
            get("buyer_profit"), get("buyer_shares"), get("buyer_price"),
            get("target_profit"), get("target_shares"), get("target_price"),
            get("premium"), get("cash_share"), get("debt_rate"), get("tax"),
            get("synergy"), get("integration_cost"), get("horizon"), get("ramp"),
            get("discount")};
    }

    inline std::string validate(const Input& in) {
        std::string err;
        auto check = [&](const char* name, double v, double lo, double hi) {
            if (!err.empty()) return;
            if (!std::isfinite(v))
                err = std::string(name) + " is missing or not a number";
            else if (v < lo || v > hi) {
                std::ostringstream os;
                os << std::setprecision(10) << name << " must be in [" << lo << ", " << hi << "]";
                err = os.str();
            }
        };
        check("buyer_profit", in.buyer_profit, 0, 1e7);
        check("buyer_shares", in.buyer_shares, 0.001, 1e5);
        check("buyer_price", in.buyer_price, 0.01, 1e6);
        check("target_profit", in.target_profit, 0, 1e7);
        check("target_shares", in.target_shares, 0.001, 1e5);
        check("target_price", in.target_price, 0.01, 1e6);
        check("premium", in.premium, 0, 200);
        check("cash_share", in.cash_share, 0, 100);
        check("debt_rate", in.debt_rate, 0, 50);
        check("tax", in.tax, 0, 60);
        check("synergy", in.synergy, 0, 1e7);
        check("integration_cost", in.integration_cost, 0, 1e7);
        check("horizon", in.horizon, 1, 20);
        check("ramp", in.ramp, 1, 20);
        check("discount", in.discount, 0, 100);
        if (!err.empty()) return err;
        if (in.buyer_profit <= EPS) return "buyer_profit must be > 0";
        if (in.horizon != std::floor(in.horizon)) return "horizon must be an integer";
        if (in.ramp != std::floor(in.ramp)) return "ramp must be an integer";
        if (in.ramp > in.horizon) return "ramp must not exceed horizon";
        return "";
    }

    // Показатели сделки при заданной премии.
    inline Deal calcDeal(const Input& in, double premium) {
        Deal d{};
        double tax_k = 1.0 - in.tax / 100.0;
        d.offer_price = in.target_price * (1.0 + premium / 100.0);
        d.deal_price = in.target_shares * d.offer_price;
        d.premium_amount = in.target_shares * in.target_price * premium / 100.0;
        d.cash = d.deal_price * in.cash_share / 100.0;
        d.stock = d.deal_price - d.cash;
        d.new_shares = d.stock / in.buyer_price;
        d.debt_cost = d.cash * in.debt_rate / 100.0 * tax_k;
        d.eps_before = in.buyer_profit / in.buyer_shares;

        for (int j = 1; j <= static_cast<int>(in.horizon); ++j) {
            double share = j >= in.ramp ? 1.0 : j / in.ramp;
            double syn = in.synergy * share * tax_k;
            double profit = in.buyer_profit + in.target_profit - d.debt_cost + syn;
            double eps = profit / (in.buyer_shares + d.new_shares);
            d.eps_year.push_back(eps);
            d.accretion_year.push_back((eps / d.eps_before - 1.0) * 100.0);
            d.pv_synergy += syn / std::pow(1.0 + in.discount / 100.0, j);
        }
        d.npv = d.pv_synergy - in.integration_cost - d.premium_amount;

        bool value = d.npv > EPS;
        bool accretive = d.accretion_year[0] > EPS;
        d.verdict = value ? (accretive ? 1 : 2) : (accretive ? 3 : 4);
        return d;
    }

    inline Output calculate(const Input& in) {
        Output out{};
        out.deal = calcDeal(in, in.premium);
        double room = out.deal.pv_synergy - in.integration_cost;
        out.has_max_premium = room > EPS;
        if (out.has_max_premium)
            out.max_premium = 100.0 * room / (in.target_shares * in.target_price);
        out.premiums = {0, 10, 20, 30, 40};
        for (double p : out.premiums) out.compare.push_back(calcDeal(in, p));
        return out;
    }

    inline std::string number(double v) {
        std::ostringstream os;
        os << std::setprecision(10) << v;
        return os.str();
    }

    inline std::string to_json(const Output& out) {
        const Deal& d = out.deal;
        static const char* TEXT[] = {
            "Сделка создаёт стоимость, прибыль на акцию растёт",
            "Сделка создаёт стоимость, но прибыль на акцию разводняется",
            "Прибыль на акцию растёт, но премия разрушает стоимость",
            "Сделка разрушает стоимость и разводняет прибыль на акцию"};

        JObj o;
        auto put = [&](const char* k, double v) { o.raw(k, number(v)); };
        put("offer_price", d.offer_price);
        put("deal_price", d.deal_price);
        put("premium_amount", d.premium_amount);
        put("cash", d.cash);
        put("stock", d.stock);
        put("new_shares", d.new_shares);
        put("debt_cost", d.debt_cost);
        put("eps_before", d.eps_before);

        JArr years;
        for (size_t j = 0; j < d.eps_year.size(); ++j) {
            JObj y;
            y.int_("year", j + 1);
            y.raw("eps", number(d.eps_year[j]));
            y.raw("accretion", number(d.accretion_year[j]));
            years.add(y.str());
        }
        o.raw("years", years.str());

        put("pv_synergy", d.pv_synergy);
        put("npv", d.npv);
        if (out.has_max_premium) put("max_premium", out.max_premium);
        else o.null_("max_premium");
        o.int_("verdict", d.verdict);
        o.str("verdict_text", TEXT[d.verdict - 1]);

        JArr compare;
        for (size_t i = 0; i < out.compare.size(); ++i) {
            JObj c;
            c.raw("premium", number(out.premiums[i]));
            c.raw("deal_price", number(out.compare[i].deal_price));
            c.raw("npv", number(out.compare[i].npv));
            c.raw("accretion_year1", number(out.compare[i].accretion_year[0]));
            c.int_("verdict", out.compare[i].verdict);
            compare.add(c.str());
        }
        o.raw("premium_compare", compare.str());
        return o.str();
    }

} // namespace TaskVariant
