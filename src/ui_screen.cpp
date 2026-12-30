// The game's screens (stardraft/ui_screen.h): the changes, and StarCraft: Remastered's .ui.json files.
#include "stardraft/ui_screen.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <string_view>

#include "json.h"
#include "stardraft/dat_extras.h"
#include "utf8.h"

namespace stardraft {

namespace {

// --- The words of the format: the game's own list, rez\UISchema.json, and RC_FLC_HD, which only the screens have ---------------

struct TypeName {
    const char* name;
    UiKind kind;
};
constexpr TypeName kTypes[] = {
    {"PUSHBUTTON", UiKind::Button},   {"DEFPUSHBUTTON", UiKind::DefaultButton}, {"RADIOBUTTON", UiKind::Radio},    {"CHECKBOX", UiKind::Checkbox},
    {"LTEXT", UiKind::TextLeft},      {"CTEXT", UiKind::TextCenter},            {"RTEXT", UiKind::TextRight},      {"LISTBOX", UiKind::List},
    {"COMBOBOX", UiKind::DropDown},   {"SCROLLBAR", UiKind::ScrollBar},         {"EDITTEXT", UiKind::Edit},        {"RECT", UiKind::Picture},
    {"FLCBTN", UiKind::ArtButton},    {"TEXTBOX", UiKind::TextArea},            {"HOTBOX", UiKind::ClickArea},     {"FLC", UiKind::Animation},
    {"WEBBROWSER", UiKind::Web},
};
constexpr const char* kFlags =
    "RC_SMALLTEXT RC_BIGTEXT RC_BIGGERTEXT RC_TEXTKERN RC_NO_TEXTKERN RC_ANCHOR_TOPRIGHT RC_ANCHOR_CENTER RC_POPUP_BACKGROUND WS_TABSTOP WS_VISIBLE "
    "WS_HOTKEY WS_HOTVKEY SBS_VERT SBS_HORZ WS_EX_TRANSPARENT DS_ABSALIGN DS_SYSMODAL DS_LOCALEDIT DS_SETFONT DS_MODALFRAME DS_NOIDLEMSG "
    "DS_SETFOREGROUND WS_OVERLAPPED WS_POPUP WS_CHILD WS_MINIMIZE WS_DISABLED WS_CLIPSIBLINGS WS_CLIPCHILDREN WS_MAXIMIZE WS_CAPTION WS_BORDER "
    "WS_DLGFRAME WS_VSCROLL WS_HSCROLL WS_SYSMENU WS_THICKFRAME WS_GROUP WS_MINIMIZEBOX WS_MAXIMIZEBOX WS_TILED WS_ICONIC WS_SIZEBOX BS_PUSHBUTTON "
    "BS_DEFPUSHBUTTON BS_CHECKBOX BS_AUTOCHECKBOX BS_RADIOBUTTON BS_3STATE BS_AUTO3STATE BS_GROUPBOX BS_USERBUTTON BS_AUTORADIOBUTTON BS_OWNERDRAW "
    "BS_LEFTTEXT ES_LEFT ES_CENTER ES_RIGHT ES_MULTILINE ES_UPPERCASE ES_LOWERCASE ES_PASSWORD ES_AUTOVSCROLL ES_AUTOHSCROLL ES_NOHIDESEL "
    "ES_OEMCONVERT ES_READONLY ES_WANTRETURN SS_RIGHT SS_BLACKFRAME FLC_LOOP FLC_FADEIN FLC_FADED FLC_MOUSEOVER FB_EXCLUSIVE FB_PRESSED FB_HTEXTLEFT "
    "FB_HTEXTCENTER FB_HTEXTRIGHT FB_VTEXTTOP FB_VTEXTCENTER FB_VTEXTBOTTOM CTRL_TRANSLUCENT CTRL_ENTER CTRL_ESCAPE CTRL_BTN_RJUST RC_FLC_HD";

UiKind kindOf(const std::string& type) {
    for (const TypeName& t : kTypes)
        if (type == t.name) return t.kind;
    return UiKind::Other;
}
const char* typeOf(UiKind kind) {
    for (const TypeName& t : kTypes)
        if (t.kind == kind) return t.name;
    return "";
}
// A text area and a click area have the places of their edges in the file ([left, top, right, bottom], as in 1.16.1's dialogs), not a size.
bool hasEdges(const std::string& type) { return type == "TEXTBOX" || type == "HOTBOX"; }

// --- JSON with the place of each value -----------------------------------------------------------------------------------------

constexpr int kMin = -32768, kMax = 32767;  // (1.16.1's dialogs have 16 bits for a place and an id; the game's screens use -1 to 640)
constexpr int kMaxDepth = 64, kMaxParts = 16;
constexpr size_t kMaxFile = 4u << 20, kMaxValues = 200000;

struct Node;
struct NodeField {
    std::string name;
    size_t from = 0, end = 0;  // the name's place, with its quotes
    size_t value = 0;          // its number in Node::items
};
struct Node {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    size_t from = 0, to = 0;
    double n = 0;
    std::string s;
    std::vector<Node> items;  // an array's, or the fields' values
    std::vector<NodeField> fields;
    const Node* get(std::string_view name) const {
        for (const NodeField& f : fields)
            if (f.name == name) return &items[f.value];
        return nullptr;
    }
};

struct NodeReader {
    const std::string& t;
    size_t i = 0;
    size_t values = 0;
    std::string error{};
    bool fail(const std::string& what, size_t at) {
        if (error.empty()) error = "Line " + std::to_string(1 + std::count(t.begin(), t.begin() + std::ptrdiff_t(std::min(at, t.size())), '\n')) + ": " + what + ".";
        return false;
    }
    void space() {
        while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\r' || t[i] == '\n')) ++i;
    }
    bool take(char c) {
        space();
        return i < t.size() && t[i] == c ? ++i, true : false;
    }
    bool string(std::string& out) {
        const size_t from = i;
        for (++i; i < t.size() && t[i] != '"'; ++i) {
            if (static_cast<unsigned char>(t[i]) < 0x20) return fail("a text has no closing quote", from);
            if (t[i] != '\\') continue;
            ++i;
            if (i >= t.size() || !std::strchr("\"\\/bfnrtu", t[i]) || !t[i]) return fail("a text has an invalid escape", from);
        }
        if (i >= t.size()) return fail("a text has no closing quote", from);
        ++i;
        const std::string part = t.substr(from, i - from);
        JsonParser p{part};
        out = p.string();
        return p.ok && validUtf8(out) ? true : fail("a text has an invalid escape", from);
    }
    bool value(Node& v, int depth = 0) {
        space();
        v.from = i;
        if (i >= t.size()) return fail("the file ends too early", i);
        if (depth > kMaxDepth) return fail("too many levels", i);
        if (++values > kMaxValues) return fail("too many values", i);
        const char c = t[i];
        if (c == '"') {
            v.type = Node::Type::String;
            if (!string(v.s)) return false;
        } else if (c == '[' || c == '{') {
            const char end = c == '[' ? ']' : '}';
            v.type = c == '[' ? Node::Type::Array : Node::Type::Object;
            ++i;
            if (!take(end)) {
                std::set<std::string> names;
                do {
                    if (c == '{') {
                        NodeField f;
                        space();
                        f.from = i, f.value = v.items.size();
                        if (i >= t.size() || t[i] != '"') return fail("a property name is missing", i);
                        if (!string(f.name)) return false;
                        f.end = i;
                        if (!names.insert(f.name).second) return fail("two properties have the same name", f.from);
                        if (!take(':')) return fail("a colon is missing", i);
                        v.fields.push_back(std::move(f));
                    }
                    v.items.emplace_back();
                    if (!value(v.items.back(), depth + 1)) return false;
                } while (take(','));
                if (!take(end)) return fail(c == '[' ? "a comma or ] is missing" : "a comma or } is missing", i);
            }
        } else if (t.compare(i, 4, "true") == 0 || t.compare(i, 5, "false") == 0) {
            v.type = Node::Type::Bool, i += c == 't' ? 4 : 5;
        } else if (t.compare(i, 4, "null") == 0) {
            i += 4;
        } else {
            const size_t from = i;
            const auto digits = [&] {
                const size_t at = i;
                while (i < t.size() && t[i] >= '0' && t[i] <= '9') ++i;
                return i > at;
            };
            if (t[i] == '-') ++i;
            const size_t first = i;
            bool ok = digits() && (t[first] != '0' || i == first + 1);
            if (ok && i < t.size() && t[i] == '.') ++i, ok = digits();
            if (ok && i < t.size() && (t[i] == 'e' || t[i] == 'E')) {
                ++i;
                if (i < t.size() && (t[i] == '+' || t[i] == '-')) ++i;
                ok = digits();
            }
            if (!ok) return fail("a value is not valid", from);
            v.type = Node::Type::Number;
            v.n = std::strtod(t.substr(from, i - from).c_str(), nullptr);  // (too large: infinity, which no whole number is)
        }
        v.to = i;
        return true;
    }
    bool file(Node& root) {
        if (t.size() > kMaxFile) return error = "The file is too large.", false;
        if (!validUtf8(t)) return error = "The file is not UTF-8 text.", false;
        i = t.starts_with("\xEF\xBB\xBF") ? 3 : 0;
        if (!value(root)) return false;
        space();
        return i == t.size() || fail("there is text after the end", i);
    }
};

bool whole(const Node& n, int& out) {
    if (n.type != Node::Type::Number || !(n.n >= kMin && n.n <= kMax) || n.n != std::floor(n.n)) return false;
    return out = int(n.n), true;
}

// --- The file's text to a UiScreen ---------------------------------------------------------------------------------------------

const std::set<std::string, std::less<>> kKnown = {"type", "content", "id", "rect", "flags", "children"}, kKnownScreen = {"type", "name", "rect", "style", "children"};

bool readRect(NodeReader& r, const Node& o, bool edges, UiRect& out) {
    const Node* n = o.get("rect");
    int v[4];
    if (!n) return r.fail("\"rect\" is missing", o.from);
    bool ok = n->type == Node::Type::Array && n->items.size() == 4;
    for (size_t k = 0; ok && k < 4; ++k) ok = whole(n->items[k], v[k]);
    if (!ok) return r.fail("\"rect\" needs 4 whole numbers from " + std::to_string(kMin) + " to " + std::to_string(kMax), n->from);
    out = {v[0], v[1], edges ? v[2] - v[0] : v[2], edges ? v[3] - v[1] : v[3]};
    return true;
}
bool readText(NodeReader& r, const Node& o, const char* name, bool needed, std::string& out) {
    const Node* n = o.get(name);
    if (!n && !needed) return true;
    if (!n) return r.fail("\"" + std::string(name) + "\" is missing", o.from);
    if (n->type != Node::Type::String) return r.fail("\"" + std::string(name) + "\" is not a text", n->from);
    out = n->s;
    return true;
}
bool readWords(NodeReader& r, const Node& o, const char* name, std::vector<std::string>& out) {
    const Node* n = o.get(name);
    if (!n || n->type == Node::Type::Null) return true;
    bool ok = n->type == Node::Type::Array;
    for (const Node& w : n->items) ok = ok && w.type == Node::Type::String, out.push_back(w.s);
    return ok || r.fail("\"" + std::string(name) + "\" is not a list of words", n->from);
}
void readOther(const std::string& text, const Node& o, const std::set<std::string, std::less<>>& known, std::vector<UiProperty>& out) {
    for (const NodeField& f : o.fields)
        if (const Node& v = o.items[f.value]; !known.contains(f.name)) out.push_back({f.name, text.substr(v.from, v.to - v.from)});
}
// The children of `o`. A control's `source` is its number in the order of the file.
bool readControls(NodeReader& r, const Node& o, std::vector<UiControl>& out, int& last, int depth = 0) {
    const Node* n = o.get("children");
    if (!n || n->type == Node::Type::Null) return true;
    if (n->type != Node::Type::Array) return r.fail("\"children\" is not a list", n->from);
    if (depth > kMaxParts) return r.fail("too many levels", n->from);
    for (const Node& c : n->items) {
        if (c.type != Node::Type::Object) return r.fail("a control is not in { }", c.from);
        UiControl u;
        u.source = last++, u.key = last;
        if (!readText(r, c, "type", true, u.type) || !readText(r, c, "content", false, u.content) || !readRect(r, c, hasEdges(u.type), u.rect) || !readWords(r, c, "flags", u.flags)) return false;
        if (const Node* id = c.get("id"); id && !whole(*id, u.id)) return r.fail("\"id\" needs a whole number from " + std::to_string(kMin) + " to " + std::to_string(kMax), id->from);
        readOther(r.t, c, kKnown, u.other);
        if (!readControls(r, c, u.parts, last, depth + 1)) return false;
        out.push_back(std::move(u));
    }
    return true;
}
void numbered(const Node& o, std::vector<const Node*>& out) {  // the same order as readControls
    if (const Node* n = o.get("children"))
        for (const Node& c : n->items) out.push_back(&c), numbered(c, out);
}

// --- A UiScreen into the file's text -------------------------------------------------------------------------------------------

struct Writer {
    const std::string& t;
    std::vector<const Node*> controls{};  // by UiControl::source
    std::string nl = "\n";
    std::string error{};

    struct Change {
        size_t from, to;
        std::string text;
    };
    using Changes = std::vector<Change>;

    std::string between(size_t from, size_t to) const { return t.substr(from, to - from); }
    std::string apply(size_t from, size_t to, Changes& changes) const {
        std::stable_sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.from < b.from; });
        std::string o;
        for (const Change& c : changes) o.append(t, from, c.from - from), o += c.text, from = c.to;
        return o.append(t, from, to - from);
    }
    bool fail(const std::string& what) {
        if (error.empty()) error = what;
        return false;
    }
    bool number(int v) { return (v >= kMin && v <= kMax) || fail("The number " + std::to_string(v) + " is not from " + std::to_string(kMin) + " to " + std::to_string(kMax) + "."); }
    std::string text(const std::string& s) {
        if (!validUtf8(s)) fail("A text is not UTF-8.");
        return quote(s);
    }
    // What is between two items of a list or object, and before its first one.
    std::string lead(const Node& n) const { return n.items.empty() ? std::string() : between(n.from + 1, n.fields.empty() ? n.items[0].from : n.fields[0].from); }
    std::string gap(const Node& n) const {
        const size_t count = n.items.size();
        if (const std::string first = lead(n); count < 2 || first.find('\n') != std::string::npos) return "," + first;
        return between(n.items[count - 2].to, n.fields.empty() ? n.items[count - 1].from : n.fields[count - 1].from);
    }

    struct Fields {  // the changes to one object of the file
        const Node& o;
        Changes changes{};
        std::string added{};
    };
    void field(Fields& f, const std::string& name, const std::string& value) {
        if (const Node* n = f.o.get(name)) return f.changes.push_back({n->from, n->to, value});
        f.added += gap(f.o) + text(name) + between(f.o.fields[0].end, f.o.items[0].from) + value;
    }
    std::string done(Fields& f) {
        if (const size_t end = f.o.items.back().to; !f.added.empty()) f.changes.push_back({end, end, f.added});
        return apply(f.o.from, f.o.to, f.changes);
    }
    void textField(Fields& f, const std::string& name, const std::string& now) {
        const Node* n = f.o.get(name);
        if (n ? n->s != now : !now.empty()) field(f, name, text(now));
    }
    void rectField(Fields& f, const UiRect& now, bool edges) {
        const int v[4] = {now.x, now.y, edges ? now.x + now.w : now.w, edges ? now.y + now.h : now.h};
        const Node& n = *f.o.get("rect");
        for (size_t k = 0; k < 4; ++k)
            if (number(v[k]) && n.items[k].n != v[k]) f.changes.push_back({n.items[k].from, n.items[k].to, std::to_string(v[k])});
    }
    void wordsField(Fields& f, const std::string& name, const std::vector<std::string>& now) {
        const Node* n = f.o.get(name);
        std::vector<std::string> was;
        if (n)
            for (const Node& w : n->items) was.push_back(w.s);
        if (was == now) return;
        const bool list = n && n->type == Node::Type::Array && !n->items.empty();
        std::string o = "[" + (list ? lead(*n) : "");
        for (size_t k = 0; k < now.size(); ++k) o += (k ? was.size() > 1 ? gap(*n) : "," : "") + text(now[k]);
        field(f, name, now.empty() ? "[]" : o + (list ? between(n->items.back().to, n->to) : "]"));
    }
    void otherFields(Fields& f, const std::vector<UiProperty>& now) {
        for (const UiProperty& p : now) {
            const Node* n = f.o.get(p.name);
            if (!n || between(n->from, n->to) != p.value) field(f, p.name, p.value);
        }
    }

    // The place of a new control in the text: `indent` is the start of its first line, `step` one level more.
    struct Style {
        std::string indent, step;
        bool lines = true;
    };
    std::string fresh(const UiControl& c, const Style& s) {
        const std::string in = s.lines ? nl + s.indent + s.step : "";
        const bool edges = hasEdges(c.type);
        const int v[4] = {c.rect.x, c.rect.y, edges ? c.rect.x + c.rect.w : c.rect.w, edges ? c.rect.y + c.rect.h : c.rect.h};
        for (const int k : v) number(k);
        number(c.id);
        std::string o = "{" + in + "\"type\": " + text(c.type) + "," + in + "\"content\": " + text(c.content) + "," + in + "\"id\": " + std::to_string(c.id) + "," + in + "\"rect\": [";
        for (size_t k = 0; k < 4; ++k) o += (k ? "," : "") + std::to_string(v[k]);
        o += "]," + in + "\"flags\": ";
        if (c.flags.empty() && edges) o += "null";
        else {
            o += "[";
            for (size_t k = 0; k < c.flags.size(); ++k) o += (k ? "," : "") + text(c.flags[k]);
            o += "]";
        }
        for (const UiProperty& p : c.other) o += "," + in + text(p.name) + ": " + p.value;
        o += "," + in + "\"children\": " + (c.parts.empty() ? "null" : newList(c.parts, {s.indent + s.step, s.step, s.lines}));
        return o + (s.lines ? nl + s.indent : "") + "}";
    }
    std::string newList(const std::vector<UiControl>& list, const Style& s) {
        const Style item{s.indent + s.step, s.step, s.lines};
        std::string o = "[";
        for (size_t k = 0; k < list.size(); ++k) o += (k ? "," : "") + (s.lines ? nl + item.indent : "") + one(list[k], item);
        return o + (s.lines ? nl + s.indent : "") + "]";
    }
    // The spaces at the start of the line of `at`; `lines`: there is nothing else before it.
    Style styleAt(size_t at) const {
        const size_t line = at ? t.rfind('\n', at - 1) : std::string::npos;
        Style s{"", "  ", line != std::string::npos};
        for (size_t k = s.lines ? line + 1 : at; k < at && (t[k] == ' ' || t[k] == '\t'); ++k) s.indent += t[k];
        if (!s.indent.empty() && s.indent[0] == '\t') s.step = "\t";
        return s;
    }
    std::string one(const UiControl& c, const Style& s) {
        if (c.source < 0) return fresh(c, s);
        if (size_t(c.source) >= controls.size()) return fail("The controls are not this file's."), std::string();
        const Node& o = *controls[size_t(c.source)];
        Fields f{o};
        textField(f, "type", c.type);
        textField(f, "content", c.content);
        int id = 0;
        if (const Node* n = o.get("id")) whole(*n, id);
        if (id != c.id && number(c.id)) field(f, "id", std::to_string(c.id));
        rectField(f, c.rect, hasEdges(c.type));
        wordsField(f, "flags", c.flags);
        otherFields(f, c.other);
        childrenField(f, c.parts);
        return done(f);
    }
    void childrenField(Fields& f, const std::vector<UiControl>& now) {
        const Node* n = f.o.get("children");
        const size_t count = n ? n->items.size() : 0;
        if (!count) {
            if (!now.empty()) field(f, "children", newList(now, styleAt(f.o.fields[0].from)));
            return;
        }
        if (now.empty()) return field(f, "children", "[]");
        // Each control as it is now, between it what was between the same two controls, else gap().
        const auto place = [&](const UiControl& c) {
            if (c.source < 0 || size_t(c.source) >= controls.size()) return count;
            const Node *o = controls[size_t(c.source)], *first = n->items.data();
            const std::less<const Node*> before;
            return before(o, first) || !before(o, first + count) ? count : size_t(o - first);
        };
        const Style s = styleAt(n->items[0].from);
        std::string o = "[" + lead(*n);
        for (size_t k = 0, was = count; k < now.size(); ++k) {
            const size_t at = place(now[k]);
            if (k) o += at < count && was + 1 == at ? between(n->items[was].to, n->items[at].from) : gap(*n);
            o += one(now[k], s), was = at;
        }
        o += between(n->items.back().to, n->to);
        if (o != between(n->from, n->to)) field(f, "children", o);
    }
};

// --- The changes ---------------------------------------------------------------------------------------------------------------

std::vector<UiControl>* listOf(std::vector<UiControl>& list, int key, size_t& at) {
    for (size_t k = 0; k < list.size(); ++k) {
        if (list[k].key == key) return at = k, &list;
        if (auto* in = listOf(list[k].parts, key, at)) return in;
    }
    return nullptr;
}
template <class F>
void each(const std::vector<UiControl>& list, const F& f, const UiControl* parent = nullptr) {
    for (const UiControl& c : list) f(c, parent), each(c.parts, f, &c);
}
UiControl* found(UiScreen& s, int key, std::string& error) {
    UiControl* c = uiFind(s, key);
    if (!c) error = "The control is not in the screen.";
    return c;
}
bool hasId(const UiScreen& s, int id) {
    return std::any_of(s.controls.begin(), s.controls.end(), [&](const UiControl& c) { return c.id == id; });
}
const UiControl* withId(const UiScreen& s, int id) {
    const auto it = std::find_if(s.controls.begin(), s.controls.end(), [&](const UiControl& c) { return c.id == id; });
    return id == -1 || it == s.controls.end() ? nullptr : &*it;
}
bool sameControl(const UiControl& game, const UiControl& c) {
    return game.id == c.id && game.type == c.type && ((c.id != -1 && uiContentIsFile(c.kind())) || game.content.empty() || game.content == c.content);
}
std::ptrdiff_t partsLike(const UiControl& in, const UiControl& part) {
    return std::count_if(in.parts.begin(), in.parts.end(), [&](const UiControl& p) { return p.type == part.type && p.has("RC_FLC_HD") == part.has("RC_FLC_HD"); });
}
bool standsIn(const UiScreen& s, const UiControl& c) { return s.standIns.contains(c.id); }
// New keys for a copy. `fresh`: it is not of the file that is open.
void renumber(UiScreen& s, UiControl& c, bool fresh) {
    c.key = ++s.lastKey;
    if (fresh) c.source = -1;
    for (UiControl& p : c.parts) renumber(s, p, fresh);
}
int putAt(UiScreen& s, const UiControl& control, size_t at) {
    UiControl c = control;
    renumber(s, c, true);
    const int key = c.key;
    s.controls.insert(s.controls.begin() + std::ptrdiff_t(at), std::move(c));
    return key;
}
// The controls in their order, with the game's that are out (other ones have their IDs) at their places. Not the one with the ID `but`.
struct Slot {
    std::pair<int, std::string> is;  // as in UiStandIn::under
    int key = 0;                     // 0: it is out
};
std::vector<Slot> orderOf(const UiScreen& s, int but) {
    std::vector<Slot> all;
    for (const UiControl& c : s.controls) {
        const auto it = s.standIns.find(c.id);
        all.push_back({{it == s.standIns.end() ? c.id : it->second.own.value_or(c.id), c.content}, c.key});
    }
    std::vector<const UiStandIn*> out;
    for (const auto& [id, n] : s.standIns)
        if (n.game && id != but) out.push_back(&n);
    // Each over the nearest of those under it. When that one is out too, it is first; `force`: they wait for each other.
    for (bool force = false; !out.empty();) {
        const size_t before = out.size();
        std::erase_if(out, [&](const UiStandIn* n) {
            if (force && out.size() != before) return false;
            auto at = all.begin();
            bool found = n->under.empty();
            for (const auto& u : n->under) {
                if (const auto o = std::find_if(all.begin(), all.end(), [&](const Slot& a) { return a.is == u; }); o != all.end()) {
                    at = o + 1, found = true;
                    break;
                }
                if (!force && std::any_of(out.begin(), out.end(), [&](const UiStandIn* o) { return o != n && o->game && o->game->id == u.first && o->game->content == u.second; })) return false;
            }
            if (found) all.insert(at, Slot{{n->game->id, n->game->content}});
            return true;
        });
        force = out.size() == before;
    }
    return all;
}
// The game's control with the ID comes back when no control has the ID any more: over the nearest of the controls that were under it.
bool restore(UiScreen& s, const UiScreen& game, int id, const UiStandIn& was, std::string& error) {
    const UiControl* g = withId(game, id);
    if (!g || hasId(s, id)) return true;
    if (!was.game || was.game->id != id) return uiPutBack(s, game, *g, error);
    if (was.under.empty()) return putAt(s, *was.game, 0);
    const std::vector<Slot> all = orderOf(s, id);
    for (const auto& u : was.under)
        if (const auto at = std::find_if(all.begin(), all.end(), [&](const Slot& o) { return o.is == u; }); at != all.end())
            return putAt(s, *was.game, size_t(std::count_if(all.begin(), at + 1, [](const Slot& o) { return o.key != 0; })));
    return uiPutBack(s, game, *was.game, error);
}
bool inRange(int v) { return v >= kMin && v <= kMax; }
bool goodRect(const UiRect& r, bool edges, std::string& error) {
    if (!inRange(r.x) || !inRange(r.y) || r.w < 0 || r.h < 0 || !inRange(r.w) || !inRange(r.h) || (edges && (!inRange(r.x + r.w) || !inRange(r.y + r.h))))
        return error = "The position or size is too large, or the size is below 0.", false;
    return true;
}
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool fileFits(UiKind kind, const std::string& file) {
    const std::string f = lower(file);
    if (kind == UiKind::Picture) return f.ends_with(".dds") || f.ends_with(".pcx");
    if (kind == UiKind::Animation) return f.ends_with(".webm");
    return f.ends_with(".html");
}

}  // namespace

const char* uiKindTitle(UiKind kind) {
    switch (kind) {
    case UiKind::Button: return "Button";
    case UiKind::DefaultButton: return "Default button";
    case UiKind::Radio: return "Radio button";
    case UiKind::Checkbox: return "Checkbox";
    case UiKind::TextLeft: return "Text, left";
    case UiKind::TextCenter: return "Text, centered";
    case UiKind::TextRight: return "Text, right";
    case UiKind::List: return "List";
    case UiKind::DropDown: return "Drop-down list";
    case UiKind::ScrollBar: return "Slider";
    case UiKind::Edit: return "Text box";
    case UiKind::Picture: return "Picture";
    case UiKind::ArtButton: return "Picture button";
    case UiKind::TextArea: return "Text area";
    case UiKind::ClickArea: return "Click area";
    case UiKind::Animation: return "Animation";
    case UiKind::Web: return "Web page";
    case UiKind::Other: break;
    }
    return "Other";
}
bool uiKindIsPart(UiKind kind) { return kind == UiKind::TextArea || kind == UiKind::ClickArea || kind == UiKind::Animation; }
bool uiContentIsFile(UiKind kind) { return kind == UiKind::Picture || kind == UiKind::Animation || kind == UiKind::Web; }
UiKind UiControl::kind() const { return kindOf(type); }
bool UiControl::has(const std::string& flag) const { return std::find(flags.begin(), flags.end(), flag) != flags.end(); }

UiControl* uiFind(UiScreen& screen, int key) {
    size_t at = 0;
    auto* list = listOf(screen.controls, key, at);
    return list ? &(*list)[at] : nullptr;
}
const UiControl* uiFind(const UiScreen& screen, int key) { return uiFind(const_cast<UiScreen&>(screen), key); }

bool uiSetRect(UiScreen& screen, int key, const UiRect& rect, std::string& error) {
    UiControl* c = found(screen, key, error);
    if (!c || !goodRect(rect, hasEdges(c->type), error)) return false;
    return c->rect = rect, true;
}
bool uiSetText(UiScreen& screen, int key, const std::string& content, std::string& error) {
    UiControl* c = found(screen, key, error);
    if (!c) return false;
    if (uiContentIsFile(c->kind()) || uiKindIsPart(c->kind())) return error = "This control has no text.", false;
    if (!validUtf8(content)) return error = "The text is not UTF-8.", false;
    return c->content = content, true;
}
bool uiSetFile(UiScreen& screen, int key, const std::string& file, std::string& error) {
    UiControl* c = found(screen, key, error);
    if (!c) return false;
    const UiKind kind = c->kind();
    if (!uiContentIsFile(kind)) return error = "This control has no file.", false;
    if (!validUtf8(file)) return error = "The file name is not UTF-8.", false;
    if (!(file.empty() && kind != UiKind::Animation) && !fileFits(kind, file))
        return error = kind == UiKind::Picture ? "A picture needs a .dds or .pcx name." : kind == UiKind::Animation ? "An animation needs a .webm name." : "A web page needs an .html name.", false;
    return c->content = file, true;
}
int uiFreeId(const UiScreen& screen, const UiScreen* game) {
    std::set<int> ids;
    if (game)
        for (const UiControl& c : game->controls) ids.insert(c.id);
    each(screen.controls, [&](const UiControl& c, const UiControl*) { ids.insert(c.id); });
    int id = -2;
    while (ids.contains(id)) --id;
    return id;
}
bool uiSetId(UiScreen& screen, int key, int id, std::string& error) {
    UiControl* c = found(screen, key, error);
    if (!c) return false;
    if (!inRange(id)) return error = "The ID is not from " + std::to_string(kMin) + " to " + std::to_string(kMax) + ".", false;
    if (id != -1 && !uiKindIsPart(c->kind()) && std::any_of(screen.controls.begin(), screen.controls.end(), [&](const UiControl& o) { return o.key != key && o.id == id; }))
        return error = "Another control has the ID " + std::to_string(id) + ".", false;
    return c->id = id, true;
}
bool uiSetType(UiScreen& screen, int key, const std::string& type, std::string& error) {
    UiControl* c = found(screen, key, error);
    if (!c) return false;
    const UiKind kind = kindOf(type);
    if (kind == UiKind::Other) return error = "The game has no control type " + type + ".", false;
    if (uiKindIsPart(kind) != uiKindIsPart(c->kind()) || (!c->parts.empty() && kind != UiKind::ArtButton)) return error = "Only a picture button has parts.", false;
    if (!goodRect(c->rect, hasEdges(type), error)) return false;
    return c->type = type, true;
}
bool uiSetFlag(UiScreen& screen, int key, const std::string& flag, bool on, std::string& error) {
    UiControl* c = found(screen, key, error);
    if (!c) return false;
    if (c->has(flag) == on) return true;
    if (!on) return std::erase(c->flags, flag), true;
    const auto& all = uiFlagNames();
    if (std::find(all.begin(), all.end(), flag) == all.end()) return error = "The game has no flag " + flag + ".", false;
    return c->flags.push_back(flag), true;
}
bool uiSetVisible(UiScreen& screen, int key, bool visible, std::string& error) {
    const UiControl* c = found(screen, key, error);
    if (!c) return false;
    if (uiKindIsPart(c->kind())) return error = "Only the whole button can be hidden.", false;
    return uiSetFlag(screen, key, "WS_VISIBLE", visible, error);
}
bool uiSetOther(UiScreen& screen, int key, const std::string& name, const std::string& value, std::string& error) {
    UiControl* c = found(screen, key, error);
    if (!c) return false;
    if (name.empty() || !validUtf8(name) || kKnown.contains(name)) return error = "The property needs another name.", false;
    NodeReader r{value};
    Node n;
    if (!r.file(n) || n.from != 0 || n.to != value.size()) return error = "The value is not valid JSON.", false;
    for (UiProperty& p : c->other)
        if (p.name == name) return p.value = value, true;
    return c->other.push_back({name, value}), true;
}

int uiAdd(UiScreen& screen, UiKind kind, const UiRect& rect, std::string& error, int parent) {
    UiControl c;
    c.type = typeOf(kind), c.rect = rect;
    if (c.type.empty()) return error = "This kind of control is unknown.", 0;
    if (!goodRect(rect, hasEdges(c.type), error)) return 0;
    UiControl* in = parent ? found(screen, parent, error) : nullptr;
    if (parent && !in) return 0;
    if (uiKindIsPart(kind) != (in && in->kind() == UiKind::ArtButton) || (in && !uiKindIsPart(kind))) return error = "Only a picture button has parts.", 0;
    // The flags that the game's own controls of the kind have.
    if (kind == UiKind::Animation) c.flags = {"FLC_LOOP"};
    else if (!in) c.flags = {"WS_VISIBLE"};
    if (kind == UiKind::Picture) c.flags.push_back("CTRL_TRANSLUCENT");
    if (kind == UiKind::Button || kind == UiKind::DefaultButton || kind == UiKind::Radio || kind == UiKind::Checkbox || kind == UiKind::List || kind == UiKind::DropDown || kind == UiKind::ScrollBar ||
        kind == UiKind::Edit || kind == UiKind::ArtButton)
        c.flags.push_back("WS_TABSTOP");
    if (kind == UiKind::ScrollBar) c.flags.push_back("SBS_HORZ");
    if (kind == UiKind::ArtButton) c.flags.insert(c.flags.end(), {"FB_HTEXTCENTER", "FB_VTEXTCENTER"});
    c.id = in ? 0 : uiFreeId(screen);  // (a part has 0)
    c.key = ++screen.lastKey;
    (in ? in->parts : screen.controls).push_back(std::move(c));
    return screen.lastKey;
}
int uiCopy(UiScreen& screen, int key, std::string& error) {
    size_t at = 0;
    auto* list = listOf(screen.controls, key, at);
    if (!list) return error = "The control is not in the screen.", 0;
    UiControl c = (*list)[at];
    if (!uiKindIsPart(c.kind())) c.id = uiFreeId(screen);
    renumber(screen, c, false);
    const int out = c.key;
    list->insert(list->begin() + std::ptrdiff_t(at) + 1, std::move(c));
    return out;
}
bool uiDelete(UiScreen& screen, int key, std::string& error) {
    size_t at = 0;
    auto* list = listOf(screen.controls, key, at);
    if (!list) return error = "The control is not in the screen.", false;
    return list->erase(list->begin() + std::ptrdiff_t(at)), true;
}
bool uiOrder(UiScreen& screen, int key, int by, std::string& error) {
    size_t at = 0;
    auto* list = listOf(screen.controls, key, at);
    if (!list) return error = "The control is not in the screen.", false;
    const auto to = std::ptrdiff_t(std::clamp<long long>((long long)(at) + by, 0, (long long)(list->size()) - 1));
    const auto b = list->begin();
    if (const auto from = std::ptrdiff_t(at); to > from) std::rotate(b + from, b + from + 1, b + to + 1);
    else std::rotate(b + to, b + from, b + from + 1);
    return true;
}

const UiControl* uiGameControl(const UiScreen& screen, const UiScreen& game, const UiControl& control) {
    if (standsIn(screen, control)) return nullptr;
    const auto it = std::find_if(game.controls.begin(), game.controls.end(), [&](const UiControl& g) { return sameControl(g, control); });
    return it == game.controls.end() ? nullptr : &*it;
}
std::vector<const UiControl*> uiMissing(const UiScreen& screen, const UiScreen& game) {
    std::vector<const UiControl*> out;
    for (const UiControl& g : game.controls)
        if (g.id > 0 && !hasId(screen, g.id)) out.push_back(&g);
    return out;
}
int uiPutBack(UiScreen& screen, const UiScreen& game, const UiControl& control, std::string& error) {
    size_t from = 0, at = 0;
    while (from < game.controls.size() && game.controls[from].id != control.id) ++from;
    if (control.id == -1 || from == game.controls.size()) return error = "The game does not have the control.", 0;
    if (hasId(screen, control.id)) return error = "Another control has the ID " + std::to_string(control.id) + ".", 0;
    // After the nearest of the game's controls before it that the screen has.
    while (from-- > 0 && !at)
        for (size_t k = 0; k < screen.controls.size() && !at; ++k)
            if (!standsIn(screen, screen.controls[k]) && sameControl(game.controls[from], screen.controls[k])) at = k + 1;
    return putAt(screen, control, at);
}
bool uiSetRole(UiScreen& screen, const UiScreen& game, int key, int id, std::string& error) {
    UiScreen n = screen;
    const UiControl* c = found(n, key, error);
    if (!c) return false;
    if (uiKindIsPart(c->kind())) return error = "A part of a button has no ID.", false;
    const int was = c->id;
    if (was == id) return true;
    UiStandIn before, now;
    const std::vector<Slot> all = orderOf(n, id);
    if (const auto it = n.standIns.find(was); it != n.standIns.end()) before = std::move(it->second), n.standIns.erase(it), now.own = before.own;
    else if (!withId(game, was)) now.own = was;
    if (withId(game, id)) {
        const auto o = std::find_if(n.controls.begin(), n.controls.end(), [&](const UiControl& u) { return u.key != key && u.id == id && uiGameControl(n, game, u); });
        if (o != n.controls.end()) {
            auto at = std::find_if(all.begin(), all.end(), [&](const Slot& u) { return u.key == o->key; });
            while (at != all.begin()) now.under.push_back((--at)->is);
            now.game = std::move(*o);
            renumber(n, *now.game, true);
            n.controls.erase(o);
        }
    }
    if (!uiSetId(n, key, id, error)) return false;
    if (withId(game, id)) n.standIns[id] = std::move(now);
    if (!restore(n, game, was, before, error)) return false;
    return screen = std::move(n), true;
}
bool uiRemove(UiScreen& screen, const UiScreen& game, int key, std::string& error) {
    UiScreen n = screen;
    const UiControl* c = found(n, key, error);
    if (!c) return false;
    const bool part = uiKindIsPart(c->kind());
    const int id = c->id;
    UiStandIn was;
    if (const auto it = part ? n.standIns.end() : n.standIns.find(id); it != n.standIns.end()) was = std::move(it->second), n.standIns.erase(it);
    if (!uiDelete(n, key, error) || (!part && !restore(n, game, id, was, error))) return false;
    return screen = std::move(n), true;
}
bool uiPartStays(const UiScreen& screen, const UiScreen& game, int key) {
    for (const UiControl& c : screen.controls) {
        const auto part = std::find_if(c.parts.begin(), c.parts.end(), [&](const UiControl& p) { return p.key == key; });
        if (part == c.parts.end()) continue;
        const UiControl* g = c.id == -1 ? uiGameControl(screen, game, c) : withId(game, c.id);
        return g && partsLike(c, *part) <= partsLike(*g, *part);
    }
    return false;
}

const std::vector<std::string>& uiTypeNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> v;
        for (const TypeName& t : kTypes) v.push_back(t.name);
        return v;
    }();
    return names;
}
const std::vector<std::string>& uiFlagNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> v;
        for (std::string_view s = kFlags; !s.empty();) {
            const size_t e = std::min(s.find(' '), s.size());
            v.emplace_back(s.substr(0, e)), s.remove_prefix(std::min(e + 1, s.size()));
        }
        return v;
    }();
    return names;
}

std::vector<UiProblem> uiCheck(const UiScreen& screen) {
    std::vector<UiProblem> out;
    const std::set<std::string> flags(uiFlagNames().begin(), uiFlagNames().end());
    for (const std::string& f : screen.style)
        if (!flags.contains(f)) out.push_back({0, "The game has no flag " + f + "."});
    std::string error;
    if (!goodRect(screen.rect, false, error)) out.push_back({0, error});
    std::set<int> ids;
    each(screen.controls, [&](const UiControl& c, const UiControl* parent) {
        const UiKind kind = c.kind();
        const auto add = [&](const std::string& text) { out.push_back({c.key, text}); };
        if (kind == UiKind::Other) add("The game has no control type " + c.type + ".");
        for (const std::string& f : c.flags)
            if (!flags.contains(f)) add("The game has no flag " + f + ".");
        if (!goodRect(c.rect, hasEdges(c.type), error)) add(error);
        if (!parent && c.id != -1 && !ids.insert(c.id).second) add("Another control has the ID " + std::to_string(c.id) + " too.");
        if (kind != UiKind::Other && uiKindIsPart(kind) != (parent && parent->kind() == UiKind::ArtButton)) add("Only a picture button has parts.");
        if (uiContentIsFile(kind) && !(c.content.empty() && kind != UiKind::Animation) && !fileFits(kind, c.content)) add("The file name has the wrong type.");
    });
    return out;
}

unsigned char uiHotkey(const UiControl& control, const std::string& text) {
    return !text.empty() && (control.has("WS_HOTKEY") || control.has("WS_HOTVKEY")) ? static_cast<unsigned char>(text[0]) : static_cast<unsigned char>(0);
}

// --- .ui.json ------------------------------------------------------------------------------------------------------------------

bool UiScreenFile::read(const Bytes& file, UiScreen& out, std::string& error) {
    std::string text(file.begin(), file.end());
    NodeReader r{text};
    Node root;
    UiScreen s;
    std::string type;
    const auto screen = [&] {
        if (!r.file(root)) return false;
        if (root.type != Node::Type::Object) return r.fail("the screen is not in { }", root.from);
        if (!readText(r, root, "type", true, type)) return false;
        if (type != "DIALOG") return r.fail("the type is not DIALOG", root.get("type")->from);
        if (!readText(r, root, "name", false, s.name) || !readRect(r, root, false, s.rect) || !readWords(r, root, "style", s.style)) return false;
        readOther(text, root, kKnownScreen, s.other);
        return readControls(r, root, s.controls, s.lastKey);
    };
    if (!screen()) return error = r.error, false;
    out = std::move(s), text_ = std::move(text);
    return true;
}

bool UiScreenFile::write(const UiScreen& screen, Bytes& out, std::string& error) const {
    NodeReader r{text_};
    Node root;
    if (!r.file(root) || root.type != Node::Type::Object || root.items.empty()) return error = "No screen is open.", false;
    Writer w{text_};
    numbered(root, w.controls);
    if (text_.find("\r\n") != std::string::npos) w.nl = "\r\n";
    Writer::Fields f{root};
    w.textField(f, "name", screen.name);
    w.rectField(f, screen.rect, false);
    w.wordsField(f, "style", screen.style);
    w.otherFields(f, screen.other);
    w.childrenField(f, screen.controls);
    const std::string body = w.done(f);
    if (!w.error.empty()) return error = w.error, false;
    const std::string all = text_.substr(0, root.from) + body + text_.substr(root.to);
    out.assign(all.begin(), all.end());
    return true;
}

std::string uiFileMark(const Bytes& file) {  // (FNV-1a)
    uint64_t h = 14695981039346656037ull;
    for (const uint8_t b : file) h = (h ^ b) * 1099511628211ull;
    return std::to_string(h);
}
static bool standInsNewer(const Node& root) {
    const Node* version = root.get("version");
    int v = 1;
    return version && whole(*version, v) && v > 1;
}
// {"version": 1, "screens": {"<file>": {"versions": {"<mark>": <number of its list>, ...}, "lists": [[{"id", "own", "type", "content", "rect",
// "children": [the game's control], "under": [[id, content], ...]}, ...], ...]}}}
// "type", "content" and "rect" are the mod's control's. The last version is the one that was written last.
void uiStandInsRead(const std::string& text, const std::string& place, const std::string& mark, const UiScreen& game, UiScreen& screen) {
    screen.standIns.clear();
    NodeReader r{text};
    Node root;
    if (!r.file(root) || standInsNewer(root)) return;
    const Node *all = root.get("screens"), *of = all ? all->get(lower(place)) : nullptr, *marks = of ? of->get("versions") : nullptr, *lists = of ? of->get("lists") : nullptr;
    if (!marks || !lists || marks->fields.empty()) return;
    const Node* number = marks->get(mark);
    int at = 0;
    if (!whole(number ? *number : marks->items[marks->fields.back().value], at) || at < 0 || size_t(at) >= lists->items.size()) return;
    const Node* list = &lists->items[size_t(at)];
    for (const Node& n : list->items) {
        const Node *id = n.get("id"), *own = n.get("own"), *under = n.get("under");
        UiControl was;
        std::vector<UiControl> back;
        int i = 0, v = 0, last = 0;
        if (!id || !whole(*id, i) || !readText(r, n, "type", true, was.type) || !readText(r, n, "content", true, was.content) || !readRect(r, n, false, was.rect) || !readControls(r, n, back, last)) continue;
        const UiControl *c = withId(screen, i), *g = withId(game, i);
        // (with the type and content of the game's control, only its place says that it is the mod's)
        if (!c || !g || c->type != was.type || c->content != was.content || (sameControl(*g, *c) && c->content == g->content && !(c->rect == was.rect))) continue;
        UiStandIn s;
        if (own && whole(*own, v)) s.own = v;
        if (!back.empty() && sameControl(*g, back[0])) s.game = std::move(back[0]), renumber(screen, *s.game, true);
        if (under)
            for (const Node& u : under->items)
                if (u.type == Node::Type::Array && u.items.size() == 2 && whole(u.items[0], v)) s.under.push_back({v, u.items[1].s});
        screen.standIns[i] = std::move(s);
    }
}
static std::string standInList(const UiScreen& screen) {
    std::string list;
    for (const auto& [id, s] : screen.standIns) {
        const UiControl* c = withId(screen, id);
        if (!c) continue;
        const std::string none;
        Writer w{none};
        list += (list.empty() ? "\n    " : ",\n    ") + std::string("{\"id\": ") + std::to_string(id) + (s.own ? ", \"own\": " + std::to_string(*s.own) : "") + ", \"type\": " + quote(c->type) + ", \"content\": " + quote(c->content) + ", \"rect\": [" +
                std::to_string(c->rect.x) + "," + std::to_string(c->rect.y) + "," + std::to_string(c->rect.w) + "," + std::to_string(c->rect.h) + "], \"children\": [" + (s.game ? w.fresh(*s.game, {"", "", false}) : "") + "], \"under\": [";
        for (size_t k = 0; k < s.under.size(); ++k) list += (k ? "," : "") + std::string("[") + std::to_string(s.under[k].first) + "," + quote(s.under[k].second) + "]";
        list += "]}";
    }
    return "[" + list + "]";
}
std::string uiStandInsWrite(const std::string& text, const std::string& place, const std::vector<UiVersion>& versions) {
    NodeReader r{text};
    Node root;
    const bool good = r.file(root);  // (a damaged text: a new one)
    if (good && standInsNewer(root)) return text;  // (nothing in it is lost)
    const Node* screens = good ? root.get("screens") : nullptr;
    const auto cut = [&](const Node& n) { return text.substr(n.from, n.to - n.from); };
    std::map<std::string, std::string> all;
    std::vector<std::pair<std::string, std::string>> kept;  // marks and their lists, the last one is of now
    if (screens)
        for (const NodeField& f : screens->fields) {
            const Node& of = screens->items[f.value];
            const Node *marks = of.get("versions"), *lists = of.get("lists");
            if (!marks || !lists) continue;
            if (f.name != lower(place)) all[f.name] = cut(of);
            else
                for (const NodeField& m : marks->fields)
                    if (int k = 0; whole(marks->items[m.value], k) && k >= 0 && size_t(k) < lists->items.size()) kept.push_back({m.name, cut(lists->items[size_t(k)])});
        }
    for (const UiVersion& v : versions) {
        std::erase_if(kept, [&](const auto& k) { return k.first == v.mark; });
        kept.push_back({v.mark, standInList(*v.screen)});
    }
    if (kept.size() > kUiVersions) kept.erase(kept.begin(), kept.end() - std::ptrdiff_t(kUiVersions));
    if (std::any_of(kept.begin(), kept.end(), [](const auto& k) { return k.second != "[]"; })) {
        std::vector<std::string> lists;  // (equal ones once)
        std::string marks, o;
        for (const auto& [mark, list] : kept) {
            const size_t at = size_t(std::find(lists.begin(), lists.end(), list) - lists.begin());
            if (at == lists.size()) lists.push_back(list);
            marks += (marks.empty() ? "" : ", ") + quote(mark) + ": " + std::to_string(at);
        }
        for (const std::string& l : lists) o += (o.empty() ? "" : ", ") + l;
        all[lower(place)] = "{\"versions\": {" + marks + "}, \"lists\": [" + o + "]}";
    }
    if (all.empty()) return {};
    std::string o = "{\"version\": 1, \"screens\": {";
    bool first = true;
    for (const auto& [name, v] : all) o += (std::exchange(first, false) ? "\n  " : ",\n  ") + quote(name) + ": " + v;
    return o + "\n}}\n";
}

// --- The texts -----------------------------------------------------------------------------------------------------------------

bool UiTexts::read(const Bytes& file, std::string& error) {
    std::string text(file.begin(), file.end());
    NodeReader r{text};
    Node root;
    if (!r.file(root)) return error = r.error, false;
    UiTexts t;
    if (root.type != Node::Type::Array) return r.fail("the file is not a list", root.from), error = r.error, false;
    for (const Node& it : root.items) {
        const Node *key = it.get("Key"), *value = it.get("Value");
        if (!key || !value || key->type != Node::Type::String || value->type != Node::Type::String) return r.fail("\"Key\" or \"Value\" is missing", it.from), error = r.error, false;
        if (!t.loaded_.count(key->s)) t.order_.push_back(key->s);
        t.loaded_[key->s] = StatTxt::jsonText(value->s), t.at_[key->s] = {value->from, value->to};
    }
    t.texts_ = t.loaded_, t.source_ = std::move(text);
    return *this = std::move(t), true;
}
const std::string* UiTexts::find(const std::string& key) const {
    const auto it = texts_.find(key);
    return it == texts_.end() ? nullptr : &it->second;
}
void UiTexts::set(const std::string& key, const std::string& text) {
    if (!texts_.count(key)) order_.push_back(key);
    texts_[key] = text;
}
void UiTexts::erase(const std::string& key) {
    if (texts_.erase(key)) std::erase(order_, key);
}

bool UiTexts::write(Bytes& out, std::string& error) const {
    // A value has its escapes twice: \\n, \\u0004.
    const auto literal = [](const std::string& v) {
        std::string o;
        char b[8];
        for (const char ch : v) {
            const unsigned char c = static_cast<unsigned char>(ch);
            if (c == '\n') o += "\\n";
            else if (c == '\\') o += "\\\\";
            else if (c < 0x20) std::snprintf(b, sizeof b, "\\u%04X", unsigned(c)), o += b;
            else o += ch;
        }
        return quote(o);
    };
    const std::string source = source_.empty() ? "[\n]\n" : source_;
    NodeReader r{source};
    Node root;
    if (!r.file(root)) return error = r.error, false;
    const std::string nl = source.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    std::map<size_t, std::pair<size_t, std::string>> changed;
    std::string more;
    // An entry that goes takes the comma before it with it (the first ones: the comma after them).
    bool comma = false;
    for (size_t i = 0; i < root.items.size(); ++i) {
        const Node *key = root.items[i].get("Key"), &it = root.items[i];
        if (!key || texts_.count(key->s)) comma = true;
        else if (comma) changed[root.items[i - 1].to] = {it.to, ""};
        else changed[it.from] = {i + 1 < root.items.size() ? root.items[i + 1].from : it.to, ""};
    }
    for (const std::string& key : order_) {
        const std::string& text = texts_.at(key);
        const auto was = loaded_.find(key);
        if (was != loaded_.end() && was->second == text) continue;
        if (!validUtf8(text) || !validUtf8(key)) return error = "A text is not UTF-8.", false;
        if (was != loaded_.end()) {
            const auto [from, to] = at_.at(key);
            changed[from] = {to, literal(text)};
            continue;
        }
        const std::string k = quote(key);
        more += (comma ? "," : "") + nl + "  {" + nl + "    \"id\": " + k + "," + nl + "    \"Key\": " + k + "," + nl + "    \"Value\": " + literal(text) + nl + "  }";
        comma = true;
    }
    const size_t end = root.items.empty() ? root.from + 1 : root.items.back().to;
    if (!more.empty()) changed[end] = {end, more};  // (an entry that goes ends at or before it)
    std::string o;
    size_t at = 0;
    for (const auto& [from, c] : changed) o.append(source, at, from - at), o += c.second, at = c.first;
    o.append(source, at);
    out.assign(o.begin(), o.end());
    return true;
}

bool uiAnimationPlaces(const Bytes& file, std::map<std::string, UiRect>& out, std::string& error) {
    std::string text(file.begin(), file.end());
    if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
    if (text.size() > kMaxFile) return error = "The file is too large.", false;
    NodeReader r{text};
    Node root;
    if (!r.file(root)) return error = r.error, false;
    const Node* list = root.get("flc");
    if (!list || list->type != Node::Type::Object) return error = "The list of animations is missing.", false;
    for (const NodeField& f : list->fields) {
        const Node& v = list->items[f.value];
        if (v.items.size() != 4 || std::any_of(v.items.begin(), v.items.end(), [](const Node& n) { return n.type != Node::Type::Number || !(n.n >= kMin && n.n <= kMax); })) continue;
        std::string name = f.name;
        for (char& c : name) c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
        out[name] = {int(v.items[0].n), int(v.items[1].n), int(v.items[2].n), int(v.items[3].n)};
    }
    return true;
}

// --- The screens' names --------------------------------------------------------------------------------------------------------

const std::vector<UiScreenName>& uiKeyScreens() {
    static const std::vector<UiScreenName> screens = {
        {"rez\\gluRdyT.ui.json", "Terran briefing room", "Campaign"},
        {"rez\\GluRdyZ.ui.json", "Zerg briefing room", "Campaign"},
        {"rez\\gluRdyP.ui.json", "Protoss briefing room", "Campaign"},
        {"rez\\gluGameMode.ui.json", "Original or expansion", "Campaign"},
        {"rez\\gluExpCmpgn.ui.json", "Brood War campaigns", "Campaign"},
        {"rez\\gluCmpgn.ui.json", "StarCraft campaigns", "Campaign"},
        {"rez\\gluMain.ui.json", "Main menu", "Menus"},
        {"rez\\gamemenu.ui.json", "Game menu", "Match"},
        {"rez\\objctdlg.ui.json", "Mission objectives", "Match"},
        {"rez\\CreditsScreen.ui.json", "Credits", "Menus"},
        {"rez\\statbtnt.ui.json", "Terran command buttons", "Match"},
        {"rez\\statbtnz.ui.json", "Zerg command buttons", "Match"},
        {"rez\\statbtnp.ui.json", "Protoss command buttons", "Match"},
        {"rez\\statdata.ui.json", "Unit panel", "Match"},
        {"rez\\statport.ui.json", "Unit portrait", "Match"},
        {"rez\\statres.ui.json", "Resources", "Match"},
        {"rez\\minimap.ui.json", "Minimap", "Match"},
        {"rez\\stat_f10.ui.json", "Menu button", "Match"},
        {"rez\\StatLB.ui.json", "Leaderboard", "Match"},
        {"rez\\ttextbox.ui.json", "Terran chat line", "Match"},
        {"rez\\ztextbox.ui.json", "Zerg chat line", "Match"},
        {"rez\\ptextbox.ui.json", "Protoss chat line", "Match"},
        {"rez\\titledlg.ui.json", "Title screen", "Menus"},
        {"rez\\GLUHIST.ui.json", "Mission list", "Campaign"},
        {"rez\\gluScore.ui.json", "Score screen", "Menus"},
        {"rez\\wmission.ui.json", "Victory", "Dialogs"},
        {"rez\\lmission.ui.json", "Defeat", "Dialogs"},
        {"rez\\abrtmenu.ui.json", "End mission menu", "Match"},
        {"rez\\options.ui.json", "Game options menu", "Match"},
        {"rez\\helpmenu.ui.json", "Help menu", "Match"},
        {"rez\\tips_dlg.ui.json", "Tips", "Dialogs"},
        {"rez\\restart.ui.json", "Restart mission", "Dialogs"},
        {"rez\\quit2mnu.ui.json", "Quit mission", "Dialogs"},
        {"rez\\quit.ui.json", "Exit program", "Dialogs"},
        {"rez\\savegame.ui.json", "Save game", "Dialogs"},
        {"rez\\loadgame.ui.json", "Load game", "Dialogs"},
        {"rez\\gluLoad.ui.json", "Saved games", "Menus"},
        {"rez\\gluCustm.ui.json", "Custom game", "Menus"},
        {"rez\\gluCreat.ui.json", "Create game", "Menus"},
        {"rez\\gluGameLobby.ui.json", "Game lobby", "Menus"},
        {"rez\\gluHotkeys.ui.json", "Hotkeys", "Menus"},
    };
    return screens;
}

}  // namespace stardraft
