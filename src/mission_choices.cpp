// A mission's choices, staredit\briefing.ini, and what its players can use, staredit\availability.ini (stardraft/mission_choices.h).
#include "stardraft/mission_choices.h"

#include <algorithm>
#include <charconv>

namespace stardraft {
namespace {

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
// The line without its comment. A name can have a # in it when no space is before it.
size_t commentAt(const std::string& l) {
    for (size_t i = 0; i < l.size(); ++i)
        if ((l[i] == '#' || l[i] == ';') && (!i || l[i - 1] == ' ' || l[i - 1] == '\t')) return i;
    return std::string::npos;
}
std::string bare(const std::string& l) { return trim(l.substr(0, commentAt(l))); }

// Reads the parts of a line, one after the other; `ok` is false from the first that is not there.
struct Parts {
    const std::string& s;
    size_t at = 0;
    bool ok = true;
    void space() { while (at < s.size() && (s[at] == ' ' || s[at] == '\t')) ++at; }
    int number() {
        space();
        int v = 0;
        const auto r = std::from_chars(s.data() + std::min(at, s.size()), s.data() + s.size(), v);
        if (r.ec != std::errc()) return ok = false, 0;
        return at = size_t(r.ptr - s.data()), v;
    }
    bool is(char c) {
        space();
        if (at >= s.size() || s[at] != c) return false;
        return ++at, true;
    }
    void need(char c) { ok = is(c) && ok; }
    bool done() { return space(), ok && at >= s.size(); }
    std::vector<int> list() {
        std::vector<int> v;
        need('[');
        while (ok && !is(']')) {
            if (!v.empty()) need(',');
            v.push_back(number());
        }
        return v;
    }
};

ChoiceEffect effectOf(const std::string& text, int line) {
    ChoiceEffect e;
    e.line = line, e.text = text;
    const size_t word = text.find_first_of(" \t");
    const std::string what = text.substr(0, word);
    if (word == std::string::npos) return e;
    ChoiceEffect r = e;
    Parts p{text, word};
    r.id = p.number();
    if (what == "deaths") r.kind = ChoiceEffect::Kind::Deaths, r.players = {p.number()}, p.need('='), r.value = p.number();
    else if (what == "spawn") r.kind = ChoiceEffect::Kind::Spawn, r.x = p.number(), r.y = p.number(), r.players = {p.number()};
    else if (what == "upgrade_availability" || what == "tech_availability") {
        r.kind = what[0] == 'u' ? ChoiceEffect::Kind::Upgrade : ChoiceEffect::Kind::Tech;
        r.players = p.list(), p.need('='), r.value = p.number(), p.need(','), r.most = p.number();
    } else if (what == "unit_availability") r.kind = ChoiceEffect::Kind::Unit, r.players = p.list(), p.need('='), r.value = p.number();
    else return e;
    return p.done() ? r : e;
}

// A row of availability.ini: "upgrade7 = 1,3".
ChoiceEffect availableOf(const std::string& text, int line) {
    ChoiceEffect e;
    e.line = line, e.text = text;
    ChoiceEffect r = e;
    const bool upgrade = text.rfind("upgrade", 0) == 0;
    if (!upgrade && text.rfind("tech", 0) != 0) return e;
    Parts p{text, size_t(upgrade ? 7 : 4)};
    if (p.at >= text.size() || text[p.at] < '0' || text[p.at] > '9') return e;
    r.kind = upgrade ? ChoiceEffect::Kind::Upgrade : ChoiceEffect::Kind::Tech;
    r.id = p.number(), p.need('='), r.value = p.number(), p.need(','), r.most = p.number();
    return p.done() ? r : e;
}
// "[players:1,8]". False: another section.
bool playersOf(const std::string& text, std::vector<int>& players) {
    if (text.rfind("[players:", 0) != 0) return false;
    Parts p{text, 9};
    players.clear();
    do players.push_back(p.number());
    while (p.ok && p.is(','));
    p.need(']');
    return p.done();
}
bool playersFit(const std::vector<int>& players, std::string& error) {
    if (!players.empty() && std::all_of(players.begin(), players.end(), [](int p) { return p >= 1 && p <= 12; })) return true;
    return error = "Select players from 1 to 12", false;
}
std::string playersLine(const std::vector<int>& players) {
    std::string t;
    for (int p : players) t += (t.empty() ? "" : ",") + std::to_string(p);
    return "[players:" + t + "]";
}

// "[control:-700 choice:2]". False: another section.
bool sectionOf(const std::string& text, int& control, int& choice) {
    Parts p{text, 1};
    const auto word = [&](const char* w) {
        const std::string s = w;
        p.space();
        if (text.compare(p.at, s.size(), s)) return false;
        return p.at += s.size(), true;
    };
    choice = 0;
    if (!word("control:")) return false;
    control = p.number();
    if (word("choice:")) choice = p.number();
    p.need(']');
    return p.done();
}
bool isName(const std::string& text, std::string* value = nullptr) {
    const size_t eq = text.find('=');
    if (eq == std::string::npos || trim(text.substr(0, eq)) != "name") return false;
    if (value) *value = trim(text.substr(eq + 1));
    return true;
}
bool nameFits(const std::string& name, std::string& error) {
    if (trim(name).empty()) return error = "Type a name", false;
    if (std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32; }) || commentAt(name) != std::string::npos)
        return error = "The name cannot have # or ; at the start of a word", false;
    return true;
}
std::string sectionLine(int control, int choice) {
    return "[control:" + std::to_string(control) + (choice ? " choice:" + std::to_string(choice) : std::string()) + "]";
}

}  // namespace

std::string MissionChoices::lineOf(const ChoiceEffect& e, Format format) {
    const auto n = [](int v) { return std::to_string(v); };
    if (e.kind == ChoiceEffect::Kind::Other) return e.text;
    if (format == Format::Availability) {
        if ((e.kind != ChoiceEffect::Kind::Upgrade && e.kind != ChoiceEffect::Kind::Tech) || e.id < 0) return {};
        return (e.kind == ChoiceEffect::Kind::Upgrade ? "upgrade" : "tech") + n(e.id) + " = " + n(e.value) + "," + n(e.most);
    }
    if (e.players.empty() || e.id < 0) return {};
    std::string list = "[";
    for (size_t i = 0; i < e.players.size(); ++i) list += (i ? "," : "") + n(e.players[i]);
    list += "]";
    switch (e.kind) {
    case ChoiceEffect::Kind::Deaths: return "deaths " + n(e.id) + " " + n(e.players[0]) + " = " + n(e.value);
    case ChoiceEffect::Kind::Spawn: return "spawn " + n(e.id) + " " + n(e.x) + " " + n(e.y) + " " + n(e.players[0]);
    case ChoiceEffect::Kind::Upgrade: return "upgrade_availability " + n(e.id) + " " + list + " = " + n(e.value) + "," + n(e.most);
    case ChoiceEffect::Kind::Tech: return "tech_availability " + n(e.id) + " " + list + " = " + n(e.value) + "," + n(e.most);
    default: return "unit_availability " + n(e.id) + " " + list + " = " + n(e.value);
    }
}

bool MissionChoices::read(const Bytes& file, std::string& error) {
    if (file.size() > (1u << 20) || std::find(file.begin(), file.end(), uint8_t(0)) != file.end()) return error = "This is not a text file", false;
    bom_ = file.size() >= 3 && file[0] == 0xEF && file[1] == 0xBB && file[2] == 0xBF;
    const std::string text(file.begin() + (bom_ ? 3 : 0), file.end());
    lines_.clear();
    const size_t first = text.find('\n');
    end_ = first != std::string::npos && (!first || text[first - 1] != '\r') ? "\n" : "\r\n";
    last_ = text.empty() || text.back() == '\n';
    for (size_t at = 0; at < text.size();) {  // (a line keeps an end of its own that is not the file's: a \r stays in it)
        const size_t e = std::min(text.find('\n', at), text.size());
        std::string l = text.substr(at, e - at);
        if (end_ == "\r\n" && e < text.size() && !l.empty() && l.back() == '\r') l.pop_back();
        else if (end_ == "\r\n" && e < text.size()) return error = "The file mixes two kinds of line ends", false;
        lines_.push_back(std::move(l)), at = e + 1;
    }
    parse();
    return true;
}
Bytes MissionChoices::bytes() const {
    Bytes b;
    if (bom_) b = {0xEF, 0xBB, 0xBF};
    for (size_t i = 0; i < lines_.size(); ++i) {
        b.insert(b.end(), lines_[i].begin(), lines_[i].end());
        if (i + 1 < lines_.size() || last_) b.insert(b.end(), end_.begin(), end_.end());
    }
    return b;
}
void MissionChoices::parse() {
    choices_.clear();
    bool in = false;
    for (int i = 0; i < int(lines_.size()); ++i) {
        std::string text = bare(lines_[size_t(i)]);
        while (!text.empty() && text.back() == '\r') text.pop_back(), text = trim(text);
        if (text.empty()) continue;
        if (text[0] == '[') {
            MissionChoice c;
            in = format_ == Format::Availability ? playersOf(text, c.players) : sectionOf(text, c.control, c.choice);
            c.line = i, c.end = i + 1;
            if (in) choices_.push_back(std::move(c));
            continue;
        }
        if (!in) continue;
        MissionChoice& c = choices_.back();
        c.end = i + 1;
        if (format_ == Format::Availability) c.effects.push_back(availableOf(text, i));
        else if (!isName(text, &c.name)) c.effects.push_back(effectOf(text, i));
    }
}
ChoiceEffect MissionChoices::effect(const std::string& line) const {
    const std::string text = bare(line);
    return format_ == Format::Availability ? availableOf(text, -1) : effectOf(text, -1);
}

std::vector<std::string> MissionChoices::rows(size_t choice, const std::set<int>& which) const {
    std::vector<std::string> out;
    if (choice < choices_.size())
        for (const int k : which)
            if (k >= 0 && k < int(choices_[choice].effects.size())) out.push_back(lines_[size_t(choices_[choice].effects[size_t(k)].line)]);
    return out;
}
bool MissionChoices::insertRows(size_t choice, size_t at, const std::vector<std::string>& lines, std::string& error) {
    // (a line that is a section or a name would change more than the rows)
    const bool rows = std::all_of(lines.begin(), lines.end(), [&](const std::string& l) {
        const std::string t = bare(l);
        return !t.empty() && t[0] != '[' && (format_ == Format::Availability || !isName(t)) && std::none_of(l.begin(), l.end(), [](char c) { return c == '\n' || c == '\r'; });
    });
    if (choice >= choices_.size() || at > choices_[choice].effects.size() || !rows) return error = "These lines cannot go here", false;
    const MissionChoice& c = choices_[choice];
    const int line = at < c.effects.size() ? c.effects[at].line : c.end;
    lines_.insert(lines_.begin() + line, lines.begin(), lines.end());
    return parse(), true;
}
bool MissionChoices::removeRows(size_t choice, const std::set<int>& which, std::string& error) {
    if (choice >= choices_.size() || which.empty() || *which.begin() < 0 || *which.rbegin() >= int(choices_[choice].effects.size())) return error = "The line is not there", false;
    for (auto it = which.rbegin(); it != which.rend(); ++it) lines_.erase(lines_.begin() + choices_[choice].effects[size_t(*it)].line);
    return parse(), true;
}
bool MissionChoices::moveRows(size_t from, const std::set<int>& which, size_t to, size_t at, std::string& error) {
    if (to >= choices_.size() || at > choices_[to].effects.size()) return error = "The line is not there", false;
    const std::vector<std::string> taken = rows(from, which);
    if (from == to) at -= size_t(std::count_if(which.begin(), which.end(), [&](int k) { return k < int(at); }));
    // (a choice's `end` is after its last row: with no rows left, the new ones go after its name)
    return removeRows(from, which, error) && insertRows(to, at, taken, error);
}
bool MissionChoices::move(size_t choice, size_t to, std::string& error) {
    if (choice >= choices_.size() || to >= choices_.size() || choices_[choice].control != choices_[to].control || !choices_[choice].choice != !choices_[to].choice)
        return error = "The choice cannot go there", false;
    std::vector<size_t> at;  // the choices from the one to the other
    for (size_t k = std::min(choice, to); k <= std::max(choice, to); ++k)
        if (choices_[k].control == choices_[choice].control && !choices_[k].choice == !choices_[choice].choice) at.push_back(k);
    std::vector<std::vector<std::string>> parts;
    for (const size_t k : at) parts.emplace_back(lines_.begin() + choices_[k].line, lines_.begin() + choices_[k].end);
    if (choice < to) std::rotate(parts.begin(), parts.begin() + 1, parts.end());
    else std::rotate(parts.begin(), parts.end() - 1, parts.end());
    for (size_t i = at.size(); i-- > 0;) {
        const MissionChoice& c = choices_[at[i]];
        if (format_ == Format::Choices) {
            const size_t note = commentAt(parts[i][0]);
            parts[i][0] = sectionLine(c.control, c.choice) + (note == std::string::npos ? std::string() : " " + parts[i][0].substr(note));
        }
        lines_.erase(lines_.begin() + c.line, lines_.begin() + c.end);
        lines_.insert(lines_.begin() + c.line, parts[i].begin(), parts[i].end());
    }
    return parse(), true;
}
bool MissionChoices::addPlayers(const std::vector<int>& players, std::string& error) {
    if (!playersFit(players, error)) return false;
    if (!lines_.empty() && !trim(lines_.back()).empty()) lines_.push_back("");
    lines_.push_back(playersLine(players)), last_ = true;
    return parse(), true;
}
bool MissionChoices::setPlayers(size_t choice, const std::vector<int>& players, std::string& error) {
    if (choice >= choices_.size() || !playersFit(players, error)) return false;
    std::string& l = lines_[size_t(choices_[choice].line)];
    const size_t note = commentAt(l);
    l = playersLine(players) + (note == std::string::npos ? std::string() : " " + l.substr(note));
    return parse(), true;
}

bool MissionChoices::setName(size_t choice, const std::string& name, std::string& error) {
    if (choice >= choices_.size()) return error = "The choice is not there", false;
    if (!nameFits(name, error)) return false;
    const MissionChoice& c = choices_[choice];
    for (int i = c.line + 1; i < c.end; ++i) {
        std::string& l = lines_[size_t(i)];
        if (!isName(bare(l))) continue;
        const size_t note = commentAt(l);
        l = "name = " + trim(name) + (note == std::string::npos ? std::string() : " " + l.substr(note));
        return parse(), true;
    }
    lines_.insert(lines_.begin() + c.line + 1, "name = " + trim(name));
    return parse(), true;
}
bool MissionChoices::setEffect(size_t choice, size_t effect, const ChoiceEffect& to, std::string& error) {
    const std::string line = lineOf(to, format_);
    if (choice >= choices_.size() || effect >= choices_[choice].effects.size() || line.empty()) return error = "The value cannot be written", false;
    std::string& l = lines_[size_t(choices_[choice].effects[effect].line)];
    const size_t note = commentAt(l);
    l = line + (note == std::string::npos ? std::string() : " " + l.substr(note));
    return parse(), true;
}
bool MissionChoices::addEffect(size_t choice, const ChoiceEffect& e, std::string& error) {
    const std::string line = lineOf(e, format_);
    if (choice >= choices_.size() || line.empty()) return error = "The value cannot be written", false;
    lines_.insert(lines_.begin() + choices_[choice].end, line);
    return parse(), true;
}
bool MissionChoices::removeEffect(size_t choice, size_t effect, std::string& error) {
    if (choice >= choices_.size() || effect >= choices_[choice].effects.size()) return error = "The line is not there", false;
    lines_.erase(lines_.begin() + choices_[choice].effects[effect].line);
    return parse(), true;
}
bool MissionChoices::add(int control, const std::string& name, int like, std::string& error) {
    if (!nameFits(name, error)) return false;
    int number = 0, at = -1;
    for (const MissionChoice& c : choices_)
        if (c.control == control && c.choice >= number) number = c.choice, at = c.end;
    if (at < 0) at = int(lines_.size());
    std::vector<std::string> made;
    if (at > 0) made.push_back("");
    made.push_back(sectionLine(control, number + 1)), made.push_back("name = " + trim(name));
    if (like >= 0 && like < int(choices_.size()))
        for (const ChoiceEffect& e : choices_[size_t(like)].effects) made.push_back(lines_[size_t(e.line)]);
    if (at < int(lines_.size()) && !trim(lines_[size_t(at)]).empty()) made.push_back("");
    lines_.insert(lines_.begin() + at, made.begin(), made.end());
    return parse(), true;
}
bool MissionChoices::remove(size_t choice, std::string& error) {
    if (choice >= choices_.size()) return error = "The choice is not there", false;
    const MissionChoice gone = choices_[choice];
    for (const MissionChoice& c : choices_)
        if (gone.choice && c.control == gone.control && c.choice > gone.choice) {
            std::string& l = lines_[size_t(c.line)];
            const size_t note = commentAt(l);
            l = sectionLine(c.control, c.choice - 1) + (note == std::string::npos ? std::string() : " " + l.substr(note));
        }
    int end = gone.end;
    if (end < int(lines_.size()) && trim(lines_[size_t(end)]).empty()) ++end;
    lines_.erase(lines_.begin() + gone.line, lines_.begin() + end);
    return parse(), true;
}
bool MissionChoices::addStart(const std::string& label, const std::vector<std::string>& names, int unit, int player, std::string& error) {
    const bool named = std::any_of(choices_.begin(), choices_.end(), [](const MissionChoice& c) { return c.control == kLabel; });
    MissionChoices more;
    if (!more.read(start(label, names, unit, player), error)) return false;
    if (named) more.lines_.erase(more.lines_.begin(), more.lines_.begin() + more.choices_[1].line);
    if (!lines_.empty() && !trim(lines_.back()).empty() && lines_.back() != "\r") lines_.push_back("");
    lines_.insert(lines_.end(), more.lines_.begin(), more.lines_.end());
    return last_ = true, parse(), true;
}
Bytes MissionChoices::start(const std::string& label, const std::vector<std::string>& names, int unit, int player) {
    std::string t = sectionLine(kLabel, 0) + "\r\nname = " + label + "\r\n";
    for (size_t i = 0; i < names.size(); ++i) {
        ChoiceEffect e;
        e.kind = ChoiceEffect::Kind::Deaths, e.id = unit, e.players = {player}, e.value = int(i) + 1;
        t += "\r\n" + sectionLine(kChoice, int(i) + 1) + "\r\nname = " + names[i] + "\r\n" + lineOf(e) + "\r\n";
    }
    return Bytes(t.begin(), t.end());
}

}  // namespace stardraft
