// The game text of a mod: rez\stat_txt.json, StarCraft: Remastered's stat_txt.tbl (StatTxt::loadMod, modFile).
// A list of {"id", "Key", "Value"}. An entry's place in the list is its number, as in stat_txt.tbl; the game finds a
// unit's name by its key (FIRST_UNIT_STRING, FIRST_UNIT_STRING-1, ...). A value has its escapes twice: a line end is \\n
// in the file, and a control character \\u0003. A button text's type 0 is \\u0007 there. Only the values that changed
// and the new entries are written into the file's text: the rest of it stays byte for byte.
#include <algorithm>
#include <set>

#include "../apps/common/text_codec.h"
#include "json.h"
#include "utf8.h"
#include "stardraft/dat_extras.h"
#include "stardraft/game_data.h"

namespace stardraft {

namespace {
struct Item {
    std::string key, value;    // (its escapes read twice)
    size_t from = 0, to = 0;   // the value's place in the text, with its quotes (0: it has none)
};

struct Reader {
    const std::string& s;
    size_t i = 0;
    void space() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
    }
    bool take(char c) {
        space();
        return i < s.size() && s[i] == c ? ++i, true : false;
    }
    bool string(std::string* out) {
        space();
        const size_t from = i;
        if (i >= s.size() || s[i] != '"') return false;
        for (++i; i < s.size() && s[i] != '"'; ++i)
            if (s[i] == '\\') ++i;
        if (i >= s.size()) return false;
        ++i;
        if (out) {
            const std::string text = s.substr(from, i - from);
            JsonParser p{text};
            const Json j = p.value();
            if (!p.ok) return false;
            *out = j.s;
        }
        return true;
    }
    bool other(int depth = 0) {  // a value that is not read
        space();
        if (i >= s.size() || depth > 50) return false;
        if (s[i] == '"') return string(nullptr);
        if (s[i] == '{' || s[i] == '[') {
            const char end = s[i] == '{' ? '}' : ']';
            for (++i;;) {
                if (take(end)) return true;
                if (!other(depth + 1)) return false;
                if (!take(':')) take(',');
            }
        }
        const size_t from = i;
        while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '-' || s[i] == '+' || s[i] == '.')) ++i;
        return i > from;
    }
};

void appendUtf8(std::string& o, uint32_t c) {
    if (c < 0x80) o += char(c);
    else if (c < 0x800) o += char(0xC0 | c >> 6), o += char(0x80 | (c & 63));
    else if (c < 0x10000) o += char(0xE0 | c >> 12), o += char(0x80 | (c >> 6 & 63)), o += char(0x80 | (c & 63));
    else o += char(0xF0 | c >> 18), o += char(0x80 | (c >> 12 & 63)), o += char(0x80 | (c >> 6 & 63)), o += char(0x80 | (c & 63));
}

// The second layer of escapes.
std::string unescaped(const std::string& v) {
    std::string o;
    auto code = [&](size_t at, uint32_t& c) {
        if (at + 6 > v.size() || v[at] != '\\' || v[at + 1] != 'u') return false;
        c = 0;
        for (size_t k = at + 2; k < at + 6; ++k) {
            if (!std::isxdigit(static_cast<unsigned char>(v[k]))) return false;
            c = c * 16 + uint32_t(std::isdigit(static_cast<unsigned char>(v[k])) ? v[k] - '0' : (v[k] | 32) - 'a' + 10);
        }
        return true;
    };
    for (size_t i = 0; i < v.size(); ++i) {
        uint32_t c = 0, low = 0;
        if (v[i] != '\\' || i + 1 >= v.size()) {
            o += v[i];
        } else if (code(i, c)) {
            i += 5;
            if (c >= 0xD800 && c < 0xDC00 && code(i + 1, low) && low >= 0xDC00 && low < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00), i += 6;
            appendUtf8(o, c);
        } else {
            const char n = v[++i];
            if (n == 'n') o += '\n';
            else if (n == 'r') o += '\r';
            else if (n == 't') o += '\t';
            else if (n == '\\' || n == '"' || n == '/') o += n;
            else o += '\\', o += n;
        }
    }
    return o;
}

// A value as the file has it, with its quotes.
std::string literal(const std::string& v) {
    std::string o = "\"";
    char b[16];
    for (const char ch : v) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == '\n') o += "\\\\n";
        else if (c == '\\') o += "\\\\\\\\";
        else if (c == '"') o += "\\\"";
        else if (c < 0x20) std::snprintf(b, sizeof b, "\\\\u%04X", unsigned(c)), o += b;
        else o += ch;
    }
    return o + "\"";
}

// Reads the list; `end`: the place of its last bracket, `last`: the place after its last entry.
bool readItems(const std::string& s, std::vector<Item>& out, size_t& last, std::string& error) {
    Reader r{s, s.starts_with("\xEF\xBB\xBF") ? size_t(3) : size_t(0)};
    const auto bad = [&] {
        return error = "line " + std::to_string(1 + std::count(s.begin(), s.begin() + long(std::min(r.i, s.size())), '\n')) + " is not valid", false;
    };
    out.clear();
    if (!r.take('[')) return bad();
    last = r.i;
    while (!r.take(']')) {
        if (!r.take('{')) return bad();
        Item it;
        while (!r.take('}')) {
            std::string name;
            if (!r.string(&name) || !r.take(':')) return bad();
            r.space();
            const size_t from = r.i;
            if (name == "Key" ? !r.string(&it.key) : name == "Value" ? !r.string(&it.value) : !r.other()) return bad();
            if (name == "Value") it.from = from, it.to = r.i, it.value = unescaped(it.value);
            r.take(',');
        }
        out.push_back(std::move(it));
        last = r.i;
        r.take(',');
    }
    return true;
}

// A value's text and what follows its zero byte. A button's text starts with its hotkey and its type.
void split(std::string v, std::string& first, std::string& rest) {
    const bool button = v.size() >= 2 && static_cast<unsigned char>(v[0]) >= 0x1B && ((v[1] >= 1 && v[1] <= 5) || v[1] == 7);
    if (button && v[1] == 7) v[1] = 0;
    const size_t z = v.find('\0', button ? 2 : 0);
    first = v.substr(0, z);
    rest = z == std::string::npos ? std::string() : v.substr(z + 1);
}
std::string join(std::string first, const std::string& rest, bool parts) {
    if (first.size() >= 2 && first[1] == 0) first[1] = 7;
    if (parts) first += '\0', first += rest;
    return first;
}

// The strings of a stat_txt.xml. Its values can have control characters, which XML does not allow, so an XML library does not read it.
struct XmlReader {
    const std::string& s;
    size_t i = 0;
    bool at(std::string_view t) const { return s.compare(i, t.size(), t) == 0; }
    bool past(std::string_view end) {
        const size_t e = s.find(end, i);
        return e == s.npos ? false : (i = e + end.size(), true);
    }
    // The next tag, with the text before it. `close`: </name>. `empty`: <name/>.
    bool tag(std::string& text, std::string& name, bool& close, bool& empty) {
        for (text.clear(); i < s.size();) {
            if (at("<!--")) {
                if (!past("-->")) return false;
            } else if (at("<![CDATA[")) {
                const size_t from = i + 9;
                if (!past("]]>")) return false;
                text.append(s, from, i - 3 - from);
            } else if (at("<?") || at("<!")) {
                if (!past(">")) return false;
            } else if (s[i] == '<') {
                size_t k = i + 1;
                close = k < s.size() && s[k] == '/';
                const size_t from = k += close;
                while (k < s.size() && (std::isalnum(static_cast<unsigned char>(s[k])) || s[k] == '_' || s[k] == '-' || s[k] == ':')) ++k;
                if (k == from) return false;
                name = s.substr(from, k - from);
                for (char in = 0; k < s.size() && (in || s[k] != '>'); ++k) {
                    if (!in && s[k] == '<') return false;
                    if (in ? s[k] == in : s[k] == '"' || s[k] == '\'') in = in ? 0 : s[k];
                }
                if (k >= s.size()) return false;
                empty = s[k - 1] == '/';
                return i = k + 1, true;
            } else if (s[i] == '&') {
                entity(text);
            } else if (s[i] == '\r') {
                if (text += '\n'; ++i < s.size() && s[i] == '\n') ++i;
            } else {
                text += s[i++];
            }
        }
        return false;
    }
    void entity(std::string& text) {
        static constexpr std::pair<std::string_view, char> names[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
        for (const auto& [n, c] : names)
            if (at(n)) return text += c, void(i += n.size());
        if (at("&#")) {
            const bool hex = i + 2 < s.size() && (s[i + 2] | 32) == 'x';
            size_t k = i + (hex ? 3 : 2);
            const size_t from = k;
            uint32_t c = 0;
            for (; k < s.size() && k < from + 7 && (hex ? std::isxdigit(static_cast<unsigned char>(s[k])) : std::isdigit(static_cast<unsigned char>(s[k]))); ++k)
                c = c * (hex ? 16 : 10) + uint32_t(s[k] <= '9' ? s[k] - '0' : (s[k] | 32) - 'a' + 10);
            if (k > from && k < s.size() && s[k] == ';' && c <= 0x10FFFF && (c < 0xD800 || c > 0xDFFF)) return appendUtf8(text, c), void(i = k + 1);
        }
        text += '&', ++i;  // (no entity: as it is)
    }
    // <strings> with its <string>s, each with an <id> and a <value>; other elements in a <string> are left out.
    bool file(std::vector<std::pair<std::string, std::string>>& out) {
        std::string text, name;
        bool close = false, empty = false;
        if (!tag(text, name, close, empty) || close || name != "strings") return false;
        while (!empty) {
            if (!tag(text, name, close, empty)) return false;
            if (close) return name == "strings";
            if (name != "string" || empty) return false;
            std::string id, value;
            for (;;) {
                std::string of;
                if (!tag(text, of, close, empty)) return false;
                if (close && of == "string") break;
                if (close) return false;
                text.clear();
                if (!empty && (!tag(text, name, close, empty) || !close || name != of)) return false;
                if (of == "id") id = text;
                else if (of == "value") value = text;
            }
            const size_t a = id.find_first_not_of(" \t\n"), z = id.find_last_not_of(" \t\n");
            if (a == id.npos) return false;
            out.push_back({id.substr(a, z - a + 1), value});
        }
        return true;
    }
};
}  // namespace

bool StatTxt::fromXml(const Bytes& xml, const Bytes& game, Bytes& json, std::string& error) {
    std::string s(xml.begin(), xml.end());
    if (s.starts_with("\xFF\xFE") || s.starts_with("\xFE\xFF")) return error = "stat_txt.xml is not UTF-8. Save it as UTF-8.", false;
    if (s.starts_with("\xEF\xBB\xBF")) s.erase(0, 3);
    if (!validUtf8(s)) s = text::narrow(text::widenLegacy(s));  // (Korean or Western European)
    std::vector<std::pair<std::string, std::string>> texts;
    if (XmlReader r{s}; !r.file(texts))
        return error = "stat_txt.xml: line " + std::to_string(1 + std::count(s.begin(), s.begin() + long(std::min(r.i, s.size())), '\n')) + " is not valid", false;
    std::vector<Item> stock;
    size_t last = 0;
    const std::string gameText(game.begin(), game.end());
    if (!readItems(gameText, stock, last, error)) return error = "Game stat_txt.json: " + error, false;
    const auto xmlKey = [](std::string k) { return std::replace(k.begin(), k.end(), '-', '_'), k; };
    std::map<std::string, const Item*> of;
    for (const Item& it : stock) of.emplace(xmlKey(it.key), &it);
    std::vector<std::string> keys;
    std::map<std::string, std::string> values;  // (of an id that is there two times, the last one)
    for (const auto& [id, value] : texts) {
        constexpr std::string_view unit = "FIRST_UNIT_STRING_";  // (a unit that the game does not have)
        const auto at = of.find(xmlKey(id));
        const Item* same = at == of.end() ? nullptr : at->second;
        std::string key = same ? same->key : id;
        if (!same && id.starts_with(unit) && id.size() > unit.size() && std::all_of(id.begin() + long(unit.size()), id.end(), [](unsigned char c) { return std::isdigit(c); })) key[unit.size() - 1] = '-';
        if (!same && key.starts_with("FIRST_UNIT_STRING-"))
            if (const auto first = of.find("FIRST_UNIT_STRING"); first != of.end()) same = first->second;
        std::string first, rest, stockFirst, stockRest;
        const std::string v = unescaped(value);  // (the game's have no \n or \u0003 as text: one here is an escape, as in the .json)
        split(v, first, rest);
        bool parts = v.size() > first.size();
        if (same && !parts) split(same->value, stockFirst, rest), parts = same->value.size() > stockFirst.size();
        if (!values.contains(key)) keys.push_back(key);
        values[key] = literal(join(first, rest, parts));
    }
    std::string o = "[";
    for (const std::string& k : keys) {
        const std::string key = quote(k);
        o += (o.size() > 1 ? "," : "") + ("\n  {\n    \"id\": " + key + ",\n    \"Key\": " + key + ",\n    \"Value\": " + values[k] + "\n  }");
    }
    o += "\n]\n";
    json.assign(o.begin(), o.end());
    return true;
}

std::string StatTxt::jsonText(const std::string& value) { return unescaped(value); }

bool StatTxt::loadMod(const GameData& data, const std::optional<Bytes>& file, std::string& error, const std::string& language) {
    Bytes b;
    if (!data.readFile("locales\\" + language + "\\Assets\\rez\\stat_txt.json", b, error) && !data.readFile("locales\\enUS\\Assets\\rez\\stat_txt.json", b, error)) return false;
    std::vector<Item> game, own;
    size_t last = 0;
    std::string text(b.begin(), b.end());
    if (!readItems(text, game, last, error)) return error = "Game stat_txt.json: " + error, false;
    if (file) {
        text.assign(file->begin(), file->end());
        if (!readItems(text, own, last, error)) return error = "stat_txt.json: " + error, false;
    }
    // The game merges the file with its own list, by key: the game's entries, then the ones that only the mod has.
    std::map<std::string, const Item*> of;
    for (const Item& it : file ? own : game)
        if (!it.key.empty() && it.to) of[it.key] = &it;
    std::vector<std::pair<const Item*, const Item*>> items;  // (the game's, the mod's)
    std::set<std::string> known;
    for (const Item& it : game) {
        const auto o = of.find(it.key);
        known.insert(it.key), items.push_back({&it, o == of.end() ? nullptr : o->second});
    }
    for (const Item& it : own)
        if (const auto o = of.find(it.key); o != of.end() && known.insert(it.key).second) items.push_back({nullptr, o->second});
    if (items.size() > 0xFFFF) return error = "stat_txt.json: too many texts", false;
    *this = StatTxt();
    mod_ = true, source_ = std::move(text), last_ = last, any_ = !(file ? own : game).empty(), loaded_ = int(items.size());
    for (size_t i = 0; i < items.size(); ++i) {
        const auto [stockItem, ownItem] = items[i];
        const Item& now = ownItem ? *ownItem : *stockItem;
        std::string first, rest, stock, ignored;
        split(now.value, first, rest);
        stock = first;
        if (stockItem) split(stockItem->value, stock, ignored);
        keys_.push_back(now.key), hasRest_.push_back(now.value.size() > first.size()), first_.push_back(stock), rest_.push_back(rest);
        spans_.push_back(ownItem ? std::pair(now.from, now.to) : std::pair(size_t(0), size_t(0)));
        if (stock != first) edits_[int(i)] = first;
    }
    loadedEdits_ = edits_;
    indexKeys();
    return true;
}

int StatTxt::find(const std::string& key) const {
    const auto it = byKey_.find(key);
    return it == byKey_.end() ? -1 : it->second;
}
void StatTxt::indexKeys() {
    byKey_.clear();
    for (size_t i = 0; i < keys_.size(); ++i) byKey_.emplace(keys_[i], int(i));
}

int StatTxt::add(std::string key, int from) {
    if (!mod_ || from < 0 || from >= count() || count() >= 0xFFFF) return -1;
    if (const int at = find(key); !key.empty() && at >= 0) return at;
    const bool made = key.empty();
    for (int n = count() + 1; key.empty() || find(key) >= 0 || (made && taken_.contains(key)); ++n) key = "MOD_STRING-" + std::to_string(n);
    const std::string first = text(from), rest = rest_[size_t(from)];
    const bool parts = hasRest_[size_t(from)];
    byKey_.emplace(key, count());
    keys_.push_back(std::move(key)), first_.push_back(first), rest_.push_back(rest), spans_.push_back({0, 0}), hasRest_.push_back(parts);
    return count() - 1;
}

bool StatTxt::asLoaded() const { return count() == loaded_ && edits_ == loadedEdits_; }

std::string StatTxt::value(int i) const { return literal(join(text(i), rest_[size_t(i)], hasRest_[size_t(i)])); }

Bytes StatTxt::modFile() const {
    std::string o, more;
    const std::string nl = source_.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    std::map<size_t, std::pair<size_t, int>> changed;  // (by place: the file can have its own order)
    bool comma = any_;
    for (int i = 0; i < count(); ++i) {
        const auto it = loadedEdits_.find(i);
        if (i < loaded_ && (it != loadedEdits_.end() ? it->second : first_[size_t(i)]) == text(i)) continue;
        if (const auto [from, to] = spans_[size_t(i)]; to) {
            changed[from] = {to, i};
            continue;
        }
        const std::string key = quote(keys_[size_t(i)]);
        more += (comma ? "," : "") + nl + "  {" + nl + "    \"id\": " + key + "," + nl + "    \"Key\": " + key + "," + nl + "    \"Value\": " + value(i) + nl + "  }";
        comma = true;
    }
    size_t at = 0;
    for (const auto& [from, c] : changed) o.append(source_, at, from - at), o += value(c.second), at = c.first;
    o.append(source_, at, last_ - at), at = last_;
    o += more;
    o.append(source_, at);
    return Bytes(o.begin(), o.end());
}

}  // namespace stardraft
