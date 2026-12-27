// A mod's animation scripts: the menu beside an image's Iscript ID, the script's text in a pop-out and the Scripts tab (the model: core/data_scripts.inc).

static void sdlScriptDone(bool ok, const std::wstring& why, const std::wstring& done) {
    if (!ok) {
        const std::wstring text = tr(L"Could not change the IScript: ") + why;
        return shellLogLine(text), setMessage(text);
    }
    setMessage(done);  // (first: an error of the save takes its place)
    dataSaved();
    gSdlDataForm.invalidate();
}

void dataScriptEdit(int id) {
    if (!dataScriptsOn()) return;
    ValuePopSpec spec;
    spec.type = "Text", spec.title = tr(L"IScript") + (L" " + std::to_wstring(id)) + L"  \x00B7  " + dataScriptName(id);
    spec.code = true, spec.rows = 20, spec.problem = dataScriptCheck;
    if (const int n = dataScriptImages(id); n > 1) spec.help = tr(L"Images with this IScript: ") + std::to_wstring(n);
    spec.initial = dataExtras().scripts.text().script(id);
    std::erase(spec.initial, '\r');
    const std::string shown = spec.initial;
    std::string text;
    if (!shellEditValue(gSdlDataForm, {scale(24), scale(60), scale(680), scale(60)}, spec, text) || text == shown) return;
    std::wstring why;
    const bool ok = dataScriptSet(id, text, why);
    sdlScriptDone(ok, why, tr(L"Changed the IScript"));
}

void sdlScriptMenu(draw::Point at, int id) {
    std::vector<kit::MenuItem> items(1);
    items[0].label = tr(L"Copy to new IScript"), items[0].enabled = dataExtras().scripts.text().has(id);
    items[0].tip = tr(L"Give this image a separate IScript");
    items[0].run = [] {
        std::wstring why;
        const int to = dataScriptCopy(why);
        sdlScriptDone(to >= 0, why, tr(L"Added IScript ") + std::to_wstring(to));
    };
    if (dataScriptChanged(id)) {
        items.emplace_back();
        items[1].label = tr(L"Reset IScript"), items[1].tip = tr(L"Reset to the game IScript");
        items[1].run = [id] {
            std::wstring why;
            const bool ok = dataScriptReset(id, why);
            sdlScriptDone(ok, why, tr(L"Restored the game IScript"));
        };
    }
    sdlPopupMenu(gSdlDataForm, at, std::move(items), L"IScript");
}

// --- The IScript tab --------------------------------------------------------------------------------------------------
// The steps of one animation as rows (stardraft/iscript.h: Steps), with an image that plays the script, its waits on a
// timeline and its frames beside them (docs/spec/game-mods.md, SCR-76 to SCR-81).

void sdlFormAreaCursor(draw::Rect r, std::function<void()> click, const std::wstring& tip, draw::Cursor cursor);  // (sdl_data.inc)

namespace scriptsview {

using stardraft::iscript::Steps;
using stardraft::iscript::Value;
using datapics::drawGameImage;
using Step = Steps::Step;

// The commands as rows of the table: the name, and the column of each value: v Value, w after it, o under it, x X, y Y, g Go to; * the sounds of a list.
struct Words {
    const char* op;
    const wchar_t* text;
    const char* cells;
    int group;  // of kGroups
};
const wchar_t* const kGroups[] = {L"Picture", L"Time and order", L"Sound", L"Attack", L"Add images and sprites", L"Movement", L"Other"};
const Words kWords[] = {
    {"playfram", L"Show frame", "v", 0},
    {"playframtile", L"Show frame + tileset", "v", 0},
    {"wait", L"Wait", "v", 1},
    {"waitrand", L"Wait random time", "vw", 1},
    {"sethorpos", L"Set X offset", "x", 0},
    {"setvertpos", L"Set Y offset", "y", 0},
    {"setpos", L"Set offset", "xy", 0},
    {"setflipstate", L"Mirror image", "v", 0},
    {"tmprmgraphicstart", L"Hide image", "", 0},
    {"tmprmgraphicend", L"Show image", "", 0},
    {"followmaingraphic", L"Use main image frame", "", 0},
    {"engframe", L"Show engine frame", "v", 0},
    {"engset", L"Show engine frame set", "v", 0},
    {"warpoverlay", L"Show warp-in frame", "v", 0},
    {"goto", L"Go to", "g", 1},
    {"randcondjmp", L"If chance (of 255)", "vg", 1},
    {"call", L"Run and return", "g", 1},
    {"return", L"Return", "", 1},
    {"ignorerest", L"Wait for next order", "", 1},
    {"end", L"End and remove image", "", 1},
    {"nobrkcodestart", L"Block order changes", "", 1},
    {"nobrkcodeend", L"Allow order changes", "", 1},
    {"sigorder", L"Send order signal", "v", 1},
    {"orderdone", L"Clear order signal", "v", 1},
    {"trgtrangecondjmp", L"If target in range", "vg", 1},
    {"trgtarccondjmp", L"If target direction", "vwg", 1},
    {"curdirectcondjmp", L"If direction", "vwg", 1},
    {"liftoffcondjmp", L"If building in air", "g", 1},
    {"pwrupcondjmp", L"If carrying powerup", "g", 1},
    {"playsnd", L"Play sound", "v", 2},
    {"playsndrand", L"Play random sound", "*", 2},
    {"playsndbtwn", L"Play sound from range", "vw", 2},
    {"attack", L"Attack with target weapon", "", 3},
    {"attackwith", L"Attack with weapon type", "v", 3},
    {"attackmelee", L"Melee attack with sound", "*", 3},
    {"useweapon", L"Fire weapon", "v", 3},
    {"attkshiftproj", L"Attack from distance ahead", "v", 3},
    {"gotorepeatattk", L"Allow next attack", "", 3},
    {"castspell", L"Cast spell", "", 3},
    {"domissiledmg", L"Deal missile damage", "", 3},
    {"dogrddamage", L"Deal damage to ground", "", 3},
    {"imgol", L"Add image on top", "vxy", 4},
    {"imgul", L"Add image below", "vxy", 4},
    {"imgolorig", L"Add image on top, special offset", "v", 4},
    {"switchul", L"Add image below, special offset", "v", 4},
    {"imgoluselo", L"Add image on top, by overlay", "voy", 4},
    {"imguluselo", L"Add image below, by overlay", "voy", 4},
    {"imgulnextid", L"Add next image below", "xy", 4},
    {"sprol", L"Add sprite on top", "vxy", 4},
    {"sprul", L"Add sprite below", "vxy", 4},
    {"highsprol", L"Add sprite on top layer", "vxy", 4},
    {"lowsprul", L"Add sprite on lowest layer", "vxy", 4},
    {"grdsprol", L"Add sprite on open ground", "vxy", 4},
    {"spruluselo", L"Add sprite below, same direction", "vxy", 4},
    {"sproluselo", L"Add sprite on top, by overlay", "vo", 4},
    {"uflunstable", L"Create flingy", "v", 4},
    {"creategasoverlays", L"Add gas smoke", "v", 4},
    {"move", L"Move", "v", 5},
    {"setflspeed", L"Set speed", "v", 5},
    {"setfldirect", L"Set direction", "v", 5},
    {"turncwise", L"Turn right", "v", 5},
    {"turnccwise", L"Turn left", "v", 5},
    {"turnrand", L"Turn right or left", "v", 5},
    {"turn1cwise", L"Turn right without target", "", 5},
    {"setspawnframe", L"Set start direction", "v", 5},
};
const Words* wordsOf(const std::string& op) {
    for (const Words& w : kWords)
        if (op == w.op) return &w;
    return nullptr;
}
const char* datOf(Value v) {
    return v == Value::Image ? "images" : v == Value::Sprite ? "sprites" : v == Value::Sound ? "sfxdata" : v == Value::Weapon ? "weapons" : nullptr;
}
// The .dat that value `k` of a command names an entry of; nullptr: none.
const char* datOf(const std::string& op, int k, Value v) { return op == "uflunstable" && k == 0 ? "flingy" : datOf(v); }
// The names of a value that is one of a few (help: website/help/iscript-bin.html); none: it is a number.
std::vector<ListPickItem> choicesOf(const std::string& op, int k) {
    std::vector<ListPickItem> out;
    const auto add = [&](int value, const std::wstring& name) { out.push_back({name, L"", std::to_string(value)}); };
    if (op == "attackwith") add(1, tr(L"Ground weapon")), add(2, tr(L"Air weapon"));
    else if (op == "setfldirect" || op == "setspawnframe") {
        static const std::vector<std::string> none;
        const DatField* f = nullptr;
        for (const DatField& x : DatSchema::find("units")->fields)
            if (x.name == "Unit Direction") f = &x;
        const std::vector<std::string>& names = f ? f->valueNames : none;
        for (int i = 0; i < 32 && i < int(names.size()); ++i) add(i, widen(names[size_t(i)]));
    } else if (op == "creategasoverlays") {
        for (int i = 0; i < 5; ++i) add(i, datEntryName("images", 430 + i));
    } else if (k == 1 && (op == "imgoluselo" || op == "imguluselo" || op == "sproluselo")) {
        int i = 0;
        for (const wchar_t* name : {L"Attack overlay", L"Damage overlay", L"Special overlay", L"Landing dust overlay", L"Lift-Off overlay"}) add(i++, tr(name));
    }
    return out;
}
std::optional<int> numberOf(const std::string& s);
// What a number is in a unit that says more, for after it.
std::wstring noteOf(const std::string& op, const std::vector<std::string>& args, int v) {
    const auto turn = [](int n) {
        std::wstring s = std::to_wstring(n * 360 / 256);
        if (const int part = n * 36000 / 256 % 100) s += L"." + std::to_wstring(part / 10) + (part % 10 ? std::to_wstring(part % 10) : L"");
        return s + L"\x00B0";
    };
    if (op == "randcondjmp") return L"= " + std::to_wstring((v + 1) * 100 / 256) + L"%";
    if (op == "turncwise" || op == "turnccwise" || op == "turnrand") return L"= " + turn(v * 8);
    if (op == "setflspeed") return widen(stardraft::datConvertedText("flingy", "Speed", v));
    if (op == "move" || op == "attkshiftproj" || op == "trgtrangecondjmp") return tr(L"pixels");
    if ((op == "trgtarccondjmp" || op == "curdirectcondjmp") && args.size() > 1)
        if (const auto a = numberOf(args[0]), b = numberOf(args[1]); a && b) return L"= " + turn(*a) + L" \x00B1 " + turn(*b);
    return L"";
}
std::optional<int> numberOf(const std::string& s) {
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, s.find_first_of("xX") != std::string::npos ? 16 : 10);
    return s.empty() || !end || *end ? std::nullopt : std::optional<int>(int(v));
}

std::wstring valueText(const std::string& op, int k, Value v, const std::string& arg);

// What the tab shows. A step is known by its place in `flow`: a change can move the lines of the text.
struct State {
    Steps steps;
    std::vector<Step> flow;
    std::vector<size_t> places;             // where each step's command is in the file (0: none)
    std::map<std::string, int> startsAt;    // the labels that animations start at
    int id = -1, edits = -1, image = -1, anim = 0, flowAnim = -1;
    int step = -1;                          // the selected one
    int typing = -1, typingValue = 0;       // the step and its value in the entry box
    int drag = -1, dragTicks = 0, dragFrom = 0, dragX = 0;  // a wait that the timeline drags: its ticks now and before, and where the drag began
    std::vector<int> shared;                // the other animations that come to these steps
    struct Box {
        draw::Rect r;
        int step, value;
    };
    std::vector<Box> boxes;                 // the number boxes of the last paint
};
State g;

void refresh() {
    const int id = dataState().entry;
    if (g.id == id && g.edits == dataState().edits && g.flowAnim == g.anim) return;
    const bool other = g.id != id;
    if (other) g.step = -1, g.image = -1, g.anim = 0;
    if (g.flowAnim != g.anim) g.step = -1;
    if (other || g.edits != dataState().edits) g.steps.set(dataExtras().scripts.text().script(id), dataExtras().scripts.plugin());
    g.id = id, g.edits = dataState().edits;
    const std::vector<int>& images = dataScriptImagesOf(id);
    if (std::find(images.begin(), images.end(), g.image) == images.end()) g.image = images.empty() ? -1 : images[0];
    if (g.steps.start(g.anim).empty())
        for (int a = 0; a < int(std::size(kAnimNames)); ++a)
            if (!g.steps.start(a).empty()) {
                g.anim = a;
                if (gImagePlayer.image == g.image && g.image >= 0) imagePlayerStart(g.image, a);  // (the player's one is gone too)
                break;
            }
    g.flowAnim = g.anim, g.flow = g.steps.flow(g.anim), g.shared = g.steps.sharedWith(g.anim), g.places.clear(), g.startsAt.clear();
    for (const Step& s : g.flow) g.places.push_back(s.line >= 0 && s.kind == Step::Command ? dataExtras().scripts.placeOf(id, s.line) : 0);
    for (int a = int(std::size(kAnimNames)); a-- > 0;)
        if (const std::string l = g.steps.start(a); !l.empty()) g.startsAt[l] = a;
    if (g.step >= int(g.flow.size())) g.step = -1;
}
void play(int anim) {
    if (g.image >= 0) imagePlayerStart(g.image, anim), gImagePlayer.playing = true;
    g.anim = anim;
    gSdlDataForm.invalidate();
}
// The timeline of the animation: `n` ticks, then from `from` again (`ends`: it stops).
struct Timeline {
    int image = -1, anim = -1, edits = -1, n = 0, from = 0;
    bool ends = false;
    std::vector<TimelineTick> ticks;
};
Timeline& timeline() {
    static Timeline t;
    if (t.image == g.image && t.anim == g.anim && t.edits == dataState().edits) return t;
    t.image = g.image, t.anim = g.anim, t.edits = dataState().edits;
    t.ticks = animTimeline(g.image, g.anim, 300, t.ends);
    t.n = int(t.ticks.size()), t.from = 0;
    std::map<size_t, int> seen;
    for (int k = 0; k < t.n && !t.ends; ++k)  // (a loop: until it starts again)
        if (const size_t at = t.ticks[size_t(k)].at; at && !seen.emplace(at, k).second) {
            t.n = k, t.from = seen[at];
            break;
        }
    return t;
}
// A step is selected: the image stops at its tick (the tick of the wait after it).
void select(int step) {
    g.step = step;
    if (g.image < 0) return;
    const Timeline& t = timeline();
    for (int i = step; i < int(g.places.size()); ++i)
        for (int k = 0; g.places[size_t(i)] && k < t.n; ++k)
            if (t.ticks[size_t(k)].at == g.places[size_t(i)]) return imagePlayerSeek(k), void(gImagePlayer.playing = false);
}
int commandsBefore(const std::vector<Step>& flow, int step) {
    int n = 0;  // (of the flow before `step`)
    for (int i = 0; i < step && i < int(flow.size()); ++i) n += flow[size_t(i)].kind != Step::Label;
    return n;
}
// Step `n` of the table without its labels.
int commandAt(int n) {
    if (n < 0) return -1;
    for (int i = 0; i < int(g.flow.size()); ++i)
        if (g.flow[size_t(i)].kind != Step::Label && n-- == 0) return i;
    return -1;
}
// A change of the open script: one undo step. `step`: the one that is selected then (a label that nothing uses can go: the steps are counted without them).
void change(const std::function<void(Steps&)>& f, int step) {
    refresh();
    Steps s = g.steps;
    f(s);
    if (s.text() == g.steps.text()) return;
    const int count = step < 0 ? -1 : commandsBefore(g.flow, step) + std::max(0, step - int(g.flow.size()));
    std::wstring why;
    const bool ok = dataScriptSet(g.id, s.text(), why);
    sdlScriptDone(ok, why, tr(L"Changed the IScript"));
    if (ok) refresh(), g.step = commandAt(count);
}
// Step `i`, with a value `k`: a click can come after a change took it away.
bool there(int i, int k = -1) { return i >= 0 && i < int(g.flow.size()) && k < int(g.flow[size_t(i)].args.size()); }
bool last(const Step& s) { return s.kind == Step::GoesOn || (s.kind == Step::Command && stardraft::iscript::lastCommand(s.op)); }
// The line that a new step gets after step `i`, before it when the code does not go on after it. -1: no place that is known.
int lineAfter(int i, int& at) {
    if (i < 0 || i >= int(g.flow.size())) return -1;
    at = i;
    if (last(g.flow[size_t(i)])) {
        if (g.flow[size_t(i)].line >= 0) return g.flow[size_t(i)].line;
        at = --i;
        if (i < 0) return -1;
    } else {
        at = i + 1;
        if (i + 1 < int(g.flow.size()) && g.flow[size_t(i) + 1].line >= 0) return g.flow[size_t(i) + 1].line;
    }
    const Step& s = g.flow[size_t(i)];
    return at = i + 1, s.whole ? s.line + 1 : -1;
}
void insertAfter(int i, const std::vector<std::string>& commands) {
    int at = 0;
    const int line = lineAfter(i, at);
    if (line < 0) return setMessage(tr(L"Edit this step as text"));
    change([&](Steps& s) {
        for (size_t k = commands.size(); k-- > 0;) s.insert(line, commands[k]);
    }, at);
}
// The step before the end of the code that the animation starts with.
int endStep() {
    for (int i = 0; i < int(g.flow.size()); ++i)
        if (last(g.flow[size_t(i)])) return i;
    return int(g.flow.size()) - 1;
}
std::wstring labelText(const std::string& label) {
    const auto a = g.startsAt.find(label);
    return a != g.startsAt.end() ? std::wstring(tr(kAnimNames[a->second])) : widen(label);
}
std::wstring valueText(Value v, const std::string& arg) { return valueText("", 0, v, arg); }
std::wstring valueText(const std::string& op, int k, Value v, const std::string& arg) {
    if (v == Value::Label) return labelText(arg);
    const auto n = numberOf(arg);
    if (!n) return widen(arg);
    for (const ListPickItem& it : choicesOf(op, k))
        if (it.value == std::to_string(*n)) return it.label;
    if (op == "attackwith") return tr(L"Air weapon");  // (all but 1)
    if (const char* dat = datOf(op, k, v)) {
        const std::wstring name = *n >= 0 && *n < datEntries(dat) ? datEntryName(dat, *n) : L"";
        return name.empty() ? L"#" + std::to_wstring(*n) : name;
    }
    return std::to_wstring(*n);
}
// A step in one line, for the lists: its name with its values.
std::wstring lineText(const Step& s) {
    if (s.kind == Step::Label) return labelText(s.op);
    const Words* w = wordsOf(s.op);
    std::wstring out = s.kind == Step::Raw ? widen(s.raw) : w ? std::wstring(tr(w->text)) : widen(s.op);
    if (s.kind != Step::Command) return out;
    std::vector<Value> kinds;
    stardraft::iscript::valuesOf(s.op, int(s.args.size()) - 1, kinds);
    const bool list = w && w->cells[0] == '*';
    for (size_t k = list ? 1 : 0; k < s.args.size(); ++k)
        out += (k > (list ? 1u : 0u) ? L", " : L"  ") + valueText(list ? "" : s.op, int(k), list ? Value::Sound : k < kinds.size() ? kinds[k] : Value::Number, s.args[k]);
    return out;
}

// --- The values ---

void typeValue(int step, int k) {
    sdlDataCommitEdit();
    refresh();
    if (step >= int(g.flow.size()) || k >= int(g.flow[size_t(step)].args.size())) return;
    g.step = g.typing = step, g.typingValue = k;
    gSdlDataEntry.setText(widen(g.flow[size_t(step)].args[size_t(k)]));
    gSdlDataEntry.setVisible(true);
    for (const State::Box& b : g.boxes)
        if (b.step == step && b.value == k) gSdlDataEntry.setFrame({b.r.left + scale(2), b.r.top + scale(3), b.r.right - scale(2), b.r.bottom - scale(3)});
    gSdlDataEntry.focus(), gSdlDataEntry.select();
    gSdlDataForm.invalidate();
}
void setValue(int step, int k, const std::string& value) {
    refresh();
    if (step >= int(g.flow.size()) || k >= int(g.flow[size_t(step)].args.size()) || g.flow[size_t(step)].args[size_t(k)] == value) return;
    change([&](Steps& s) { s.setValue(g.flow[size_t(step)].line, k, value); }, step);
}
// A number `by` higher, in its range.
void stepValue(int step, int k, int by) {
    refresh();
    int least = 0, most = 0;
    if (!there(step, k) || !stardraft::iscript::valueRange(g.flow[size_t(step)].op, k, least, most)) return;
    const auto n = numberOf(g.flow[size_t(step)].args[size_t(k)]);
    if (n) setValue(step, k, std::to_string(std::clamp(int(least < 0 && *n > most ? *n - 256 : *n) + by, least, most)));
}
// The list of a value that is an entry of a .dat, or one of a few.
bool chooseValue(const std::string& op, int k, Value v, const std::string& now, std::string& picked, draw::Rect box) {
    const char* dat = datOf(op, k, v);
    const std::wstring title = dat ? tr(v == Value::Image ? L"Image" : v == Value::Sprite ? L"Sprite" : v == Value::Weapon ? L"Weapon" : v == Value::Sound ? L"Sound" : L"Flingy") : tr(L"Value");
    const auto n = numberOf(now);
    return sdlChoose(title, dat ? entryItems(dat) : choicesOf(op, k), n ? std::to_string(*n) : now, picked, box);
}
void pickEntry(int step, int k, Value v, draw::Rect box) {
    refresh();
    if (!there(step, k)) return;
    std::string picked;
    if (chooseValue(g.flow[size_t(step)].op, k, v, g.flow[size_t(step)].args[size_t(k)], picked, box)) setValue(step, k, picked);
}
// The step that a label is before: in this animation, else in the one that has it.
void goToLabel(const std::string& label) {
    refresh();
    const auto find = [&](const std::vector<Step>& flow) {
        for (int i = 0; i < int(flow.size()); ++i)
            if (flow[size_t(i)].kind == Step::Label && flow[size_t(i)].op == label) return i;
        return -1;
    };
    int at = find(g.flow);
    for (int a = 0; at < 0 && a < int(std::size(kAnimNames)); ++a)
        if (find(g.steps.flow(a)) >= 0) play(a), refresh(), at = find(g.flow);
    if (at >= 0) select(at), gSdlDataForm.invalidate();
}
// Where a step goes to: an animation of the script, or a step of this one (which gets a label).
void pickTarget(int step, int k, draw::Rect box) {
    refresh();
    if (!there(step, k)) return;
    std::vector<ListPickItem> items;
    for (int a = 0; a < int(std::size(kAnimNames)); ++a)
        if (const std::string l = g.steps.start(a); !l.empty()) items.push_back({tr(kAnimNames[a]), tr(L"Animations"), "=" + l});
    for (const std::string& l : g.steps.labels())
        if (!g.startsAt.count(l)) items.push_back({widen(l), tr(L"Labels"), "=" + l});
    for (int i = 0; i < int(g.flow.size()); ++i)
        if (const Step& s = g.flow[size_t(i)]; s.line >= 0 && s.kind != Step::Label && !(i && g.flow[size_t(i) - 1].kind == Step::Label))
            items.push_back({lineText(s), tr(L"Steps"), std::to_string(i)});
    std::string picked;
    if (!sdlChoose(tr(L"Go to"), items, "=" + g.flow[size_t(step)].args[size_t(k)], picked, box)) return;
    if (picked[0] == '=') return setValue(step, k, picked.substr(1));
    const int to = std::stoi(picked), target = g.flow[size_t(to)].line, line = g.flow[size_t(step)].line;
    change([&](Steps& s) {
        const std::string label = s.labelAt(target);
        s.setValue(target <= line ? line + 1 : line, k, label);  // (the label is a line of its own)
    }, step);
}
// A label of the user's own: before step `i`, and its rename and removal in its row.
void labelChange(const std::function<bool(Steps&, std::string&)>& f, int step) {
    std::string err;
    Steps s = g.steps;
    if (!f(s, err)) return setMessage(trMessage(err));
    change([&](Steps& t) { t = s; }, step);
}
// A line of text in a pop-out under `box`; what is wrong with it shows while it is typed. False: nothing new.
bool askLine(const std::wstring& title, std::string& text, draw::Rect box, std::function<std::string(const std::string&)> problem) {
    ValuePopSpec spec;
    spec.type = "Text", spec.title = title, spec.initial = text;
    spec.problem = [&](const std::string& t) { return t.empty() || t == text ? std::wstring() : widen(problem(t)); };
    std::string typed;
    if (!shellEditValue(gSdlDataForm, box, spec, typed) || typed.empty() || typed == text) return false;
    return text = typed, true;
}
void addLabel(draw::Rect box) {
    refresh();
    int at = g.step >= 0 ? g.step : 0;
    while (at < int(g.flow.size()) && (g.flow[size_t(at)].line < 0 || (at == 0 && g.flow[0].kind == Step::Label))) ++at;  // (after the animation's own)
    if (!there(at)) return;
    std::string name;
    const auto add = [&](Steps& s, std::string& err) { return s.addLabel(g.flow[size_t(at)].line, name, err); };
    if (askLine(tr(L"New label"), name, box, [&](const std::string& t) {
            std::string err;
            Steps s = g.steps;
            s.addLabel(g.flow[size_t(at)].line, t, err);
            return err;
        }))
        labelChange(add, at);
}
void renameLabel(int i, draw::Rect box) {
    refresh();
    if (!there(i) || g.flow[size_t(i)].kind != Step::Label) return;
    const std::string was = g.flow[size_t(i)].op;
    std::string name = was;
    if (askLine(tr(L"Rename label"), name, box, [&](const std::string& t) {
            std::string err;
            Steps s = g.steps;
            s.renameLabel(was, t, err);
            return err;
        }))
        labelChange([&](Steps& s, std::string& err) { return s.renameLabel(was, name, err); }, i);
}
void removeLabel(int i) {
    refresh();
    if (!there(i) || g.flow[size_t(i)].kind != Step::Label) return;
    labelChange([&, was = g.flow[size_t(i)].op](Steps& s, std::string& err) { return s.removeLabel(was, err); }, i);
}
void addStep(draw::Rect box) {
    refresh();
    std::vector<ListPickItem> items;
    for (int group = 0; group < int(std::size(kGroups)); ++group)
        for (const Words& w : kWords)
            if (w.group == group && !stardraft::iscript::lastCommand(w.op)) items.push_back({tr(w.text), tr(kGroups[group]), w.op, {}, -1, widen(w.op)});
    std::string op;
    if (!sdlChoose(tr(L"Add step"), items, "", op, box)) return;
    std::vector<Value> kinds;
    stardraft::iscript::valuesOf(op, 1, kinds);
    std::string line = op, value = "0";
    const bool list = op == "playsndrand" || op == "attackmelee";
    if (const Value v = list ? Value::Sound : kinds.empty() ? Value::Number : kinds[0]; (list || !kinds.empty()) && (datOf(op, 0, v) || !choicesOf(op, 0).empty()))
        if (!chooseValue(op, 0, v, "0", value, box)) return;  // (what it is about: no step without it)
    if (list) line += " 1 " + value;
    else
        for (size_t k = 0; k < kinds.size(); ++k)
            line += kinds[k] == Value::Label ? " " + g.steps.start(g.anim) : kinds[k] == Value::Ticks ? " 2" : " " + (k == 0 || op == "playsndbtwn" ? value : std::string("0"));
    refresh();
    const int before = int(g.flow.size());
    insertAfter(g.step >= 0 ? g.step : endStep(), {line});
    if (const auto label = std::find(kinds.begin(), kinds.end(), Value::Label); label != kinds.end() && int(g.flow.size()) > before) pickTarget(g.step, int(label - kinds.begin()), box);
}
// What an animation does at its end.
void pickLast(int step, draw::Rect box) {
    refresh();
    if (!there(step) || !last(g.flow[size_t(step)])) return;
    std::vector<ListPickItem> items;
    for (const char* op : {"goto", "ignorerest", "end", "return"}) items.push_back({tr(wordsOf(op)->text), L"", op, {}, -1, widen(op)});
    std::string op;
    const Step now = g.flow[size_t(step)];
    if (!sdlChoose(tr(L"Last step"), items, now.op, op, box) || op == now.op) return;
    change([&](Steps& s) { s.setCommand(now.line, op == "goto" ? op + " " + g.steps.start(g.anim) : op); }, step);
}
void changeSounds(int step, int k, bool add) {
    refresh();
    if (!there(step)) return;
    const Step s = g.flow[size_t(step)];
    std::vector<std::string> sounds(s.args.begin() + std::min<size_t>(1, s.args.size()), s.args.end());
    if (add) sounds.push_back(sounds.empty() ? "0" : sounds.back());
    else if (k >= 1 && k <= int(sounds.size())) sounds.erase(sounds.begin() + (k - 1));
    std::string line = s.op + " " + std::to_string(sounds.size());
    for (const std::string& one : sounds) line += " " + one;
    change([&](Steps& t) { t.setCommand(s.line, line); }, step);
}
void editRaw(int step, draw::Rect box) {
    refresh();
    if (!there(step)) return;
    const Step s = g.flow[size_t(step)];
    if (!s.whole) return dataScriptEdit(g.id);
    std::string t = s.raw;
    if (s.kind == Step::Command) {
        t = s.op;
        for (const std::string& a : s.args) t += " " + a;
    }
    if (askLine(tr(L"Step"), t, box, [&](const std::string& typed) {
            Steps x = g.steps;
            x.setCommand(s.line, typed);
            return narrow(dataScriptCheck(x.text()));
        }))
        change([&](Steps& x) { x.setCommand(s.line, t); }, step);
}
void moveStep(int from, int to) {  // `to`: its place without it
    refresh();
    const int n = int(g.flow.size());
    if (from < 1 || from >= n || g.flow[size_t(from)].kind == Step::Label) return;
    int before = std::max(1, to < from ? to : to + 1);  // the step that it goes before
    while (before > 1 && before - 1 != from && last(g.flow[size_t(before) - 1])) --before;  // (nothing runs after a jump)
    if (before == from || before == from + 1) return;
    int at = 0;
    const int line = before < n && g.flow[size_t(before)].line >= 0 ? g.flow[size_t(before)].line : lineAfter(before - 1, at);
    if (line < 0) return setMessage(tr(L"Edit this step as text"));
    const int own = g.flow[size_t(from)].line;
    change([&](Steps& s) { s.move(own, line); }, before > from ? before - 1 : before);
}

// What can be done with a step: the row's icons, its menu and the keys.
enum class StepDo { Duplicate, Cut, Copy, Paste, Up, Down, Remove };
struct {
    std::string line;
    std::wstring of;  // the mod it is of (its images and sounds are numbers there)
} gStepClip;
bool stepCan(StepDo what, int i) {
    if (what == StepDo::Paste) return !gStepClip.line.empty() && gStepClip.of == sdlButtonSource();
    if (!there(i) || g.flow[size_t(i)].line < 0) return false;
    const Step& s = g.flow[size_t(i)];
    if (s.kind == Step::Label) return what == StepDo::Remove;
    if (last(s) || (s.kind == Step::Raw && !s.whole)) return false;
    return (what != StepDo::Up || i > 1) && (what != StepDo::Down || (i + 1 < int(g.flow.size()) && !last(g.flow[size_t(i) + 1])));
}
void stepDo(StepDo what, int i) {
    refresh();
    if (!stepCan(what, i)) return;
    if (what == StepDo::Paste) return insertAfter(i >= 0 ? i : endStep(), {gStepClip.line});
    const Step s = g.flow[size_t(i)];
    std::string t = s.kind == Step::Raw ? s.raw : s.op;
    if (s.kind != Step::Raw)
        for (const std::string& a : s.args) t += " " + a;
    if (s.kind == Step::Label) return removeLabel(i);
    switch (what) {
    case StepDo::Duplicate: return insertAfter(i, {t});
    case StepDo::Copy: return gStepClip = {t, sdlButtonSource()}, setMessage(tr(L"Copied the step"));
    case StepDo::Cut: gStepClip = {t, sdlButtonSource()}; [[fallthrough]];
    case StepDo::Remove: return change([&](Steps& x) { x.remove(s.line); }, std::max(0, i - 1));
    case StepDo::Up: return moveStep(i, i - 1);
    case StepDo::Down: return moveStep(i, i + 1);
    default: return;
    }
}
void stepMenu(draw::Point at, int i, draw::Rect row) {
    struct Item {
        const wchar_t *label, *keys;
        UiIcon icon;
        StepDo what;
    };
    static const Item all[] = {{L"Duplicate", L"Ctrl+D", UiIcon::Duplicate, StepDo::Duplicate}, {L"Cut", L"Ctrl+X", UiIcon::Cut, StepDo::Cut},
                               {L"Copy", L"Ctrl+C", UiIcon::Copy, StepDo::Copy},                {L"Paste", L"Ctrl+V", UiIcon::Paste, StepDo::Paste},
                               {L"Move up", L"Alt+Up", UiIcon::MoveUp, StepDo::Up},             {L"Move down", L"Alt+Down", UiIcon::MoveDown, StepDo::Down},
                               {L"Remove", L"Del", UiIcon::Delete, StepDo::Remove}};
    refresh();
    if (!there(i)) return;
    select(i);
    std::vector<kit::MenuItem> items;
    const auto add = [&](const wchar_t* label, UiIcon icon, bool on, std::function<void()> run) {
        items.emplace_back();
        items.back().label = tr(label), items.back().icon = int(icon), items.back().enabled = on, items.back().run = std::move(run);
    };
    const bool label = g.flow[size_t(i)].kind == Step::Label;
    if (label) add(L"Rename label", UiIcon::Edit, g.flow[size_t(i)].line >= 0, [i, row] { renameLabel(i, row); });
    for (const Item& it : all) {
        if (label && it.what != StepDo::Paste && it.what != StepDo::Remove) continue;
        add(it.label, it.icon, stepCan(it.what, i), [what = it.what, i] { stepDo(what, i); });
        items.back().shortcut = it.keys;
    }
    if (!label && g.flow[size_t(i)].kind != Step::GoesOn) add(L"Edit as text", UiIcon::Edit, g.flow[size_t(i)].line >= 0, [i, row] { editRaw(i, row); });
    gSdlDataForm.invalidate();
    sdlPopupMenu(gSdlDataForm, at, std::move(items), L"IScript");
}

// --- The table ---

// The thumbnail of frame `frame` in `r`.
int turnedFrame(const Grp& grp, int frame, bool& flip);
void drawThumb(draw::Canvas& c, draw::Rect r, int frame) {
    const Grp* grp = dataSprites().grp(g.image);
    if (!grp || !grp->width || frame < 0 || frame >= int(grp->frames.size())) return;
    bool flip = false;
    const int f = turnedFrame(*grp, frame, flip);
    c.pushClip(r);
    drawGameImage(c, g.image, f, flip, gImagePlayer.owner, (r.left + r.right) / 2, (r.top + r.bottom) / 2, std::min(2.0f, float(r.height()) / float(std::max(grp->width, grp->height)) * 1.4f));
    c.popClip();
}
// A cell with a value: flat text, a box under the mouse. A click types a number, or picks an entry or a target; the wheel
// steps it. Under the mouse are also the way to what it names, and a sound's Play.
void valueCell(draw::Canvas& c, draw::Rect r, int step, int k, Value v, const std::string& op, const std::string& arg, draw::Color color) {
    const bool hot = sdlFormHot(r), picks = v == Value::Label || datOf(op, k, v) || !choicesOf(op, k).empty();
    const std::wstring whole = valueText(op, k, v, arg);
    const char* dat = datOf(op, k, v);
    if (const auto n = numberOf(arg); hot && picks && (v == Value::Label || (dat && n && *n >= 0 && *n < datEntries(dat)))) {
        const int iw = scale(stardraft::kit::kIconBox), iy = (r.top + r.bottom - iw) / 2;
        const auto button = [&](UiIcon icon, std::function<void()> go, const std::wstring& tip) {
            sdlx::iconButton(c, {r.right - iw, iy, r.right, iy + iw}, icon, std::move(go), tip, kitpaint::Tone::Primary);
            r.right -= iw;
        };
        if (v == Value::Label) button(UiIcon::OpenExternal, [arg] { goToLabel(arg); }, tr(L"Go to this step"));
        else button(UiIcon::OpenExternal, [d = std::string(dat), n = *n] { sdlDataGoTo(d, n); }, tr(L"Open this entry"));
        if (v == Value::Sound) {
            bool playing = false;
            sdlSfxPlayed(*n, playing);
            button(playing ? UiIcon::Pause : UiIcon::Play, [n = *n] { sdlSfxToggle(n), gSdlDataForm.invalidate(); }, tr(playing ? L"Pause" : L"Play"));
        }
    }
    const std::wstring text = v == Value::Sound ? whole.substr(whole.find_last_of(L'\\') + 1) : whole;  // (a sound: its file without the folders)
    draw::Rect t{r.left + scale(6), r.top, r.right - scale(4), r.bottom};
    if (picks) {
        if (hot) {
            kitpaint::drawPickFace(c, r, L"", false, true);
            t.right -= scale(18);
        }
        if (const auto n = numberOf(arg); n && dat && datHasIcons(dat))
            if (const draw::Image icon = sdlDataImage(dataRefPicture(dat, uint32_t(*n)))) {
                const int s = scale(18), iy = (r.top + r.bottom - s) / 2;
                c.fitted(icon, {t.left, iy, t.left + s, iy + s});
                t.left += s + scale(6);
            }
        c.text(t, text, color, draw::kMiddle | draw::kEllipsis);
        const auto pick = [step, k, v](draw::Rect box) { v == Value::Label ? pickTarget(step, k, box) : pickEntry(step, k, v, box); };
        sdlFormArea(r, [pick, r] { pick(r); }, text != whole || c.measure(text) > t.width() ? whole : L"", true);
        if (v != Value::Label) sdlFormStep([pick, r](int by, int) { sdlStepPick(pick, r, by); });  // (a target: steps that nothing goes to any more are removed)
        return;
    }
    const bool typed = g.typing == step && g.typingValue == k;
    if (hot || typed) kitpaint::drawFieldBox(c, r, typed ? kitpaint::Field::Focus : kitpaint::Field::Hot);
    if (typed) gSdlDataEntry.setFrame({r.left + scale(2), r.top + scale(3), r.right - scale(2), r.bottom - scale(3)});
    else c.text(t, text, color, draw::kMiddle | draw::kEllipsis);
    g.boxes.push_back({r, step, k});
    sdlFormAreaCursor(r, [step, k] { typeValue(step, k); }, L"", draw::Cursor::IBeam);
    if (!numberOf(arg)) return;  // (aice: a calculation)
    sdlFormStep([step, k](int by, int mods) { stepValue(step, k, (mods & draw::kShift ? 10 : 1) * by); });
    if (typed || !hot) return;
    draw::Rect up, down;
    kitpaint::numberArrowHalves(r, up, down);
    kitpaint::drawNumberArrows(c, r, true, sdlFormHot(up), sdlFormHot(down));
    for (int way = 0; way < 2; ++way)
        sdlFormArea(way ? down : up, [step, k, way] {
            draw::Host* h = gSdlDataForm.host();
            stepValue(step, k, (h && (h->modifiers() & draw::kShift) ? 10 : 1) * (way ? -1 : 1));
        }, L"", false);
}

void paintSteps(draw::Canvas& c, const kitpaint::FormLayout& l, int& y) {
    enum { ColStep, ColValue, ColX, ColY, ColTo, ColDo };
    const std::vector<kitpaint::Column> cols{{std::wstring(L"   ") + tr(L"Step"), 206}, {tr(L"Value")}, {L"X", 44}, {L"Y", 44}, {tr(L"Go to"), 132}, {L"", 2 * stardraft::kit::kIconBox}};
    const auto& ran = gImagePlayer.run.executed();
    const bool playing = g.image >= 0 && gImagePlayer.image == g.image && gImagePlayer.anim == g.anim;
    g.boxes.clear();
    const int x0 = l.x0 - scale(6), iw = scale(stardraft::kit::kIconBox), n = int(g.flow.size()), rowH = l.rowH;
    kitpaint::drawTableHeader(c, {x0, y, l.colRight, y + rowH}, cols);
    y += rowH;
    std::vector<Value> kinds;
    for (int i = 0; i < n; ++i) {
        const Step& s = g.flow[size_t(i)];
        const bool label = s.kind == Step::Label, end = last(s), on = i == g.step;
        const Words* w = s.kind == Step::Command ? wordsOf(s.op) : nullptr;
        const bool list = w && w->cells[0] == '*';
        const bool raw = s.kind == Step::Raw || (s.kind == Step::Command && (!w || (!list && s.args.size() != std::string_view(w->cells).size())));  // (aice: a value can be a calculation)
        kinds.clear();
        if (w) stardraft::iscript::valuesOf(s.op, int(s.args.size()) - 1, kinds);
        const bool range = s.op == "playsndbtwn";  // (two sounds: a line for each)
        const bool under = w && !raw && std::strchr(w->cells, 'o');  // (an overlay, under the image)
        const int lines = list ? std::max(1, int(s.args.size()) - 1) : range || under ? 2 : 1;
        const draw::Rect r{x0, y, l.colRight, y + lines * rowH};
        const bool hot = sdlFormHot(r);
        if (label) c.fill({r.left, r.top, r.right, r.bottom}, kPanel);
        kitpaint::drawTableRow(c, r, on, hot);
        const size_t place = g.places[size_t(i)];
        if (playing && place && !ran.empty()) {  // (what runs now, and what ran in the same tick)
            if (place == ran.back()) c.fill(r, kAccent, 60), c.fill({r.left, r.top, r.left + scale(2), r.bottom}, kAccent);
            else if (std::find(ran.begin(), ran.end(), place) != ran.end()) c.fill(r, kAccent, 24);
        }
        c.fill({r.left, r.bottom - 1, r.right, r.bottom}, kRowLine);
        sdlFormArea(r, [i] {
            if (g.typing >= 0) return;
            select(i);
            gSdlDataForm.invalidate();
        }, s.kind == Step::Command ? widen(s.op) : L"", true);
        sdlFormMenu([i, r](draw::Point at) { stepMenu(at, i, r); });
        if (!end && !label) sdlReorderRow(c, "script", r, i, [](int from, int to) { moveStep(from, to); });
        else {  // (it stays, but the others go round it)
            auto& rows = gSdlReorder.rows["script"];
            if (i == 0) rows.clear();
            rows.push_back(r);
        }
        const auto cell = [&](int col, int line = 0) {
            draw::Rect q = kitpaint::tableCell({r.left, y + line * rowH, r.right, y + (line + 1) * rowH}, cols, size_t(col));
            return draw::Rect{q.left, q.top + scale(2), q.right - scale(2), q.bottom - scale(2)};
        };
        const int nameX = l.x0 + scale(label ? 12 : 24);
        const std::string cells = w && !raw ? w->cells : "";
        const int first = cells.empty() ? (s.kind == Step::GoesOn ? ColTo : ColDo) : cells[0] == 'v' || cells[0] == '*' ? ColValue : cells[0] == 'x' ? ColX : cells[0] == 'y' ? ColY : ColTo;
        const draw::Rect name{nameX, y, cell(first).left - scale(4), y + rowH};  // (a name goes over the empty cells beside it)
        const draw::Font of = c.setFont(raw ? c.font({draw::Face::Mono}) : c.font({draw::Face::Ui}));
        c.text(name, label ? labelText(s.op) : s.kind == Step::GoesOn ? std::wstring(tr(L"Continue")) : raw ? lineText(s) : std::wstring(tr(w->text)), label ? kDim : kText, draw::kMiddle | draw::kEllipsis);
        if (w && !raw) {  // the command's own name, where there is room for it
            const std::wstring op = widen(s.op);
            const int ox = name.left + c.measure(tr(w->text)) + scale(8);
            if (ox + c.measure(op) <= name.right) c.text({ox, name.top, name.right, name.bottom}, op, kDim, draw::kMiddle);
        }
        c.setFont(of);
        if (s.kind == Step::GoesOn) {
            draw::Rect q = cell(ColTo);
            c.text({q.left + scale(6), q.top, q.right, q.bottom}, labelText(s.op), kDim, draw::kMiddle | draw::kEllipsis);
            if (sdlFormHot(q)) sdlx::iconButton(c, {q.right - iw, y + (rowH - iw) / 2, q.right, y + (rowH - iw) / 2 + iw}, UiIcon::OpenExternal, [label = s.op] { goToLabel(label); }, tr(L"Go to this step"), kitpaint::Tone::Primary);
        }
        if (list) {
            for (int k = 1; k < int(s.args.size()); ++k) valueCell(c, cell(ColValue, k - 1), i, k, Value::Sound, "", s.args[size_t(k)], kText);
        } else {
            for (size_t k = 0; k < cells.size() && k < s.args.size() && k < kinds.size(); ++k) {
                const char to = cells[k];
                draw::Rect q = cell(to == 'x' ? ColX : to == 'y' ? ColY : to == 'g' ? ColTo : ColValue, range ? int(k) : to == 'o' ? 1 : 0);
                const bool flip = s.op == "setflipstate", wide = flip || kinds[k] == Value::Label || datOf(s.op, int(k), kinds[k]) || !choicesOf(s.op, int(k)).empty() || to == 'x' || to == 'y';
                const bool frame = kinds[k] == Value::Frames && (s.op == "playfram" || s.op == "playframtile");
                if (!wide) {  // a number, and what is after it
                    const int nw = scale(58);
                    if (to == 'w') {
                        c.text({q.left + nw, q.top, q.left + nw + scale(16), q.bottom}, s.op == "waitrand" ? tr(L"to") : L"\x00B1", kDim, draw::kMiddle | draw::kCenter);
                        q.left += nw + scale(16);
                    }
                    q.right = std::min(q.right, q.left + nw);
                    if (frame)
                        if (const auto f = numberOf(s.args[k])) drawThumb(c, {q.right + scale(4), y + 1, q.right + scale(4) + rowH, y + rowH - 1}, *f);
                    if (kinds[k] == Value::Ticks && (to == 'w' || cells == "v"))
                        c.text({q.left + scale(12) + c.measure(valueText(kinds[k], s.args[k])), q.top, cell(ColValue).right, q.bottom}, g.typing == i ? L"" : valueText(kinds[k], s.args[k]) == L"1" ? tr(L"tick") : tr(L"ticks"), kDim, draw::kMiddle);
                    if (const auto n = numberOf(s.args[k]); n && (k + 1 == cells.size() || cells[k + 1] == 'g'))
                        if (const std::wstring note = noteOf(s.op, s.args, *n); !note.empty())
                            c.text({q.right + scale(6), q.top, cell(ColValue).right, q.bottom}, note, kDim, draw::kMiddle | draw::kEllipsis);
                }
                if (const auto n = numberOf(s.args[k]); flip && n) {
                    const int bx = scale(14), by = (q.top + q.bottom - bx) / 2;
                    kitpaint::drawCheckMark(c, {q.left + scale(6), by, q.left + scale(6) + bx, by + bx}, *n & 1, sdlFormHot(q), true);
                    sdlFormArea({q.left, q.top, q.left + scale(26), q.bottom}, [i, k, on = *n & 1] { setValue(i, int(k), on ? "0" : "1"); }, L"", true);
                    continue;
                }
                valueCell(c, q, i, int(k), kinds[k], s.op, s.args[k], kText);
            }
        }
        if (hot && s.line >= 0) {  // what a row can do
            const draw::Rect q = cell(ColDo);
            const int ax = q.right - 2 * iw, ay = y + (rowH - iw) / 2;
            const draw::Rect one{ax, ay, ax + iw, ay + iw}, two{ax + iw, ay, ax + 2 * iw, ay + iw};
            if (label) {
                sdlx::iconButton(c, one, UiIcon::Edit, [i, r] { renameLabel(i, r); }, tr(L"Rename label"));
                sdlx::iconButton(c, two, UiIcon::Close, [i] { removeLabel(i); }, tr(L"Remove label"), kitpaint::Tone::Danger);
            } else if (end) sdlx::iconButton(c, two, UiIcon::Replace, [i, r] { pickLast(i, r); }, tr(L"Change the last step"));
            else if (raw) sdlx::iconButton(c, one, UiIcon::Edit, [i, r] { editRaw(i, r); }, tr(L"Edit step"));
            else if (list) sdlx::iconButton(c, one, UiIcon::Add, [i] { changeSounds(i, 0, true); }, tr(L"Add sound"));
            else if (!label) sdlx::iconButton(c, one, UiIcon::Duplicate, [i] { stepDo(StepDo::Duplicate, i); }, tr(L"Duplicate step"));
            if (!end && !label) sdlx::iconButton(c, two, UiIcon::Close, [i] { stepDo(StepDo::Remove, i); }, tr(L"Remove step"), kitpaint::Tone::Danger);
            for (int k = 2; list && k < int(s.args.size()); ++k)
                sdlx::iconButton(c, {two.left, two.top + (k - 1) * rowH, two.right, two.bottom + (k - 1) * rowH}, UiIcon::Remove, [i, k] { changeSounds(i, k, false); }, tr(L"Remove sound"));
        }
        y += lines * rowH;
    }
    sdlReorderDropLine(c, "script");
}

// --- The timeline and the frames ---

// Frame `frame` of a script in the player's direction; the frames after the last whole set of directions have none (a death's).
int turnedFrame(const Grp& grp, int frame, bool& flip) {
    UnitSprites& sp = dataSprites();
    const int set = sp.turns(g.image) ? std::max(1, sp.facingSet(g.image)) : 1;
    flip = false;
    return frame < int(grp.frames.size()) / set * set ? facingFrame(g.image, frame, gImagePlayer.dir, flip) : frame;
}
// The waits of the animation as blocks with their frames, as long as they last. The right edge of a block drags its wait.
int paintWaits(draw::Canvas& c, int x, int y, int w) {
    const Timeline& t = timeline();
    if (t.n <= 0) return 0;
    const int n = t.n, h = scale(84), x0 = x + scale(10), x1 = x + w - scale(10), top = y + scale(20), bottom = y + scale(64);
    kitpaint::drawBox(c, {x, y, x + w, y + h}, draw::rgb(14, 14, 16), kBorder);
    const double px = std::min(double(x1 - x0) / n, double(scale(24)));  // (a short one is not stretched)
    const auto X = [&](int k) { return x0 + int(px * k); };
    sdlFormDrag({x0, y, x1, y + h}, [x0, px, n](draw::Point p) { imagePlayerSeek(std::clamp(int((p.x - x0) / px), 0, n - 1)), gSdlDataForm.invalidate(); }, nullptr,
                tr(L"Animation timeline"), draw::Cursor::Hand);
    UnitSprites& sp = dataSprites();
    const Grp* grp = sp.grp(g.image);
    bool alt = false;
    for (int k = 0; k < n;) {
        int e = k + 1;
        while (e < n && !t.ticks[size_t(e)].at) ++e;
        const TimelineTick& at = t.ticks[size_t(k)];
        const auto place = std::find(g.places.begin(), g.places.end(), at.at);
        const int step = at.at && place != g.places.end() ? int(place - g.places.begin()) : -1;
        const draw::Rect r{X(k), top, X(e) - 1, bottom};
        alt = !alt;
        c.fill(r, step >= 0 && step == g.step ? kSel : alt ? draw::rgb(40, 54, 68) : draw::rgb(32, 43, 55));
        if (grp && grp->width && r.width() >= scale(20)) {
            bool flip = false;
            const int frame = turnedFrame(*grp, at.frame, flip);
            c.pushClip(r);
            drawGameImage(c, g.image, frame, flip, gImagePlayer.owner, (r.left + r.right) / 2, (top + bottom) / 2, std::min(2.0f, float(bottom - top) / float(std::max(grp->width, grp->height))));
            c.popClip();
        }
        if (const std::wstring num = std::to_wstring(e - k); c.measure(num) + scale(4) < r.width())
            c.text({r.left, bottom, r.right, y + h}, num, kitpaint::kPictureDim, draw::kMiddle | draw::kCenter);
        for (int m = k; m < e; ++m) {
            const draw::Rect mr{X(m), y + scale(2), X(m) + scale(16), top - scale(2)};
            if (t.ticks[size_t(m)].attack) kitpaint::drawGlyph(c, mr, UiIcon::Attack, draw::rgb(235, 90, 80));
            else if (t.ticks[size_t(m)].sound) kitpaint::drawGlyph(c, mr, UiIcon::DatSfx, draw::rgb(240, 200, 90));
        }
        if (step >= 0 && g.flow[size_t(step)].op == "wait" && !g.flow[size_t(step)].args.empty() && numberOf(g.flow[size_t(step)].args[0])) {
            const draw::Rect edge{std::max(X(e) - scale(5), X(k) + 1), top, X(e) + scale(1), bottom};
            const bool dragged = g.drag == step;
            if (dragged || sdlFormHot(edge)) c.fill({X(e) - scale(2), top, X(e), bottom}, kAccent);
            if (dragged) {
                const int to = X(std::clamp(e + g.dragTicks - g.dragFrom, k, n));
                c.fill({to - 1, top - scale(4), to + 1, bottom + scale(4)}, kAccentBright);
                c.text({to + scale(4), y, to + scale(60), top}, std::to_wstring(g.dragTicks), kAccentBright, draw::kMiddle);
            }
            sdlFormDrag(edge,
                        [step, px](draw::Point p) {
                            if (g.drag != step) {
                                if (!there(step, 0)) return;
                                g.dragX = p.x, g.dragFrom = numberOf(g.flow[size_t(step)].args[0]).value_or(1);
                            }
                            g.drag = g.step = step, g.dragTicks = std::clamp(g.dragFrom + int(std::lround((p.x - g.dragX) / px)), 1, 255), gImagePlayer.playing = false;
                            gSdlDataForm.invalidate();
                        },
                        nullptr, tr(L"Change the wait"), draw::Cursor::SizeWE,
                        [step] {
                            const int ticks = std::exchange(g.dragTicks, 0);
                            g.drag = -1;
                            gImagePlayer.playing = true;
                            if (ticks > 0 && ticks != g.dragFrom) setValue(step, 0, std::to_string(ticks));
                        });
        }
        k = e;
    }
    int now = gImagePlayer.ticks;
    if (now >= n) now = t.ends ? n - 1 : t.from + (now - n) % std::max(1, n - t.from);
    c.fill({X(now), y + scale(4), X(now) + scale(2), bottom + scale(4)}, draw::rgb(255, 255, 255));
    return h;
}

// The frames of the image, one of each direction: a click shows it in the selected step, or in a new one.
int paintFrames(draw::Canvas& c, int x, int y, int w) {
    UnitSprites& sp = dataSprites();
    const Grp* grp = sp.grp(g.image);
    if (!grp || !grp->width || grp->frames.empty()) return 0;
    const int set = sp.turns(g.image) ? std::max(1, sp.facingSet(g.image)) : 1;
    const int sets = int(grp->frames.size()) / set, n = sets + int(grp->frames.size()) % set;  // (then the frames of no direction, as a death's)
    const int cell = scale(56), across = std::max(1, w / (cell + scale(4)));
    const auto frameStep = [](int i) { return i >= 0 && i < int(g.flow.size()) && g.flow[size_t(i)].kind == Step::Command && g.flow[size_t(i)].args.size() == 1 && (g.flow[size_t(i)].op == "playfram" || g.flow[size_t(i)].op == "playframtile"); };
    const int chosen = frameStep(g.step) ? numberOf(g.flow[size_t(g.step)].args[0]).value_or(-1) : -1;
    const auto cellOf = [&](int frame) { return frame < 0 ? -1 : frame < sets * set ? frame / set : sets + frame - sets * set; };
    const int shown = cellOf(gImagePlayer.run.mainFrame());
    const float zoom = std::min(2.0f, float(cell - scale(4)) / float(std::max(grp->width, grp->height)));
    for (int k = 0; k < n; ++k) {
        const int cx = x + k % across * (cell + scale(4)), cy = y + k / across * (cell + scale(4));
        const draw::Rect r{cx, cy, cx + cell, cy + cell};
        const int frame = k < sets ? k * set : sets * set + k - sets;
        const bool on = cellOf(chosen) == k;
        c.fill(r, on ? kSel : sdlFormHot(r) ? draw::rgb(36, 39, 44) : draw::rgb(20, 21, 24));
        c.roundBox(r, draw::kNone, on ? kAccent : k == shown ? kAccentLine : draw::rgb(44, 47, 52), float(scale(3)));
        bool flip = false;
        const int f = turnedFrame(*grp, frame, flip);
        c.pushClip(r);
        if (f < int(grp->frames.size())) drawGameImage(c, g.image, f, flip, gImagePlayer.owner, cx + cell / 2, cy + cell / 2, zoom);
        const draw::Font of = c.setFont(c.font(kitpaint::smallFontDesc()));
        c.text({cx + scale(4), cy + cell - scale(16), cx + cell - scale(3), cy + cell - scale(1)}, std::to_wstring(frame), kitpaint::kPictureDim, draw::kMiddle);
        c.setFont(of);
        c.popClip();
        const bool replaces = frameStep(g.step);
        sdlFormArea(r, [frame, replaces] {
            sdlDataCommitEdit();
            if (replaces) return setValue(g.step, 0, std::to_string(frame));
            refresh();
            insertAfter(g.step >= 0 ? g.step : endStep(), {"playfram " + std::to_string(frame), "wait 2"});
        }, replaces ? tr(L"Use this frame in the selected step") : tr(L"Add a step with this frame"), true);
    }
    return (n + across - 1) / across * (cell + scale(4));
}

// --- The form ---

void pickAnimation(draw::Rect box) {
    refresh();
    std::vector<ListPickItem> items;
    for (const bool has : {true, false})
        for (int a = 0; a < int(std::size(kAnimNames)); ++a)
            if (!g.steps.start(a).empty() == has && (has || !gSdlChooseStep.on))  // (the wheel adds none)
                items.push_back({tr(kAnimNames[a]), has ? L"" : std::wstring(tr(L"Add to IScript")), std::to_string(a)});
    std::string picked;
    if (!sdlChoose(tr(L"Animation"), items, std::to_string(g.anim), picked, box)) return;
    const int a = std::stoi(picked);
    if (g.steps.start(a).empty()) {
        change([a](Steps& s) { s.addAnimation(a); }, -1);
        if (g.steps.start(a).empty()) return;
    }
    play(a);
}

}  // namespace scriptsview

// The keys while the form has the focus on the IScript tab: a step's commands.
bool sdlStepsKey(const draw::KeyEvent& e) {
    using scriptsview::StepDo;
    if (dataState().datTab != scriptsTab() || gSdlDataEntry.visible() || scriptsview::g.id != dataState().entry) return false;
    const bool ctrl = (e.mods & draw::kCtrl) != 0, alt = (e.mods & draw::kAlt) != 0, shift = (e.mods & draw::kShift) != 0;
    StepDo what;
    if (ctrl && !alt && !shift && int(e.key) == 'D') what = StepDo::Duplicate;
    else if (ctrl && !alt && !shift && int(e.key) == 'C') what = StepDo::Copy;
    else if (ctrl && !alt && !shift && int(e.key) == 'X') what = StepDo::Cut;
    else if (ctrl && !alt && !shift && int(e.key) == 'V') what = StepDo::Paste;
    else if (!ctrl && alt && e.key == draw::Key::Up) what = StepDo::Up;
    else if (!ctrl && alt && e.key == draw::Key::Down) what = StepDo::Down;
    else if (!ctrl && !alt && !shift && e.key == draw::Key::Delete) what = StepDo::Remove;
    else return false;
    scriptsview::stepDo(what, scriptsview::g.step);
    return true;
}
bool sdlScriptTyping() { return scriptsview::g.typing >= 0; }
void sdlScriptCancel() { scriptsview::g.typing = -1; }
// The typed value goes in; what is wrong with it is in the status.
bool sdlScriptCommit() {
    using namespace scriptsview;
    const int step = std::exchange(g.typing, -1);
    std::string text = narrow(gSdlDataEntry.text());
    sdlDataHide(gSdlDataEntry);
    const size_t from = text.find_first_not_of(" \t"), to = text.find_last_not_of(" \t");
    if (from == std::string::npos || dataState().datTab != scriptsTab() || dataState().entry != g.id) return true;
    text = text.substr(from, to - from + 1);
    int least = 0, most = 0;
    refresh();
    if (const auto n = numberOf(text); n && there(step, g.typingValue) && stardraft::iscript::valueRange(g.flow[size_t(step)].op, g.typingValue, least, most))
        if (*n < least || *n > (least < 0 ? 255 : most)) text = std::to_string(std::clamp(*n, least, most));
    setValue(step, g.typingValue, text);
    return true;
}
void sdlScriptTab(int by) {
    using namespace scriptsview;
    int at = -1;
    for (int i = 0; i < int(g.boxes.size()); ++i)
        if (g.boxes[size_t(i)].step == g.typing && g.boxes[size_t(i)].value == g.typingValue) at = i + by;
    const bool some = at >= 0 && at < int(g.boxes.size());
    const State::Box b = some ? g.boxes[size_t(at)] : State::Box{};
    const int n = some ? commandsBefore(g.flow, b.step) : 0;
    sdlDataCommitEdit();
    if (const int step = some ? commandAt(n) : -1; step >= 0) typeValue(step, b.value);
}
// What the tab shows, for a test.
std::string sdlScriptTextState();  // (sdl_script_text.inc)
std::string sdlScriptsState() {
    using namespace scriptsview;
    refresh();
    std::string s = "script " + std::to_string(g.id) + ": image " + std::to_string(g.image) + ", " + narrow(kAnimNames[g.anim]) + ", " + std::to_string(g.flow.size()) +
                    " steps, step " + std::to_string(g.step);
    for (const Step& one : g.flow) {
        s += " | " + one.op;
        for (const std::string& a : one.args) s += " " + a;
    }
    const DataModel& d = dataState();
    return s + "; " + std::to_string(d.history.undo.size()) + " undo steps, " + std::to_string(d.history.redo.size()) + " redo steps; " + sdlScriptTextState();
}

DataPicturesHost& sdlPicturesHost();  // (sdl_data.inc: the form's host)
void sdlScriptTextRefresh(int id, int line);  // (sdl_script_text.inc)
void sdlScriptStepNone() { scriptsview::g.step = -1; }
bool sdlScriptTextShown();
std::string sdlScriptTextState();
void sdlPaintScriptsForm(draw::Canvas& c, int& y) {
    using namespace scriptsview;
    const kitpaint::FormLayout l = sdlFormLayout();
    const int id = dataState().entry;
    if (!dataExtras().scripts.text().has(id)) return c.text({l.x0, y, l.colRight, y + l.rowH}, tr(L"Could not find the IScript"), kDim, draw::kMiddle);
    if (g.id == id && g.image >= 0 && gImagePlayer.image == g.image && g.anim != gImagePlayer.anim) g.anim = gImagePlayer.anim;  // (the player's list)
    refresh();
    if (g.image >= 0) {
        if (gImagePlayer.image != g.image) imagePlayerStart(g.image, g.anim);
        imagePlayerTick();
        gSdlDataMoving |= gImagePlayer.playing;
    }
    y = sdlx::title(c, l, y, dataScriptName(id), tr(L"IScript") + (L" " + std::to_wstring(id)), dataScriptChanged(id), [id] {
        std::wstring why;
        const bool ok = dataScriptReset(id, why);
        sdlScriptDone(ok, why, tr(L"Restored the game IScript"));
    }, std::nullopt);
    const int top = y, pw = std::min(l.picW, scale(l.twoCol ? 680 : 520));
    int py = y;
    const auto frames = [&](int at) {
        at = kitpaint::drawSectionHeader(c, l.picX, l.twoCol ? l.picX + pw : l.colRight, at, l.rowH, tr(L"Frames"));
        return at + paintFrames(c, l.picX, at, l.twoCol ? pw : l.picW) + scale(8);
    };
    if (g.image >= 0) {
        py += paintImagePlayer(c, sdlPicturesHost(), g.image, l.picX, py, pw) + scale(12);
        if (const int h = paintWaits(c, l.picX, py, pw)) py += h + scale(8);
        if (l.twoCol) py = frames(py);
        refresh();
    }
    y = l.twoCol ? top : py;
    const int bx = l.x0 + l.labelW, bw = scale(260);
    const auto row = [&](const wchar_t* name, const std::wstring& text, std::function<void(draw::Rect)> click, int number, draw::Image icon, std::function<void()> open) {
        sdlx::fieldLabel(c, l, y, tr(name), false);
        sdlx::pickBox(c, {bx, y + scale(2), bx + bw, y + l.rowH - scale(2)}, text, false, std::move(click), L"", number, icon, std::move(open));
        y += l.rowH;
    };
    if (g.image >= 0)
        row(L"Play with image", datEntryName("images", g.image), [id](draw::Rect box) {
            std::vector<ListPickItem> items;
            for (const int i : std::vector<int>(dataScriptImagesOf(id))) items.push_back({datEntryName("images", i) + L"   #" + std::to_wstring(i), L"", std::to_string(i), "images", i});
            std::string picked;
            if (!sdlChoose(tr(L"Play with image"), items, std::to_string(g.image), picked, box)) return;
            const int anim = g.anim;
            g.image = std::stoi(picked), play(anim);
        }, g.image, sdlDataImage(dataRefPicture("images", uint32_t(g.image))), [] { sdlDataGoTo("images", g.image); });
    row(L"Animation", tr(kAnimNames[g.anim]), [](draw::Rect box) { pickAnimation(box); }, -1, {}, nullptr);
    {
        const int iw = scale(stardraft::kit::kIconBox), iy = y - l.rowH + scale(2);
        if (g.anim > 1 && !g.steps.start(g.anim).empty())  // (each script needs Init and Death)
            sdlx::iconButton(c, {bx + bw + scale(4), iy, bx + bw + scale(4) + iw, iy + iw}, UiIcon::Close, [] {
                refresh();
                const int a = g.anim;
                change([a](Steps& s) { s.start(a, ""); }, -1);
                if (g.steps.start(a).empty()) play(0);
            }, tr(L"Remove animation from IScript"), kitpaint::Tone::Danger);
        const std::wstring text = tr(L"Edit as text");
        if (!sdlScriptTextShown()) sdlx::smallButton(c, std::max(bx + bw + scale(12) + iw, l.colRight - c.measure(text) - scale(20)), y - l.rowH, l.rowH, text, [id] { dataScriptEdit(id); });
    }
    y += scale(8);
    y = kitpaint::drawSectionHeader(c, l.x0, l.colRight, y, l.rowH, tr(L"Steps"));
    // Code that other animations come to as well: a change is in them too.
    if (!g.shared.empty()) {
        std::wstring names;
        for (const int a : g.shared) names += (names.empty() ? L"" : L", ") + std::wstring(tr(kAnimNames[a]));
        const std::wstring own = tr(L"Make separate copy"), text = tr(L"Shared with: ") + names;
        const int right = l.colRight - (g.steps.canCopy() ? c.measure(own) + scale(20) : 0);
        c.text({l.x0, y, right - scale(8), y + l.rowH}, text, kDim, draw::kMiddle | draw::kEllipsis);
        sdlFormArea({l.x0, y, right - scale(8), y + l.rowH}, nullptr, text, false);
        if (g.steps.canCopy()) sdlx::smallButton(c, right, y, l.rowH, own, [] {
            refresh();
            change([](Steps& s) { s.ownCopy(g.anim); }, -1);
        }, tr(L"Give this animation separate steps"));
        y += l.rowH;
    }
    paintSteps(c, l, y);
    sdlScriptTextRefresh(id, there(g.step) ? g.flow[size_t(g.step)].line + 1 : 0);
    const int addY = y + scale(4);
    sdlx::smallButton(c, l.x0, addY, l.rowH, tr(L"Add step"), [x0 = l.x0, addY, h = l.rowH] { addStep({x0, addY, x0 + scale(280), addY + h}); });
    sdlx::smallButton(c, l.x0 + c.measure(tr(L"Add step")) + scale(28), addY, l.rowH, tr(L"Add label"), [box = draw::Rect{l.x0 + c.measure(tr(L"Add step")) + scale(28), addY, l.x0 + c.measure(tr(L"Add step")) + scale(308), addY + l.rowH}] { addLabel(box); }, tr(L"Add a label before the selected step"));
    y = addY + l.rowH + scale(14);
    if (l.twoCol) y = std::max(y, py);
    else if (g.image >= 0) y = frames(y);
}
