#include "stardraft/mission_story.h"

#include <algorithm>
#include <cctype>

#include "../apps/common/text_codec.h"
#include "utf8.h"

namespace stardraft {

namespace {

constexpr const char* kPlaces[] = {"SCREENLEFT", "SCREENRIGHT", "SCREENTOP", "SCREENBOTTOM", "SCREENCENTER", "SCREENLOWERLEFT", "TEXTBOX"};
bool blank(uint8_t c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// Which part a command sets; -1: none.
int partOf(const std::string& name) {
    if (name == "BACKGROUND" || name == "VIDEO" || name == "VIDEOAUTOPROCEED") return int(StoryPart::Picture);
    if (name == "FONTCOLOR") return int(StoryPart::Font);
    if (name == "DISPLAYTIME") return int(StoryPart::Time);
    if (name == "FADESPEED") return int(StoryPart::Fade);
    if (name == "SOUND") return int(StoryPart::Sound);
    return std::find(std::begin(kPlaces), std::end(kPlaces), name) != std::end(kPlaces) ? int(StoryPart::Place) : -1;
}
// The order of the commands in the game's own files.
int rankOf(int part) {
    constexpr int kRank[kStoryParts] = {2, 3, 1, 0, 5, 4};
    return kRank[part];
}
std::string line(const std::string& name, const std::string& value) { return "</" + name + (value.empty() ? "" : " " + value) + ">"; }

}  // namespace

void MissionStory::parse() {
    pages_.clear();
    Page page;
    bool top = true;  // the comments and empty lines that the file starts with
    const size_t start = b_.size() >= 3 && b_[0] == 0xEF && b_[1] == 0xBB && b_[2] == 0xBF ? 3 : 0;
    size_t after = page.from = start;
    for (size_t p = start; p < b_.size();) {
        const size_t e = size_t(std::find(b_.begin() + long(p), b_.end(), '\n') - b_.begin()), next = std::min(b_.size(), e + 1);
        size_t q = p, z = e;
        while (q < e && blank(b_[q])) ++q;
        while (z > q && blank(b_[z - 1])) --z;
        const bool command = q + 1 < e && b_[q] == '<' && b_[q + 1] == '/';
        Command c;
        if (command) {
            c.from = p, c.to = next, c.open = q, c.close = z;
            const size_t close = size_t(std::find(b_.begin() + long(q), b_.begin() + long(z), '>') - b_.begin());
            if (close + 1 == z) {
                size_t n = q + 2, v = close;
                while (n < close && !blank(b_[n])) c.name += char(std::toupper(b_[n++]));
                while (n < close && blank(b_[n])) ++n;
                while (v > n && blank(b_[v - 1])) --v;
                c.valueFrom = n, c.valueTo = v;
                c.value.assign(b_.begin() + long(n), b_.begin() + long(v));
            }
        }
        if (top && q < z && c.name != "COMMENT") top = false, page.from = p;
        const std::string head = command ? std::string(b_.begin() + long(q + 2), b_.begin() + long(std::min(z, q + 6))) : std::string();
        if (head.size() == 4 && std::equal(head.begin(), head.end(), "PAGE", [](char a, char b) { return std::toupper(static_cast<unsigned char>(a)) == b; })) {
            page.to = next, page.textFrom = after, page.textTo = p;
            while (page.textTo > page.textFrom && blank(b_[page.textTo - 1])) --page.textTo;
            while (page.textFrom < page.textTo && blank(b_[page.textFrom])) ++page.textFrom;
            if (page.textFrom == page.textTo) page.textFrom = page.textTo = p;  // (a new text goes just before </PAGE>)
            pages_.push_back(std::move(page));
            page = {}, page.from = after = next;
        } else if (command) {
            page.commands.push_back(std::move(c)), after = next;
        }
        p = next;
    }
}

std::string MissionStory::eol() const { return std::find(b_.begin(), b_.end(), '\r') != b_.end() ? "\r\n" : "\n"; }

std::string MissionStory::text(size_t page) const {
    if (page >= pages_.size()) return {};
    std::string t(b_.begin() + long(pages_[page].textFrom), b_.begin() + long(pages_[page].textTo));
    std::erase(t, '\r');
    return validUtf8(t) ? t : text::narrow(text::widenLegacy(t));  // (Korean or Western European, from before UTF-8)
}
const MissionStory::Command* MissionStory::own(size_t page, StoryPart part) const {
    const Command* out = nullptr;
    for (const Command& c : pages_[page].commands)
        if (partOf(c.name) == int(part)) out = &c;  // (the last one counts)
    return out;
}
StorySetting MissionStory::setting(size_t page, StoryPart part) const {
    for (size_t k = std::min(page + 1, pages_.size()); k-- > 0;) {
        if (const Command* c = own(k, part)) return {c->name, c->value, k == page};
        if (part == StoryPart::Sound) break;
    }
    return {};
}
std::vector<std::string> MissionStory::others(size_t page) const {
    std::vector<std::string> out;
    if (page >= pages_.size()) return out;
    for (const Command& c : pages_[page].commands)
        if (partOf(c.name) < 0 && c.name != "COMMENT") out.emplace_back(b_.begin() + long(c.open), b_.begin() + long(c.close));
    return out;
}
MissionStory::Look MissionStory::look(size_t page) const {
    Look l;
    for (size_t k = 0; k < l.size(); ++k) l[k] = setting(page, StoryPart(k));
    return l;
}
void MissionStory::insertAt(size_t at, const std::string& text) { b_.insert(b_.begin() + long(at), text.begin(), text.end()), parse(); }

void MissionStory::put(size_t page, StoryPart part, const StorySetting& s) {
    if (const Command* c = own(page, part)) {
        const bool value = c->name == s.name && !c->value.empty();  // (the rest of the line stays too)
        const size_t from = value ? c->valueFrom : c->open, to = value ? c->valueTo : c->close;
        b_.erase(b_.begin() + long(from), b_.begin() + long(to));
        return insertAt(from, value ? s.value : line(s.name, s.value));
    }
    // After the last command that comes before it in the game's own files, else before the first one.
    const Page& p = pages_[page];
    size_t at = p.commands.empty() ? p.textFrom : p.from;
    bool first = false;
    for (const Command& c : p.commands) {
        const int of = partOf(c.name);
        if (of < 0) continue;
        if (!first) first = true, at = c.from;
        if (rankOf(of) < rankOf(int(part))) at = c.to;
    }
    if (!p.commands.empty() && !first) at = p.commands.back().to;
    insertAt(at, line(s.name, s.value) + eol());
}
// Each page has the look in `looks` (after a change of what comes before it).
void MissionStory::keep(const std::vector<Look>& looks) {
    for (size_t p = 0; p < pages_.size() && p < looks.size(); ++p)
        for (size_t k = 0; k < looks[p].size(); ++k) {
            StorySetting want = looks[p][k];
            if (setting(p, StoryPart(k)) == want) continue;
            if (want.name.empty() && k == size_t(StoryPart::Picture)) want = {"BACKGROUND", kBlack};
            if (want.name.empty() && k == size_t(StoryPart::Font)) want = {"FONTCOLOR", kFont};
            // The other parts: the values that the game's own pages have. (There is no command for "none".)
            const bool video = looks[p][size_t(StoryPart::Picture)].name.starts_with("VIDEO");
            if (want.name.empty() && k == size_t(StoryPart::Time)) want = {"DISPLAYTIME", video ? "0" : "5000"};
            if (want.name.empty() && k == size_t(StoryPart::Fade)) want = {"FADESPEED", "100"};
            if (want.name.empty() && k == size_t(StoryPart::Place)) want = {"SCREENLEFT", ""};
            put(p, StoryPart(k), want);
        }
}

size_t MissionStory::find(const MissionStory& was, size_t page) const {
    if (page >= was.pages()) return npos;
    size_t at = npos, count = 0;
    const auto same = [&](size_t p) { return text(p) == was.text(page) && look(p) == was.look(page) && setting(p, StoryPart::Sound) == was.setting(page, StoryPart::Sound); };
    for (size_t p = 0; p < pages(); ++p)
        if (same(p)) at = p, ++count;
    return count == 1 ? at : count && pages() == was.pages() && same(page) ? page : npos;
}

bool MissionStory::textFits(const std::string& text, std::string& error) {
    if (!validUtf8(text)) return error = "The text is not UTF-8", false;
    for (size_t p = 0; p != std::string::npos; p = text.find('\n', p)) {
        p = text.find_first_not_of(" \t\r\n", p);
        if (p == std::string::npos) break;
        if (text.compare(p, 2, "</") == 0) return error = "A line cannot start with </", false;
    }
    return true;
}
bool MissionStory::setText(size_t page, const std::string& text, std::string& error) {
    if (page >= pages_.size()) return error = "The text has no such page", false;
    if (!textFits(text, error)) return false;
    if (text == this->text(page)) return true;  // (the bytes stay, also in an old code page)
    const size_t from = pages_[page].textFrom;
    size_t to = pages_[page].textTo;
    const std::string end = eol();
    std::string t;
    for (char c : text) {
        if (c == '\r') continue;
        if (c == '\n') t += end;
        else t += c;
    }
    if (from == to && !t.empty()) t += end;  // (an empty page: </PAGE> stays on a line of its own)
    if (from != to && t.empty()) to = size_t(std::find(b_.begin() + long(to), b_.end(), '\n') - b_.begin()) + 1;  // (and no empty line stays)
    b_.erase(b_.begin() + long(from), b_.begin() + long(to));
    return insertAt(from, t), true;
}
bool MissionStory::set(size_t page, StoryPart part, const std::string& name, const std::string& value, std::string& error) {
    if (page >= pages_.size()) return error = "The text has no such page", false;
    const bool number = part == StoryPart::Time || part == StoryPart::Fade;
    if (partOf(name) != int(part) || value.empty() != (part == StoryPart::Place) || value.size() > 259 ||
        std::any_of(value.begin(), value.end(), [&](unsigned char c) { return c < 32 || c > 126 || c == '<' || c == '>' || (number && !std::isdigit(c)); }))
        return error = "The game cannot read this value", false;
    std::vector<Look> looks;
    for (size_t p = 0; p < pages_.size(); ++p) looks.push_back(look(p));
    if (part != StoryPart::Sound) looks[page][size_t(part)] = {name, value};
    put(page, part, {name, value});
    return keep(looks), true;
}
bool MissionStory::clearSound(size_t page, std::string& error) {
    if (page >= pages_.size()) return error = "The text has no such page", false;
    while (const Command* c = own(page, StoryPart::Sound)) {
        const size_t from = c->from, to = c->to;
        b_.erase(b_.begin() + long(from), b_.begin() + long(to));
        parse();
    }
    return true;
}
bool MissionStory::add(size_t after, std::string& error) {
    if (pages_.empty()) {
        const std::string n = b_.empty() ? "\r\n" : eol();
        return insertAt(b_.size(), (b_.empty() || b_.back() == '\n' ? "" : n) + line("DISPLAYTIME", "5000") + n + line("BACKGROUND", kBlack) + n + line("FONTCOLOR", kFont) + n + n + line("SCREENLOWERLEFT", "") + n + "</PAGE>" + n), true;
    }
    if (after >= pages_.size()) return error = "The text has no such page", false;
    std::vector<Look> looks;
    for (size_t p = 0; p < pages_.size(); ++p) looks.push_back(look(p));
    Look l = looks[after];
    // (a page after a video: a still picture, with the time and the place that the game's own pages have)
    if (l[0].name != "BACKGROUND") l[0] = {"BACKGROUND", kBlack}, l[size_t(StoryPart::Time)] = {"DISPLAYTIME", "5000"};
    if (l[1].name.empty()) l[1] = {"FONTCOLOR", kFont};
    if (l[size_t(StoryPart::Place)].name.empty() || l[size_t(StoryPart::Place)].name == "TEXTBOX") l[size_t(StoryPart::Place)] = {"SCREENLOWERLEFT", ""};
    const std::string n = eol();
    std::string t = b_[pages_[after].to - 1] == '\n' ? n : n + n;
    t += line("DISPLAYTIME", l[size_t(StoryPart::Time)].value.empty() ? "5000" : l[size_t(StoryPart::Time)].value) + n + line(l[0].name, l[0].value) + n + line(l[1].name, l[1].value) + n + n +
         line(l[size_t(StoryPart::Place)].name, "") + n + "</PAGE>" + n;
    insertAt(pages_[after].to, t);
    l[size_t(StoryPart::Time)] = setting(after + 1, StoryPart::Time);
    looks.insert(looks.begin() + long(after) + 1, l);
    return keep(looks), true;
}
bool MissionStory::duplicate(size_t page, std::string& error) {
    if (page >= pages_.size()) return error = "The text has no such page", false;
    std::vector<Look> looks;
    for (size_t p = 0; p < pages_.size(); ++p) looks.push_back(look(p));
    const Page& p = pages_[page];
    std::string t(b_.begin() + long(p.from), b_.begin() + long(p.to));
    if (!page) t = eol() + t;
    if (b_[p.to - 1] != '\n') t = eol() + t;
    insertAt(p.to, t);
    looks.insert(looks.begin() + long(page), looks[page]);
    return keep(looks), true;
}
std::string MissionStory::copy(size_t page) const {
    if (page >= pages_.size()) return {};
    std::string t;
    for (const std::string& o : others(page)) t += (validUtf8(o) ? o : text::narrow(text::widenLegacy(o))) + "\n";
    for (const StoryPart part : {StoryPart::Fade, StoryPart::Time, StoryPart::Picture, StoryPart::Font, StoryPart::Sound, StoryPart::Place}) {
        StorySetting s = setting(page, part);
        if (s.name.empty() && part == StoryPart::Picture) s = {"BACKGROUND", kBlack};
        if (s.name.empty() && part == StoryPart::Font) s = {"FONTCOLOR", kFont};
        if (!s.name.empty()) t += line(s.name, s.value) + "\n";
    }
    if (const std::string words = text(page); !words.empty()) t += words + "\n";
    return t + "</PAGE>\n";
}
bool MissionStory::paste(size_t after, const std::string& pages, std::string& error) {
    if (after >= pages_.size()) return error = "The text has no such page", false;
    const MissionStory from(Bytes(pages.begin(), pages.end()));
    if (!validUtf8(pages) || !from.pages()) return error = "The clipboard has no page", false;
    std::vector<Look> looks;
    for (size_t p = 0; p < pages_.size(); ++p) looks.push_back(look(p));
    const std::string n = eol();
    std::string t = b_[pages_[after].to - 1] == '\n' ? n : n + n;
    for (const Page& p : from.pages_)
        for (size_t k = p.from; k < p.to; ++k)
            if (const char c = char(from.b_[k]); c == '\n') t += n;
            else if (c != '\r') t += c;
    if (t.back() != '\n') t += n;
    insertAt(pages_[after].to, t);
    for (size_t p = 0; p < from.pages(); ++p) looks.insert(looks.begin() + long(after + 1 + p), from.look(p));
    return keep(looks), true;
}
bool MissionStory::remove(size_t page, std::string& error) {
    if (page >= pages_.size()) return error = "The text has no such page", false;
    if (pages_.size() == 1) return error = "The text needs at least one page", false;
    std::vector<Look> looks;
    for (size_t p = 0; p < pages_.size(); ++p) looks.push_back(look(p));
    looks.erase(looks.begin() + long(page));
    const bool open = b_[pages_[page].to - 1] != '\n';  // (the file ends with this page, and has no last line end)
    b_.erase(b_.begin() + long(pages_[page].from), b_.begin() + long(pages_[page].to));
    if (open && b_.back() == '\n') b_.pop_back();
    if (open && b_.back() == '\r') b_.pop_back();
    parse();
    return keep(looks), true;
}
bool MissionStory::move(size_t page, size_t to, std::string& error) {
    if (page >= pages_.size() || to >= pages_.size()) return error = "The text has no such page", false;
    if (page == to) return true;
    std::vector<Look> looks;
    for (size_t p = 0; p < pages_.size(); ++p) looks.push_back(look(p));
    if (b_[pages_.back().to - 1] != '\n') insertAt(b_.size(), eol());  // (the last line of a file can have no line end)
    const auto at = [&](size_t offset) { return b_.begin() + long(offset); };
    if (page < to) {
        std::rotate(at(pages_[page].from), at(pages_[page].to), at(pages_[to].to));
        std::rotate(looks.begin() + long(page), looks.begin() + long(page) + 1, looks.begin() + long(to) + 1);
    } else {
        std::rotate(at(pages_[to].from), at(pages_[page].from), at(pages_[page].to));
        std::rotate(looks.begin() + long(to), looks.begin() + long(page), looks.begin() + long(page) + 1);
    }
    parse();
    return keep(looks), true;
}

}  // namespace stardraft
