// The parts of mtl's conditions (stardraft/mod_plugins.h: ExprPart), included by game_mod_test.cpp. A reader of its own gives the
// value of a text for made-up units; the parts must give the same value, before and after each change that the editor can make.
namespace mod_expr {
namespace mp = stardraft::mod_plugins;
using Part = mp::ExprPart;
using K = Part::Kind;

struct Reader {
    const std::string& s;
    unsigned seed;
    size_t p = 0;

    static long long made(const std::string& word, const std::vector<long long>& args, unsigned seed) {
        unsigned h = seed * 2654435761u + 17;
        for (const char c : word) h = (h ^ unsigned(c)) * 16777619u;
        for (const long long a : args) h = (h ^ unsigned(a)) * 16777619u;
        return (h >> 9) % 4;
    }
    static bool yesNo(const std::string& w) { return w == "tech" || w == "burrowed" || w == "cloaked" || w == "completed" || w == "blind" || w == "parasited" || w == "disabled" || w == "building"; }
    void space() { while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) ++p; }
    long long one() {
        space();
        if (s[p] == '!') {
            ++p;
            const size_t from = p;
            const long long v = one();
            return isNumber(from, p) ? ~v : !v;
        }
        if (s[p] == '(') {
            ++p;
            const long long v = level(0);
            space(), ++p;
            return v;
        }
        const size_t from = p;
        if (s[p] == '-' || std::isdigit(uint8_t(s[p]))) {
            ++p;
            while (p < s.size() && std::isalnum(uint8_t(s[p]))) ++p;
            return std::stoll(s.substr(from, p - from), nullptr, 0);
        }
        while (p < s.size() && (std::isalnum(uint8_t(s[p])) || s[p] == '_')) ++p;
        const std::string word = s.substr(from, p - from);
        std::vector<long long> args;
        const size_t back = p;
        space();
        if (p < s.size() && s[p] == '(') {
            ++p, space();
            while (s[p] != ')') {
                args.push_back(level(0));
                space();
                if (s[p] == ',') ++p;
            }
            ++p;
        } else {
            p = back;
        }
        if (word == "true" || word == "false") return word == "true";
        const long long v = made(word, args, seed);
        return yesNo(word) ? v % 2 : v;
    }
    bool isNumber(size_t from, size_t to) const { return mp::numberParts(s.substr(from, to - from)).has_value(); }
    long long level(int l) {  // 0 && ||, 1 compares, 2 | ^ & << >>, 3 + -, 4 * / %
        if (l == 5) return one();
        long long v = level(l + 1);
        for (;;) {
            const size_t back = p;
            space();
            static const std::vector<std::vector<std::string>> ops = {{"&&", "||"}, {"<=", ">=", "==", "!=", "<", ">"}, {"<<", ">>", "|", "^", "&"}, {"+", "-"}, {"*", "/", "%"}};
            std::string op;
            for (const std::string& o : ops[size_t(l)])
                if (op.empty() && s.compare(p, o.size(), o) == 0 && !((o == "|" || o == "&") && s.compare(p + 1, 1, o) == 0) && !((o == "<" || o == ">") && s.compare(p + 1, 1, o) == 0)) op = o;
            if (op.empty()) return p = back, v;
            p += op.size();
            const long long r = level(l + 1);
            v = op == "&&" ? v && r : op == "||" ? v || r : op == "<=" ? v <= r : op == ">=" ? v >= r : op == "==" ? v == r : op == "!=" ? v != r : op == "<" ? v < r : op == ">" ? v > r
              : op == "<<" ? v << (r & 7) : op == ">>" ? v >> (r & 7) : op == "|" ? v | r : op == "^" ? v ^ r : op == "&" ? v & r : op == "+" ? v + r : op == "-" ? v - r : op == "*" ? v * r
              : r == 0 ? 0 : op == "/" ? v / r : v % r;
        }
    }
};
long long textValue(const std::string& s, unsigned seed) {
    Reader r{s, seed};
    const long long v = r.level(0);
    r.space();
    return r.p == s.size() ? v : -999;
}
// The value of a part; `other`: a part with another value.
long long value(const std::string& s, const Part& a, unsigned seed, const Part* other = nullptr, const std::function<long long()>& with = nullptr) {
    if (&a == other) return with();
    const auto each = [&](const Part& b) { return value(s, b, seed, other, with); };
    std::vector<long long> args;
    switch (a.kind) {
    case K::Group: {
        bool v = a.word == "&&";
        for (const Part& b : a.parts) v = a.word == "&&" ? v && each(b) : v || each(b);
        return v != a.negated;
    }
    case K::Flag:
    case K::Word:
        for (const Part& b : a.parts) args.push_back(each(b));
        if (a.word == "true" || a.word == "false") return (a.word == "true") != a.negated;
        return a.kind == K::Word ? Reader::made(a.word, args, seed) : (Reader::made(a.word, args, seed) % 2 != 0) != a.negated;
    case K::Compare: {
        const long long x = each(a.parts[0]), y = each(a.parts[1]);
        const bool v = a.word == "<" ? x < y : a.word == "<=" ? x <= y : a.word == ">" ? x > y : a.word == ">=" ? x >= y : a.word == "==" ? x == y : x != y;
        return v != a.negated;
    }
    case K::Number: return a.number;
    default: return textValue(a.of(s), seed);
    }
}
bool same(const std::string& now, const std::string& s, const Part& root, const Part* other, const std::function<long long(unsigned)>& with) {
    if (!mp::conditionParts(now)) return false;
    for (unsigned seed = 1; seed < 40; ++seed) {
        const long long want = value(s, root, seed, other, [&] { return with(seed); });
        if (textValue(now, seed) != want || value(now, *mp::conditionParts(now), seed) != want) return false;
    }
    return true;
}
void changes(const std::string& s, const Part& root, const Part& a, std::string& bad) {
    const auto want = [&](const char* what, const std::string& now, const std::function<long long(unsigned)>& with) {
        if (bad.empty() && !same(now, s, root, &a, with)) bad = std::string(what) + ": " + now;
    };
    const std::string term = "kills >= 2";
    const auto t = [&](unsigned seed) { return textValue(term, seed); };
    const auto old = [&](unsigned seed) { return value(s, a, seed); };
    if (bad.empty() && mp::withPart(s, a, a.of(s)) != s) bad = "the place of " + a.of(s);
    const bool number = a.kind == K::Number || a.kind == K::Word;
    if (number) want("a number", mp::withPart(s, a, "-7"), [](unsigned) { return -7; }), want("a word", mp::withPart(s, a, "deaths(player, 3)"), [](unsigned seed) { return textValue("deaths(player, 3)", seed); });
    if (a.kind == K::Compare) {
        for (const char* op : {"<", "<=", ">", ">=", "==", "!="}) {
            Part b = a;
            b.word = op;
            want("a comparison", mp::withPartWord(s, a, op), [&](unsigned seed) { return value(s, b, seed); });
        }
    }
    if (a.kind == K::Compare || a.kind == K::Flag || a.kind == K::Group) {
        for (const bool n : {false, true}) {
            const std::string now = mp::withNegated(s, a, n);
            want("not", now, [&](unsigned seed) { return n == a.negated ? old(seed) : !old(seed); });
        }
        for (const bool all : {false, true}) want("another beside", mp::withAlternative(s, a, term, all), [&](unsigned seed) { return all ? old(seed) && t(seed) : old(seed) || t(seed); });
    }
    if (a.kind == K::Group) {
        want("one more", mp::withTerm(s, a, term), [&](unsigned seed) {
            const bool v = (old(seed) != 0) != a.negated;
            return (a.word == "&&" ? v && t(seed) : v || t(seed)) != a.negated;
        });
        for (const bool all : {false, true}) {
            Part b = a;
            b.word = all ? "&&" : "||";
            want("and, or", mp::withJoin(s, a, all), [&](unsigned seed) { return value(s, b, seed); });
        }
        for (size_t k = 0; k < a.parts.size(); ++k) {
            Part b = a;
            b.parts.erase(b.parts.begin() + std::ptrdiff_t(k));
            want("one away", mp::withoutTerm(s, a, k), [&](unsigned seed) { return value(s, b, seed); });
        }
    } else if (&a == &root) {
        want("the second", mp::withTerm(s, a, term), [&](unsigned seed) { return old(seed) && t(seed); });
    }
    for (const Part& b : a.parts) changes(s, root, b, bad);
}

// A condition made by chance: the same `seed`, the same text.
struct Maker {
    unsigned x;
    unsigned next(unsigned n) { return x = x * 1664525u + 1013904223u, (x >> 11) % n; }
    std::string gap() { return std::string(next(3) ? 1 : next(3), next(6) ? ' ' : '\t'); }
    std::string number(int deep) {
        static const char* const words[] = {"hitpoints", "energy", "unit_id", "player", "kills", "tileset ( )"};
        switch (next(deep > 0 ? 8 : 3)) {
        case 0: return std::to_string(int(next(5)) - 1);
        case 1: return next(2) ? "0x1F" : "2";
        case 2: return words[next(6)];
        case 3: return "deaths" + gap() + "(" + gap() + number(deep - 1) + "," + gap() + number(deep - 1) + " )";
        case 4: return "upgrade(player, " + std::to_string(next(9)) + ")";
        case 5: return "(" + gap() + number(deep - 1) + gap() + ")";
        case 6: return "(" + number(deep - 1) + " " + (next(2) ? "+" : "*") + " " + number(deep - 1) + ")";
        default: return "attack_range(" + number(deep - 1) + ")";
        }
    }
    std::string condition(int deep) {
        static const char* const flags[] = {"burrowed", "cloaked", "completed", "tech(player, 5)", "blind", "true"};
        static const char* const ops[] = {"<", "<=", ">", ">=", "==", "!="};
        switch (next(deep > 0 ? 8 : 4)) {
        case 0: return flags[next(6)];
        case 1: return std::string("!") + flags[next(6)];
        case 2: return number(deep) + gap() + ops[next(6)] + " " + number(deep);
        case 3: return std::string(flags[next(5)]) + (next(2) ? " == " : " != ") + (next(2) ? "true" : "false");
        case 4: return "(" + gap() + condition(deep - 1) + gap() + ")";
        case 5: return "!(" + condition(deep - 1) + ")";
        default: {
            const char* op = next(2) ? "&&" : "||";
            std::string out = "(" + gap() + condition(deep - 1);
            for (unsigned n = 1 + next(3); n; --n) out += gap() + op + gap() + condition(deep - 1);
            return out + ")";
        }
        }
    }
};

void run() {
    std::vector<std::string> all = {
        "burrowed", "!burrowed", "true", "hitpoints < 40", "hitpoints<40", "hitpoints  <\t40  ", "(hitpoints_percent < 25)", "deaths (0, 33) == 1", "deaths (0, 33) == 0 && upgrade(player, 55) == 0",
        "(kills < 3 && kills > 1) || (energy < 3 && energy > 1)", "burrowed == false", "building == true && kills != 1", "burrowed != true || !cloaked == false", "burrowed == cloaked", "!(burrowed == false)",
        "!(kills > 2)", "(!(kills > 2))", "!!burrowed", "!(!(kills > 1))", "(!(kills > 1 || blind)) && cloaked", "tech(player, 5) && !tech( 3 , 6 )", "dat(0, 0x16, unit_id) & 0x00010000 != 0",
        "(unit_id == 65 || unit_id == 66 || unit_id == 67) && shields_percent > 2", "kills + 2 * 3 < energy - 1", "((kills)) > (2)", "!kills == 3", "0x10 > kills", "-1 < kills", "(kills > 1) == true",
        "blind || blind || blind", "((blind && cloaked))", "player() == 2 && blind", "min(kills, 3) >= clamp(energy, 1, 2)", "(blind || cloaked) && (kills > 2 || !(parasited && disabled))"};
    for (unsigned k = 1; k <= 400; ++k) {
        Maker m{k * 7919};
        std::string s = m.condition(3);
        if (s[0] == '(' && k % 3 == 0) s += " && " + m.condition(2);
        all.push_back(s);
    }
    size_t failed = 0;
    std::string first;
    for (const std::string& s : all) {
        const auto root = mp::conditionParts(s);
        std::string bad = !root ? "not read" : "";
        if (root)
            for (unsigned seed = 1; seed < 40 && bad.empty(); ++seed)
                if (value(s, *root, seed) != textValue(s, seed)) bad = "another value";
        if (bad.empty()) changes(s, *root, *root, bad);
        if (!bad.empty() && !failed++) first = s + "   " + bad;
    }
    check(!failed, "mtl: the parts of " + std::to_string(all.size()) + " conditions, with each change", std::to_string(failed) + ": " + first);
    const auto kind = [](const char* s) { const auto a = mp::conditionParts(s); return a ? int(a->kind) : -1; };
    check(kind("hitpoints < 40") == int(K::Compare) && kind("burrowed == false") == int(K::Flag) && kind("blind && cloaked") == int(K::Group) && kind("blind == cloaked") == int(K::Text) && kind("hitpoints") == -1 &&
              kind("blind && ") == -1 && kind("blind && cloaked || disabled") == -1 && kind("") == -1 && kind("kills > 1 == true") == -1 && mp::conditionParts("burrowed == false")->negated && mp::numberParts("5 + kills")->kind == K::Text && mp::numberParts("-5")->number == -5 && mp::numberParts("0x1F")->number == 31,
          "mtl: the kinds of the parts");
    const auto n = [](const char* s) { const auto a = mp::numberParts(s); return a && a->kind == K::Number ? a->number : 99; };
    check(n("0xFFFFFFF6") == -10 && n("-0xFFFFFFF6") == 10 && n("0x80000000") == -2147483648LL && n("0x7FFFFFFF") == 2147483647 && n("-10") == -10 && !mp::numberParts("4294967285") &&
              mp::lineProblemOf("aura", "hp_regen", "0xFFFFFFF6").empty() && !mp::lineProblemOf("aura", "hp_regen", "4294967285").empty() && mp::lineProblemOf("aura", "hp_regen", "-11").empty(),
          "mtl: a number has 32 bits with a sign");
    const auto part = [](const char* s, size_t k) { return mp::withTuplePart(s, k, "9"); };
    check(part("(0.3333, 3.0, 1)", 1) == "(0.3333, 9, 1)" && part("( 0.3333,3.0 ,1.25 )", 0) == "( 9,3.0 ,1.25 )" && part("(1, 2, 3)", 2) == "(1, 2, 9)" && part("(min(1, 2), kills, 3,)", 0) == "(9, kills, 3,)" &&
              part("(min(1, 2), kills, 3,)", 1) == "(min(1, 2), 9, 3,)" && part("(1, 2, 3,)", 3) == "(1, 2, 3,)" && part("(1, 2)", 2) == "(1, 2)" && part("none", 0) == "none",
          "mtl: one part of a color, the rest of the text stays");
    // The line of a condition in the file: the rest stays as it is.
    const std::string ini = "; a = b\r\n[upgrade.1.level.0]\r\nunits = 1\r\n# the condition\r\n  condition  =  hitpoints<40 && ( !burrowed )  \r\nhp_regen = 2 ; 3\r\n";
    const auto line = mp::sections(ini)[0].lines[1];
    const auto root = mp::conditionParts(line.value);
    const std::string now = mp::withLineValue(ini, line.line, mp::withPart(line.value, root->parts[0].parts[1], "80"));
    check(now == "; a = b\r\n[upgrade.1.level.0]\r\nunits = 1\r\n# the condition\r\n  condition  = hitpoints<80 && ( !burrowed )\r\nhp_regen = 2 ; 3\r\n", "mtl: a change in a condition keeps the other lines", now);
}
}  // namespace mod_expr
