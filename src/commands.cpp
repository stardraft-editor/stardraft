#include "stardraft/commands.h"

#include <algorithm>
#include <cctype>

namespace stardraft {

std::optional<KeyChord> parseShortcut(const std::string& text) {
    KeyChord k;
    std::string rest = text;
    // Modifiers first ("Ctrl+", "Shift+", "Alt+"); the key is what is left ("Ctrl++" is Ctrl and '+').
    for (bool more = true; more;) {
        more = false;
        for (auto [name, flag] : {std::pair{"Ctrl+", &k.ctrl}, std::pair{"Shift+", &k.shift}, std::pair{"Alt+", &k.alt}}) {
            const std::string n = name;
            if (rest.size() > n.size() && rest.compare(0, n.size(), n) == 0) rest.erase(0, n.size()), *flag = true, more = true;
        }
    }
    if (rest.empty()) return std::nullopt;
    if (rest.size() == 1) {
        const unsigned char c = static_cast<unsigned char>(rest[0]);
        if (!std::isprint(c) || c == ' ') return std::nullopt;
        k.key = std::string(1, char(std::toupper(c)));
        return k;
    }
    static const char* const kNames[] = {"Del", "Tab", "Enter", "Esc", "Home", "End", "PgUp", "PgDn", "Left", "Right", "Up", "Down", "Ins", "Space", "Backspace"};
    if (std::find_if(std::begin(kNames), std::end(kNames), [&](const char* n) { return rest == n; }) != std::end(kNames)) {
        k.key = rest;
        return k;
    }
    if (rest[0] == 'F' && rest.size() <= 3 && std::all_of(rest.begin() + 1, rest.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) {
        const int n = std::stoi(rest.substr(1));
        if (n < 1 || n > 24) return std::nullopt;
        k.key = rest;
        return k;
    }
    return std::nullopt;
}

std::string chordText(const KeyChord& c) {
    return std::string(c.ctrl ? "Ctrl+" : "") + (c.alt ? "Alt+" : "") + (c.shift ? "Shift+" : "") + c.key;
}

std::optional<KeySeq> parseKeys(const std::string& text) {
    KeySeq k;
    const size_t comma = text.find(", ");
    const auto a = parseShortcut(comma == std::string::npos ? text : text.substr(0, comma));
    if (!a) return std::nullopt;
    k.first = *a;
    if (comma != std::string::npos) {
        const auto b = parseShortcut(text.substr(comma + 2));
        if (!b) return std::nullopt;
        k.second = *b;
    }
    return k;
}

std::string keysText(const KeySeq& k) { return chordText(k.first) + (k.second ? ", " + chordText(*k.second) : std::string()); }

namespace {

bool keysClash(const KeySeq& a, const KeySeq& b);

}  // namespace

// A fixed key has `k` (or k's first key, or k is its first key) in a scope that overlaps `scope`.
bool Keymap::fixedClash(const KeySeq& k, KeyScope scope) const {
    for (const FixedKey& f : fixed_)
        if (scopesOverlap(f.scope, scope) && keysClash(f.keys, k)) return true;
    return false;
}

namespace {

// Two shortcuts are one key with two meanings: the same keys, or a single key that is the first key of the other.
bool keysClash(const KeySeq& a, const KeySeq& b) {
    if (!(a.first == b.first)) return false;
    if (!a.second || !b.second) return true;
    return *a.second == *b.second;
}

const std::vector<KeySeq> kNoKeys;

}  // namespace

void Keymap::setCommands(std::vector<KeyCommand> commands, std::vector<std::string>* problems) {
    commands_ = std::move(commands);
    // (a change for an id that is now a command stops being unknown, and the other way round)
    for (auto it = unknown_.begin(); it != unknown_.end();) {
        if (command(it->first)) {
            std::vector<KeySeq> keys;
            for (const std::string& t : it->second) {
                const auto k = parseKeys(t);
                if (!k || (valid_ && (!valid_(k->first) || (k->second && !valid_(*k->second)))) || fixedClash(*k, command(it->first)->scope)) {
                    if (problems) problems->push_back(it->first + ": " + t);
                    continue;
                }
                if (std::find(keys.begin(), keys.end(), *k) == keys.end()) keys.push_back(*k);
            }
            overrides_[it->first] = std::move(keys);
            it = unknown_.erase(it);
        } else {
            ++it;
        }
    }
    rebuild();
}

void Keymap::setFixed(std::vector<FixedKey> fixed) { fixed_ = std::move(fixed); }

const KeyCommand* Keymap::command(const std::string& id) const {
    for (const KeyCommand& c : commands_)
        if (c.id == id) return &c;
    return nullptr;
}

const std::vector<KeySeq>& Keymap::keys(const std::string& id) const {
    const auto it = effective_.find(id);
    return it == effective_.end() ? kNoKeys : it->second;
}

void Keymap::setKeys(const std::string& id, std::vector<KeySeq> keys) {
    const KeyCommand* c = command(id);
    if (!c) return;
    if (keys == c->defaults) overrides_.erase(id);
    else overrides_[id] = std::move(keys);
    rebuild();
}

void Keymap::reset(const std::string& id) {
    overrides_.erase(id);
    rebuild();
}

void Keymap::resetAll() {
    overrides_.clear();
    unknown_.clear();
    rebuild();
}

// Each command's keys: a changed command has its own; the others have their defaults, but not a key that a changed
// command took (in a scope that overlaps): the user's key wins over a new default key.
void Keymap::rebuild() {
    effective_.clear();
    for (const KeyCommand& c : commands_) {
        if (const auto it = overrides_.find(c.id); it != overrides_.end()) {
            effective_[c.id] = it->second;
            continue;
        }
        std::vector<KeySeq> keys;
        for (const KeySeq& k : c.defaults) {
            bool taken = false;
            for (const auto& [id, user] : overrides_) {
                const KeyCommand* o = command(id);
                if (!o || !scopesOverlap(o->scope, c.scope)) continue;
                for (const KeySeq& u : user) taken = taken || keysClash(u, k);
            }
            if (!taken) keys.push_back(k);
        }
        effective_[c.id] = std::move(keys);
    }
}

std::vector<Keymap::Clash> Keymap::clashes(const KeySeq& k, KeyScope scope, const std::string& except) const {
    std::vector<Clash> out;
    for (const FixedKey& f : fixed_)
        if (scopesOverlap(f.scope, scope) && keysClash(f.keys, k)) out.push_back({{}, &f});
    for (const KeyCommand& c : commands_) {
        if (c.id == except || !scopesOverlap(c.scope, scope)) continue;
        for (const KeySeq& have : keys(c.id))
            if (keysClash(have, k)) {
                out.push_back({c.id, nullptr});
                break;
            }
    }
    return out;
}

std::vector<const KeyCommand*> Keymap::single(const KeyChord& c) const {
    std::vector<const KeyCommand*> out;
    for (const KeyCommand& cmd : commands_)
        for (const KeySeq& k : keys(cmd.id))
            if (!k.second && k.first == c) {
                out.push_back(&cmd);
                break;
            }
    return out;
}

bool Keymap::isPrefix(const KeyChord& c) const {
    for (const auto& [id, keys] : effective_)
        for (const KeySeq& k : keys)
            if (k.second && k.first == c) return true;
    return false;
}

std::vector<const KeyCommand*> Keymap::second(const KeyChord& first, const KeyChord& c) const {
    std::vector<const KeyCommand*> out;
    for (const KeyCommand& cmd : commands_)
        for (const KeySeq& k : keys(cmd.id))
            if (k.second && k.first == first && *k.second == c) {
                out.push_back(&cmd);
                break;
            }
    return out;
}

std::map<std::string, std::vector<std::string>> Keymap::overrides() const {
    std::map<std::string, std::vector<std::string>> out = unknown_;
    for (const auto& [id, keys] : overrides_) {
        std::vector<std::string> texts;
        for (const KeySeq& k : keys) texts.push_back(keysText(k));
        out[id] = std::move(texts);
    }
    return out;
}

void Keymap::loadOverrides(const std::map<std::string, std::vector<std::string>>& changes, const std::function<bool(const KeyChord&)>& valid,
                           std::vector<std::string>* problems) {
    valid_ = valid;
    overrides_.clear();
    unknown_.clear();
    for (const auto& [id, texts] : changes) {
        const KeyCommand* cmd = command(id);
        if (!cmd) {
            unknown_[id] = texts;
            continue;
        }
        std::vector<KeySeq> keys;
        for (const std::string& t : texts) {
            const auto k = parseKeys(t);
            if (!k || (valid && (!valid(k->first) || (k->second && !valid(*k->second)))) || fixedClash(*k, cmd->scope)) {
                if (problems) problems->push_back(id + ": " + t);
                continue;
            }
            if (std::find(keys.begin(), keys.end(), *k) == keys.end()) keys.push_back(*k);
        }
        overrides_[id] = std::move(keys);
    }
    rebuild();
}

void Commands::add(Command c) {
    for (Command& have : commands_)
        if (have.id == c.id) {
            have = std::move(c);
            return;
        }
    commands_.push_back(std::move(c));
}

const Command* Commands::find(const std::string& id) const {
    for (const Command& c : commands_)
        if (c.id == id) return &c;
    return nullptr;
}

bool Commands::run(const std::string& id) const {
    const Command* c = find(id);
    if (!c || !c->canRun()) return false;
    c->run();
    return true;
}

std::vector<const Command*> Commands::inMenu(const std::string& menu) const {
    std::vector<const Command*> out;
    for (const Command& c : commands_)
        if (c.menu == menu) out.push_back(&c);
    return out;
}

}  // namespace stardraft
