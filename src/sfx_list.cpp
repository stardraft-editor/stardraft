#include "stardraft/sfx_list.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <string_view>
#include <utility>

#include "stardraft/game_data.h"
#include "stardraft/mod_languages.h"

namespace stardraft {

namespace {

// A JSON value with its place in the text. (Member is a struct of its own: Clang refuses a std::pair with a Node in it here,
// as the pair needs the whole Node, and Node its members.)
struct Member;
struct Node {
    char kind = 0;  // { [ " or another first character
    size_t at = 0, end = 0;
    std::string text;  // a string's text, else the characters
    std::vector<Member> members;  // (an array's: no names)
    const Node* find(std::string_view key) const;
};
struct Member {
    std::string name;
    Node value;
};
const Node* Node::find(std::string_view key) const {
    for (const auto& [name, n] : members)
        if (name == key) return &n;
    return nullptr;
}

bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

class Reader {
public:
    explicit Reader(const std::string& s) : s_(s) {}
    bool root(Node& out) {
        if (s_.starts_with("\xEF\xBB\xBF")) p_ = 3;
        return value(out, 0) && (skip(), p_ == s_.size());
    }
    int line() const { return 1 + int(std::count(s_.begin(), s_.begin() + std::ptrdiff_t(std::min(p_, s_.size())), '\n')); }

private:
    const std::string& s_;
    size_t p_ = 0;

    void skip() {
        while (p_ < s_.size() && space(s_[p_])) ++p_;
    }
    bool is(char c) const { return p_ < s_.size() && s_[p_] == c; }
    bool string(std::string& out) {
        if (!is('"')) return false;
        for (++p_; p_ < s_.size(); ++p_) {
            const char c = s_[p_];
            if (c == '"') return ++p_, true;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (++p_ >= s_.size()) return false;
            const char e = s_[p_];
            if (e == 'u') {
                if (p_ + 4 >= s_.size()) return false;
                unsigned v = 0;
                for (int k = 1; k <= 4; ++k) {
                    const unsigned char h = static_cast<unsigned char>(s_[p_ + size_t(k)]);
                    if (!std::isxdigit(h)) return false;
                    v = v * 16 + unsigned(std::isdigit(h) ? h - '0' : std::tolower(h) - 'a' + 10);
                }
                p_ += 4;
                if (v < 0x80) out += char(v);
                else if (v < 0x800) out += char(0xC0 | v >> 6), out += char(0x80 | (v & 0x3F));
                else out += char(0xE0 | v >> 12), out += char(0x80 | (v >> 6 & 0x3F)), out += char(0x80 | (v & 0x3F));
            } else {
                out += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
            }
        }
        return false;
    }
    bool value(Node& n, int depth) {
        skip();
        if (p_ >= s_.size() || depth > 32) return false;
        n.at = p_, n.kind = s_[p_];
        if (n.kind == '"') {
            if (!string(n.text)) return false;
        } else if (n.kind == '{' || n.kind == '[') {
            const char close = n.kind == '{' ? '}' : ']';
            ++p_, skip();
            if (is(close)) return n.end = ++p_, true;
            for (;;) {
                auto& [name, v] = n.members.emplace_back();
                if (n.kind == '{') {
                    skip();
                    if (!string(name)) return false;
                    skip();
                    if (!is(':')) return false;
                    ++p_;
                }
                if (!value(v, depth + 1)) return false;
                skip();
                if (is(',')) {
                    ++p_;
                    continue;
                }
                if (!is(close)) return false;
                ++p_;
                break;
            }
        } else {
            while (p_ < s_.size() && !space(s_[p_]) && s_[p_] != ',' && s_[p_] != '}' && s_[p_] != ']') n.text += s_[p_++];
            if (n.text.empty()) return false;
        }
        n.end = p_;
        return true;
    }
};

// The keys, in the order that the game's file has them.
const char* const kKeyNames[] = {"filePath", "priority", "preload", "unitSpeech", "oneAtATime", "neverPreempt", "lengthAdjust", "minVolume", "ID"};
bool isText(int key) { return key == 0 || key == 8; }
bool isSwitch(int key) { return key >= 2 && key <= 5; }

std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) < 0x20) {
            const char* const hex = "0123456789abcdef";
            out += "\\u00", out += hex[c >> 4], out += hex[c & 15];
        } else {
            out += c;
        }
    }
    return out + '"';
}
int numberOf(const SfxEntry& e, int key) {
    return key == 1 ? e.priority : key == 2 ? e.preload : key == 3 ? e.unitSpeech : key == 4 ? e.oneAtATime : key == 5 ? e.neverPreempt : key == 6 ? e.lengthAdjust : e.minVolume;
}
// The value as the file has it: the game writes its switches as "true" and "false", in quotes.
std::string written(const SfxEntry& e, int key, bool quotes) {
    if (isText(key)) return quoted(key == 0 ? e.file : e.id);
    const std::string v = isSwitch(key) ? (numberOf(e, key) ? "true" : "false") : std::to_string(numberOf(e, key));
    return quotes ? '"' + v + '"' : v;
}
bool differs(const SfxEntry& a, const SfxEntry& b, int key) {
    return key == 0 ? a.file != b.file : key == 8 ? a.id != b.id : numberOf(a, key) != numberOf(b, key);
}
bool isEntry(const Node& n) { return n.kind == '{' && (n.find("filePath") || n.find("ID")); }

void eachEntry(const Node& n, const std::function<void(const Node&)>& take) {
    if (isEntry(n)) return take(n);
    for (const auto& [name, v] : n.members) eachEntry(v, take);
}

}  // namespace

bool SfxList::read(const Bytes& file, std::string& error) {
    *this = {};
    text_.assign(file.begin(), file.end());
    Node root;
    Reader reader(text_);
    if (!reader.root(root)) {
        error = "line " + std::to_string(reader.line()) + " is not in the JSON format";
        return *this = {}, false;
    }
    const Node* sfx = root.find("sfx");
    const Node* original = sfx ? sfx->find("original") : nullptr;
    if (!original) return *this = {}, error = "it has no list \"original\"", false;
    eachEntry(*sfx, [&](const Node& n) {
        if (const Node* id = n.find("ID")) ids_.insert(id->text);
    });
    eachEntry(*original, [&](const Node& n) {
        SfxEntry e;
        Place p{n.at, n.end, {}};
        for (int k = 0; k < kKeys; ++k) {
            const Node* v = n.find(kKeyNames[k]);
            if (!v) continue;
            p.value[k] = {v->at, v->end, v->kind == '"'};
            const int number = isText(k) ? 0 : v->text == "true" ? 1 : std::atoi(v->text.c_str());
            switch (k) {
                case 0: e.file = v->text; break;
                case 1: e.priority = number; break;
                case 2: e.preload = number != 0; break;
                case 3: e.unitSpeech = number != 0; break;
                case 4: e.oneAtATime = number != 0; break;
                case 5: e.neverPreempt = number != 0; break;
                case 6: e.lengthAdjust = number; break;
                case 7: e.minVolume = number; break;
                default: e.id = v->text;
            }
        }
        sounds_.push_back(std::move(e));
        places_.push_back(p);
    });
    if (sounds_.empty()) return *this = {}, error = "it has no sounds", false;
    if (sounds_.size() > 0xFFFF) return *this = {}, error = "it has more than 65535 sounds", false;
    return true;
}

bool SfxList::write(const std::vector<SfxEntry>& want, Bytes& out, std::string& error) const {
    if (sounds_.empty()) return error = "the list of sounds did not open", false;
    if (want.size() < sounds_.size()) return error = "a sound of the list cannot go: the numbers of the others would change", false;
    if (want.size() > 0xFFFF) return error = "the list cannot have more than 65535 sounds", false;
    const auto spaceFrom = [&](size_t at) {
        size_t end = at;
        while (end < text_.size() && space(text_[end])) ++end;
        return text_.substr(at, end - at);
    };
    const auto spaceBefore = [&](size_t end) {
        size_t at = end;
        while (at > 0 && space(text_[at - 1])) --at;
        return text_.substr(at, end - at);
    };
    std::string s;
    size_t from = 0;
    for (size_t i = 0; i < sounds_.size(); ++i) {
        if (want[i] == sounds_[i]) continue;
        struct Change {
            size_t at, end;
            std::string text;
        };
        std::vector<Change> changes;
        const Place& p = places_[i];
        for (int k = 0; k < kKeys; ++k) {
            if (!differs(want[i], sounds_[i], k)) continue;
            const Span& v = p.value[k];
            if (v.end) changes.push_back({v.at, v.end, written(want[i], k, v.quoted)});
            else changes.push_back({p.at + 1, p.at + 1, spaceFrom(p.at + 1) + quoted(kKeyNames[k]) + ": " + written(want[i], k, isSwitch(k)) + ","});  // (an entry has filePath or ID: a key follows)
        }
        std::stable_sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.at < b.at; });
        for (const Change& c : changes) s.append(text_, from, c.at - from), s += c.text, from = c.end;
    }
    const Place& last = places_.back();
    s.append(text_, from, last.end - from);
    for (size_t i = sounds_.size(); i < want.size(); ++i) {  // (with the spaces and line ends of the entry before)
        s += "," + spaceBefore(last.at) + "{";
        for (int k = 0; k < kKeys; ++k) s += (k ? "," : "") + spaceFrom(last.at + 1) + quoted(kKeyNames[k]) + ": " + written(want[i], k, isSwitch(k));
        s += spaceBefore(last.end - 1) + "}";
    }
    s.append(text_, last.end);
    out.assign(s.begin(), s.end());
    return true;
}

std::string SfxList::newId(const std::string& file, const std::set<std::string>& more) const {
    std::string name = file.substr(file.find_last_of("/\\") + 1);
    name.resize(std::min(name.find_last_of('.'), name.size()));
    std::string id = "SND_";
    for (const char c : name) id += std::isalnum(static_cast<unsigned char>(c)) ? char(std::toupper(static_cast<unsigned char>(c))) : '_';
    const auto taken = [&](const std::string& s) { return ids_.count(s) || more.count(s); };
    std::string out = id;
    for (int n = 2; taken(out); ++n) out = id + "_" + std::to_string(n);
    return out;
}

// --- The lists of a mod ---------------------------------------------------------------------------------------------------------

namespace {
constexpr const char* kPlain = "rez\\sfx.json";
}

bool ModSfxLists::load(const GameData& game, const std::filesystem::path& folder, const std::string& language, std::string& error) {
    *this = {};
    folder_ = folder, one_ = language != kAllLanguages && language != kEnglishFirst;
    const ModFolderFiles files(game, folder);
    // What the players of the language get, and what the ones of all languages get.
    const auto read = [&](const std::string& of, SfxList& list, Bytes& b) {
        LanguagePlace at = languagePlace(files, kPlain, of);
        bool mod = false;
        if (at.name.empty() && !one_) {  // (the only list that the mod has: the players of every language get it)
            std::vector<std::string> own;
            for (const std::string& l : modLanguages(files))
                if (files.has(languageFile(l, kPlain))) own.push_back(languageFile(l, kPlain));
            if (own.size() == 1) at.name = own[0];
        }
        return (at.name.empty() ? languageReadGame(game, kPlain, of == kAllLanguages ? language : of, b, error) : files.read(at.name, b, mod, error)) && list.read(b, error);
    };
    if (!read(language, shown_, shownFile_)) return false;
    if (Bytes b; one_ && !read(kAllLanguages, all_, b)) return false;
    std::set<std::string> places;
    const auto add = [&](const std::string& place) {
        if (!places.insert(place).second) return true;
        File& f = files_.emplace_back();
        f.place = place;
        bool mod = false;
        if (!files.has(place)) return true;
        Bytes b;
        if (!files.read(place, b, mod, error)) return false;
        std::string why;
        if (!f.list.read(b, why)) f.list = {};  // (another language's list that is damaged stays as it is)
        return f.opened = f.now = std::move(b), true;
    };
    if (!add(languageTarget(files, kPlain, language)) || !add(kPlain) || !add(languageFile("enUS", kPlain))) return false;
    for (const std::string& l : modLanguages(files))
        if (!add(languageFile(l, kPlain))) return false;
    if (one_ && !files.has(kPlain)) {
        // (the English list, else the only one that the mod has: the players of other languages get that one now)
        std::string from = languageFile("enUS", kPlain);
        std::vector<std::string> own;
        for (const File& f : files_)
            if (f.opened && std::find(own.begin(), own.end(), f.place) == own.end()) own.push_back(f.place);
        if (!files.has(from) && own.size() == 1) from = own[0];
        bool mod = false;
        if (!(files.has(from) ? files.read(from, plainFile_, mod, error) : languageReadGame(game, kPlain, kAllLanguages, plainFile_, error))) return false;
    }
    return true;
}

std::string ModSfxLists::newId(const std::string& file, std::set<std::string> more) const {
    for (const File& f : files_) more.insert(f.list.ids().begin(), f.list.ids().end());
    return shown_.newId(file, more);
}

bool ModSfxLists::save(const GameData& game, const std::vector<SfxEntry>& want, std::string& error) {
    if (files_.empty()) return error = "the list of sounds did not open", false;
    const std::vector<SfxEntry>& was = shown_.sounds();
    std::vector<std::optional<Bytes>> next;
    for (const File& f : files_) next.push_back(f.opened);
    Bytes b;
    if (!shown_.write(want, b, error)) return false;
    const bool change = b != shownFile_;
    if (change) next[0] = b;
    // The other lists of the mod. (A list with another number of sounds gets no new ones: their numbers would be others there.)
    const auto follow = [&](const SfxList& list, std::optional<Bytes>& to) {
        std::vector<SfxEntry> now = list.sounds();
        const size_t same = std::min(now.size(), was.size());
        for (size_t i = 0; i < same && !one_; ++i) {
            const auto one = [&](auto SfxEntry::* v) {
                if (now[i].*v == was[i].*v) now[i].*v = want[i].*v;
            };
            one(&SfxEntry::file), one(&SfxEntry::priority), one(&SfxEntry::lengthAdjust), one(&SfxEntry::minVolume);
            one(&SfxEntry::preload), one(&SfxEntry::unitSpeech), one(&SfxEntry::oneAtATime), one(&SfxEntry::neverPreempt);
        }
        if (now.size() == was.size()) now.insert(now.end(), want.begin() + std::ptrdiff_t(was.size()), want.end());
        return list.write(now, to.emplace(), error);
    };
    for (size_t k = 1; k < files_.size() && change; ++k) {
        if (!files_[k].list.sounds().empty()) {
            if (!follow(files_[k].list, next[k])) return false;
        } else if (one_ && files_[k].place == kPlain && !files_[k].opened) {  // (else the players of other languages get this language's list)
            SfxList plain;
            if (!plain.read(plainFile_, error) || !follow(plain, next[k])) return false;
        }
    }
    const ModFolderFiles files(game, folder_);
    std::vector<LanguageChange> changes;
    for (size_t k = 0; k < files_.size(); ++k) {
        if (next[k] == files_[k].now) continue;
        bool mod = false;
        Bytes there;
        const bool has = files.has(files_[k].place);
        if (has && !files.read(files_[k].place, there, mod, error)) return false;
        if (has != files_[k].now.has_value() || (has && there != *files_[k].now)) return error = "rez\\sfx.json was changed by another program: not saved. Close the mod and open it again.", false;
        changes.push_back({files_[k].place, next[k]});
    }
    if (!putTogether(files, changes, true, error)) return false;
    for (size_t k = 0; k < files_.size(); ++k) files_[k].now = next[k];
    return true;
}

}  // namespace stardraft
