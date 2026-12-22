// Калькулятор эффективности слияний и поглощений.
// Курсовая работа по дисциплине «Программирование», язык C++ (стандарт C++11 и выше).
// Сборка: g++ -std=c++11 -Wall -Wextra mna.cpp -o mna
// Запуск: mna [--echo]   (--echo дублирует введённые строки в вывод)
// Денежные суммы — в млн руб., число акций — в млн шт., цена акции — в руб.

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// ---------------------------------------------------------------- константы
const double MAX_MONEY = 1e7;        // наибольшая денежная сумма, млн руб.
const double MIN_SHARES = 0.001;     // наименьшее число акций, млн шт.
const double MAX_SHARES = 1e5;       // наибольшее число акций, млн шт.
const double MIN_PRICE = 0.01;       // наименьшая цена акции, руб.
const double MAX_PRICE = 1e6;        // наибольшая цена акции, руб.
const double MAX_PREMIUM = 200.0;    // наибольшая премия к рыночной цене, %
const double MAX_DEBT_RATE = 50.0;   // наибольшая ставка по заёмным средствам, %
const double MAX_TAX = 60.0;         // наибольшая ставка налога на прибыль, %
const double MAX_DISCOUNT = 100.0;   // наибольшая ставка дисконтирования, %
const int MAX_HORIZON = 20;          // наибольший горизонт оценки, лет
const int MAX_ATTEMPTS = 10;         // допустимое число неверных пунктов меню подряд
const int PREMIUM_COUNT = 5;         // число вариантов премии в сравнении
const double PREMIUMS[PREMIUM_COUNT] = {0.0, 10.0, 20.0, 30.0, 40.0};  // варианты премии, %
const double EPS = 1e-9;             // допуск при сравнении вещественных чисел

bool g_echo = false;  // признак дублирования ввода в вывод

// ---------------------------------------------------------------- структуры
struct Company {
    double profit;  // чистая прибыль за год, млн руб.
    double shares;  // число акций, млн шт.
    double price;   // рыночная цена акции, руб.
};

struct Terms {
    double premium;    // премия к рыночной цене цели, %
    double cashShare;  // доля оплаты денежными средствами, %
    double debtRate;   // ставка по заёмным средствам для оплаты, %
    double tax;        // ставка налога на прибыль, %
};

struct Synergy {
    double annual;       // годовая синергия до налога при полном эффекте, млн руб.
    double integration;  // разовые затраты на интеграцию, млн руб.
    int horizon;         // горизонт оценки, лет
    int ramp;            // лет до выхода синергии на полный эффект
    double discount;     // ставка дисконтирования, %
};

struct Model {
    Company buyer;   // покупатель
    Company target;  // цель поглощения
    Terms terms;     // условия сделки
    Synergy syn;     // синергия и оценка
};

struct Deal {
    double mktCap;          // рыночная стоимость цели, млн руб.
    double offerPrice;      // предлагаемая цена акции цели, руб.
    double price;           // цена сделки, млн руб.
    double premiumAmount;   // переплата над рынком, млн руб.
    double cash;            // оплата деньгами, млн руб.
    double stock;           // оплата акциями, млн руб.
    double newShares;       // новые акции покупателя, млн шт.
    double debtCost;        // проценты по заёмным средствам после налога, млн руб./год
    double eps0;            // прибыль на акцию покупателя до сделки, руб.
    double pvSyn;           // приведённая стоимость синергии после налога, млн руб.
    double npv;             // чистая приведённая стоимость сделки, млн руб.
    std::vector<double> synYear;     // синергия после налога по годам, млн руб.
    std::vector<double> profitYear;  // чистая прибыль объединённой компании по годам, млн руб.
    std::vector<double> epsYear;     // прибыль на акцию по годам, руб.
    std::vector<double> accrYear;    // прирост прибыли на акцию по годам, доля
};

// ------------------------------------------------------ служебные функции
std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

// Число с пробелами между тройками цифр и заданным числом знаков после точки.
std::string fmt(double v, int digits) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(digits) << std::fabs(v);
    std::string s = os.str();
    size_t dot = s.find('.');
    std::string ip = (dot == std::string::npos) ? s : s.substr(0, dot);
    std::string fp = (dot == std::string::npos) ? "" : s.substr(dot);
    std::string out;
    int cnt = 0;
    for (int i = (int)ip.size() - 1; i >= 0; --i) {
        out.insert(out.begin(), ip[i]);
        if (++cnt % 3 == 0 && i > 0) out.insert(out.begin(), ' ');
    }
    if (v < -EPS) out = "-" + out;
    return out + fp;
}

// Граница диапазона для приглашения: целые с пробелами, дробные как есть.
std::string rangeText(double v) {
    if (v == std::floor(v)) return fmt(v, 0);
    std::ostringstream os;
    os << v;
    return os.str();
}

// Длина строки UTF-8 в символах (байты продолжения 10xxxxxx не считаются).
int len(const std::string& s) {
    int n = 0;
    for (size_t i = 0; i < s.size(); ++i)
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) ++n;
    return n;
}

// Выравнивание строки вправо до заданной ширины (не меньше одного пробела слева).
std::string cell(const std::string& s, int width) {
    if (len(s) >= width) return " " + s;
    return std::string(width - len(s), ' ') + s;
}

// ------------------------------------------------------------------- ввод
bool readLine(std::string& s) {
    if (!std::getline(std::cin, s)) return false;
    if (!s.empty() && s[s.size() - 1] == '\r') s.erase(s.size() - 1);
    if (g_echo) std::cout << s << "\n";
    return true;
}

// Разбор целого числа: 0 - верно, 1 - пусто, 2 - не число, 3 - вне диапазона.
int parseInteger(const std::string& text, long long lo, long long hi, long long& value) {
    std::string t = trim(text);
    if (t.empty()) return 1;
    errno = 0;
    char* end = NULL;
    long long v = std::strtoll(t.c_str(), &end, 10);
    if (*end != '\0') return 2;
    if (errno == ERANGE || v < lo || v > hi) return 3;
    value = v;
    return 0;
}

// Разбор вещественного числа (точка или запятая): коды как в parseInteger.
int parseNumber(const std::string& text, double lo, double hi, double& value) {
    std::string t = trim(text);
    if (t.empty()) return 1;
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] == ',') t[i] = '.';
        if (std::string("+-.0123456789eE").find(t[i]) == std::string::npos) return 2;
    }
    errno = 0;
    char* end = NULL;
    double v = std::strtod(t.c_str(), &end);
    if (*end != '\0' || !std::isfinite(v)) return (errno == ERANGE) ? 3 : 2;
    if (v < lo - EPS || v > hi + EPS) return 3;
    value = v;
    return 0;
}

void printInputError(int code) {
    if (code == 1) std::cout << "Ошибка: пустой ввод.\n";
    else if (code == 2) std::cout << "Ошибка: нужно число.\n";
    else std::cout << "Ошибка: значение вне допустимого диапазона.\n";
}

bool readInteger(const std::string& prompt, long long lo, long long hi, long long& value) {
    for (;;) {
        std::cout << prompt << " (" << lo << "..." << hi << "): ";
        std::string line;
        if (!readLine(line)) return false;
        int code = parseInteger(line, lo, hi, value);
        if (code == 0) return true;
        printInputError(code);
    }
}

bool readNumber(const std::string& prompt, double lo, double hi, double& value) {
    for (;;) {
        std::cout << prompt << " (" << rangeText(lo) << "..." << rangeText(hi) << "): ";
        std::string line;
        if (!readLine(line)) return false;
        int code = parseNumber(line, lo, hi, value);
        if (code == 0) return true;
        printInputError(code);
    }
}

bool readCompany(const std::string& who, Company& c) {
    if (!readNumber(who + ": чистая прибыль, млн руб.", 0, MAX_MONEY, c.profit)) return false;
    if (!readNumber(who + ": число акций, млн шт.", MIN_SHARES, MAX_SHARES, c.shares)) return false;
    if (!readNumber(who + ": цена акции, руб.", MIN_PRICE, MAX_PRICE, c.price)) return false;
    return true;
}

bool readTerms(Terms& t) {
    if (!readNumber("Премия к рыночной цене цели, %", 0, MAX_PREMIUM, t.premium)) return false;
    if (!readNumber("Доля оплаты деньгами, %", 0, 100, t.cashShare)) return false;
    if (!readNumber("Ставка по заёмным средствам, %", 0, MAX_DEBT_RATE, t.debtRate)) return false;
    if (!readNumber("Ставка налога на прибыль, %", 0, MAX_TAX, t.tax)) return false;
    return true;
}

bool readSynergy(Synergy& s) {
    long long h = 0, r = 0;
    if (!readNumber("Годовая синергия до налога, млн руб.", 0, MAX_MONEY, s.annual)) return false;
    if (!readNumber("Разовые затраты на интеграцию, млн руб.", 0, MAX_MONEY, s.integration)) return false;
    if (!readInteger("Горизонт оценки, лет", 1, MAX_HORIZON, h)) return false;
    s.horizon = (int)h;
    if (!readInteger("Лет до полного эффекта синергии", 1, s.horizon, r)) return false;
    s.ramp = (int)r;
    if (!readNumber("Ставка дисконтирования, %", 0, MAX_DISCOUNT, s.discount)) return false;
    return true;
}

bool inputData(Model& m) {
    std::cout << "Введите исходные данные.\n";
    if (!readCompany("Покупатель", m.buyer)) return false;
    if (!readCompany("Цель", m.target)) return false;
    if (!readTerms(m.terms)) return false;
    if (!readSynergy(m.syn)) return false;
    return true;
}

// Проверка: у покупателя есть прибыль, иначе прибыль на акцию не определена.
bool hasBase(const Model& m) {
    return m.buyer.profit > EPS;
}

// ------------------------------------------------------------------ расчёт
// Показатели сделки при заданной премии по формулам (2.1)-(2.7).
Deal calcDeal(const Model& m, double premium) {
    Deal d;
    double taxK = 1.0 - m.terms.tax / 100.0;
    d.mktCap = m.target.shares * m.target.price;
    d.offerPrice = m.target.price * (1.0 + premium / 100.0);
    d.price = m.target.shares * d.offerPrice;
    d.premiumAmount = d.mktCap * premium / 100.0;
    d.cash = d.price * m.terms.cashShare / 100.0;
    d.stock = d.price - d.cash;
    d.newShares = d.stock / m.buyer.price;
    d.debtCost = d.cash * m.terms.debtRate / 100.0 * taxK;
    d.eps0 = m.buyer.profit / m.buyer.shares;
    d.pvSyn = 0.0;
    for (int j = 1; j <= m.syn.horizon; ++j) {
        double share = j >= m.syn.ramp ? 1.0 : (double)j / m.syn.ramp;
        double syn = m.syn.annual * share * taxK;
        double profit = m.buyer.profit + m.target.profit - d.debtCost + syn;
        double eps = profit / (m.buyer.shares + d.newShares);
        d.synYear.push_back(syn);
        d.profitYear.push_back(profit);
        d.epsYear.push_back(eps);
        d.accrYear.push_back(eps / d.eps0 - 1.0);
        d.pvSyn += syn / std::pow(1.0 + m.syn.discount / 100.0, j);
    }
    d.npv = d.pvSyn - m.syn.integration - d.premiumAmount;
    return d;
}

// Оценка сделки: 1 - стоимость и прибыль на акцию растут, 2 - стоимость растёт,
// прибыль на акцию разводняется, 3 - прибыль на акцию растёт, стоимость разрушается,
// 4 - оба показателя ухудшаются.
int judgeDeal(const Deal& d) {
    bool value = d.npv > EPS;
    bool accretive = d.accrYear[0] > EPS;
    if (value) return accretive ? 1 : 2;
    return accretive ? 3 : 4;
}

// Наибольшая премия, при которой NPV не меньше нуля (формула 2.8); false, если её нет.
bool maxPremium(const Model& m, const Deal& d, double& value) {
    double room = d.pvSyn - m.syn.integration;
    if (room <= EPS) return false;
    value = 100.0 * room / d.mktCap;
    return true;
}

// ------------------------------------------------------------------ вывод
void printMenu() {
    std::cout << "\n=== Эффективность слияния ===\n"
              << "1 - цена сделки и структура оплаты\n"
              << "2 - прибыль на акцию по годам\n"
              << "3 - NPV синергии и наибольшая премия\n"
              << "4 - заключение по сделке\n"
              << "5 - сравнение вариантов премии\n"
              << "0 - выход\n"
              << "Ваш выбор: ";
}

void printPrice(const Model& m) {
    Deal d = calcDeal(m, m.terms.premium);
    std::cout << "\nЦена сделки и структура оплаты\n"
              << "Рыночная стоимость цели:      " << fmt(d.mktCap, 2) << " млн руб.\n"
              << "Предлагаемая цена акции:      " << fmt(d.offerPrice, 2) << " руб.\n"
              << "Цена сделки:                  " << fmt(d.price, 2) << " млн руб.\n"
              << "Премия над рынком:            " << fmt(d.premiumAmount, 2) << " млн руб.\n"
              << "Оплата деньгами:              " << fmt(d.cash, 2) << " млн руб.\n"
              << "Оплата акциями:               " << fmt(d.stock, 2) << " млн руб.\n"
              << "Новые акции покупателя:       " << fmt(d.newShares, 3) << " млн шт.\n"
              << "Проценты после налога в год:  " << fmt(d.debtCost, 2) << " млн руб.\n";
}

void printEps(const Model& m) {
    Deal d = calcDeal(m, m.terms.premium);
    std::cout << "\nПрибыль на акцию по годам (до сделки " << fmt(d.eps0, 4) << " руб.)\n";
    std::cout << cell("Год", 4) << cell("Синергия, млн", 15) << cell("Прибыль, млн", 15) << cell("На акцию, руб.", 16)
              << cell("Прирост, %", 12) << "\n";
    for (size_t j = 0; j < d.epsYear.size(); ++j) {
        std::cout << cell(std::to_string(j + 1), 4) << cell(fmt(d.synYear[j], 2), 15) << cell(fmt(d.profitYear[j], 2), 15)
                  << cell(fmt(d.epsYear[j], 4), 16) << cell(fmt(100.0 * d.accrYear[j], 2), 12) << "\n";
    }
}

void printNpv(const Model& m) {
    Deal d = calcDeal(m, m.terms.premium);
    double best = 0.0;
    std::cout << "\nЧистая приведённая стоимость сделки\n"
              << "Синергия после налога (PV):   " << fmt(d.pvSyn, 2) << " млн руб.\n"
              << "Затраты на интеграцию:        " << fmt(m.syn.integration, 2) << " млн руб.\n"
              << "Премия над рынком:            " << fmt(d.premiumAmount, 2) << " млн руб.\n"
              << "NPV сделки:                   " << fmt(d.npv, 2) << " млн руб.\n";
    if (maxPremium(m, d, best))
        std::cout << "Наибольшая премия с NPV ≥ 0:  " << fmt(best, 2) << "%\n";
    else
        std::cout << "Наибольшей премии нет: синергия не покрывает затраты на интеграцию.\n";
}

void printVerdict(const Model& m) {
    Deal d = calcDeal(m, m.terms.premium);
    std::cout << "\nЗаключение по сделке\n"
              << "NPV сделки:                   " << fmt(d.npv, 2) << " млн руб.\n"
              << "Прирост прибыли на акцию в 1-й год: " << fmt(100.0 * d.accrYear[0], 2) << "%\n";
    switch (judgeDeal(d)) {
        case 1:
            std::cout << "Сделка создаёт стоимость, прибыль на акцию растёт.\n";
            break;
        case 2:
            std::cout << "Сделка создаёт стоимость, но прибыль на акцию разводняется.\n";
            break;
        case 3:
            std::cout << "Прибыль на акцию растёт, но премия разрушает стоимость.\n";
            break;
        default:
            std::cout << "Сделка разрушает стоимость и разводняет прибыль на акцию.\n";
            break;
    }
}

void printPremiums(const Model& m) {
    std::cout << "\nСравнение вариантов премии\n";
    std::cout << cell("Премия, %", 10) << cell("Цена, млн руб.", 16) << cell("NPV, млн руб.", 16)
              << cell("Прирост 1-го года, %", 22) << cell("Вывод", 7) << "\n";
    for (int i = 0; i < PREMIUM_COUNT; ++i) {
        Deal d = calcDeal(m, PREMIUMS[i]);
        std::cout << cell(fmt(PREMIUMS[i], 0), 10) << cell(fmt(d.price, 2), 16) << cell(fmt(d.npv, 2), 16)
                  << cell(fmt(100.0 * d.accrYear[0], 2), 22) << cell(std::to_string(judgeDeal(d)), 7) << "\n";
    }
    std::cout << "Вывод: 1 - стоимость и прибыль на акцию растут; 2 - стоимость растёт, прибыль на акцию падает;\n"
              << "       3 - прибыль на акцию растёт, стоимость падает; 4 - оба показателя падают.\n";
}

// -------------------------------------------------------------------- main
int main(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--echo") {
            g_echo = true;
        } else {
            std::cout << "Использование: mna [--echo]\n";
            return 1;
        }
    }
    Model m;
    if (!inputData(m)) {
        std::cout << "\nВвод прерван.\n";
        return 1;
    }
    if (!hasBase(m)) {
        std::cout << "Ошибка: чистая прибыль покупателя равна нулю, прибыль на акцию не определена.\n";
        return 3;
    }
    int badChoices = 0;
    for (;;) {
        printMenu();
        std::string line;
        if (!readLine(line)) {
            std::cout << "\nВвод прерван.\n";
            return 1;
        }
        long long choice = -1;
        if (parseInteger(line, 0, 5, choice) != 0) choice = -1;
        switch (choice) {
            case 1: printPrice(m); badChoices = 0; break;
            case 2: printEps(m); badChoices = 0; break;
            case 3: printNpv(m); badChoices = 0; break;
            case 4: printVerdict(m); badChoices = 0; break;
            case 5: printPremiums(m); badChoices = 0; break;
            case 0:
                std::cout << "Работа завершена.\n";
                return 0;
            default:
                ++badChoices;
                std::cout << "Неверный пункт меню. Введите число от 0 до 5.\n";
                if (badChoices >= MAX_ATTEMPTS) {
                    std::cout << "Слишком много неверных вводов подряд, работа завершена.\n";
                    return 2;
                }
                break;
        }
    }
}
