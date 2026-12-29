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
    spec.code = true, spec.rows = 20, spec.problem = [id](const std::string& t) { return dataScriptCheck(t, id); };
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

// The commands: the name in the list, and the sentence of the block (commandBlock has its marks).
struct Words {
    const char* op;
    const wchar_t *text, *sentence;
    int group;  // of kGroups
};
const wchar_t* const kGroups[] = {L"Picture", L"Time and order", L"Conditions and values", L"Sound", L"Attack", L"Add images and sprites", L"Units", L"Movement", L"Messages"};
const Words kWords[] = {
    {"playfram", L"Show frame", L"Show frame {0}", 0},
    {"playframtile", L"Show frame + tileset", L"Show frame {0} + tileset", 0},
    {"wait", L"Wait", L"Wait {0} ticks", 1},
    {"waitrand", L"Wait random time", L"Wait {0} to {1} ticks", 1},
    {"sethorpos", L"Set X offset", L"Set X offset to {0}", 0},
    {"setvertpos", L"Set Y offset", L"Set Y offset to {0}", 0},
    {"setpos", L"Set offset", L"Set offset to {0} , {1}", 0},
    {"setflipstate", L"Mirror image", L"Turn mirroring {0}", 0},
    {"tmprmgraphicstart", L"Hide image", L"Hide image", 0},
    {"tmprmgraphicend", L"Show image", L"Show image", 0},
    {"followmaingraphic", L"Use main image frame", L"Use main image frame", 0},
    {"engframe", L"Show engine frame", L"Show engine frame {0}", 0},
    {"engset", L"Show engine frame set", L"Show engine frame set {0}", 0},
    {"warpoverlay", L"Show warp-in frame", L"Show warp-in frame {0}", 0},
    {"goto", L"Go to", L"Go to {0}", 1},
    {"randcondjmp", L"If chance (of 255)", L"With a chance of {0} of 255 {=} , go to {1}", 2},
    {"call", L"Run and return", L"Run {0} and return", 1},
    {"return", L"Return", L"Return", 1},
    {"ignorerest", L"Wait for next order", L"Wait for next order", 1},
    {"end", L"End and remove image", L"End and remove image", 1},
    {"nobrkcodestart", L"Block order changes", L"Block order changes", 1},
    {"nobrkcodeend", L"Allow order changes", L"Allow order changes", 1},
    {"sigorder", L"Send order signal", L"Send order signal {0}", 1},
    {"orderdone", L"Clear order signal", L"Clear order signal {0}", 1},
    {"trgtrangecondjmp", L"If target in range", L"If target is within {0} pixels , go to {1}", 2},
    {"trgtarccondjmp", L"If target direction", L"If target direction is {0} \x00B1 {1} {=} , go to {2}", 2},
    {"curdirectcondjmp", L"If direction", L"If direction is {0} \x00B1 {1} {=} , go to {2}", 2},
    {"liftoffcondjmp", L"If building in air", L"If building is in the air , go to {0}", 2},
    {"pwrupcondjmp", L"If carrying powerup", L"If unit carries a powerup , go to {0}", 2},
    {"playsnd", L"Play sound", L"Play sound {0}", 3},
    {"playsndrand", L"Play random sound", L"Play random sound {*}", 3},
    {"playsndbtwn", L"Play sound from range", L"Play random sound from {0} to {1}", 3},
    {"attack", L"Attack with target weapon", L"Attack with target weapon", 4},
    {"attackwith", L"Attack with weapon type", L"Attack with {0}", 4},
    {"attackmelee", L"Melee attack with sound", L"Melee attack with sound {*}", 4},
    {"useweapon", L"Fire weapon", L"Fire {0}", 4},
    {"attkshiftproj", L"Attack from distance ahead", L"Attack from {0} pixels ahead", 4},
    {"fireweapon", L"Fire any weapon", L"Fire (weapon)", 4},
    {"fireweapon_at", L"Fire any weapon at unit", L"Fire (weapon) at (unit)", 4},
    {"gotorepeatattk", L"Allow next attack", L"Allow next attack", 4},
    {"castspell", L"Cast spell", L"Cast spell", 4},
    {"domissiledmg", L"Deal missile damage", L"Deal missile damage", 4},
    {"dogrddamage", L"Deal damage to ground", L"Deal damage to ground", 4},
    {"imgol", L"Add image on top", L"Add image {0} on top at {1} , {2}", 5},
    {"imgul", L"Add image below", L"Add image {0} below at {1} , {2}", 5},
    {"imgolorig", L"Add image on top, special offset", L"Add image {0} on top at special offset", 5},
    {"switchul", L"Add image below, special offset", L"Add image {0} below at special offset", 5},
    {"imgoluselo", L"Add image on top, by overlay", L"Add image {0} on top at {1} , offset {2}", 5},
    {"imguluselo", L"Add image below, by overlay", L"Add image {0} below at {1} , offset {2}", 5},
    {"imgulnextid", L"Add next image below", L"Add next image below at {0} , {1}", 5},
    {"sprol", L"Add sprite on top", L"Add sprite {0} on top at {1} , {2}", 5},
    {"sprul", L"Add sprite below", L"Add sprite {0} below at {1} , {2}", 5},
    {"highsprol", L"Add sprite on top layer", L"Add sprite {0} on top layer at {1} , {2}", 5},
    {"lowsprul", L"Add sprite on lowest layer", L"Add sprite {0} on lowest layer at {1} , {2}", 5},
    {"grdsprol", L"Add sprite on open ground", L"Add sprite {0} on open ground at {1} , {2}", 5},
    {"spruluselo", L"Add sprite below, same direction", L"Add sprite {0} below in same direction at {1} , {2}", 5},
    {"sproluselo", L"Add sprite on top, by overlay", L"Add sprite {0} on top at {1}", 5},
    {"create_sprite", L"Create sprite", L"Create sprite (sprite) at (position), for (player)", 5},
    {"imgol_on", L"Add image on top of unit", L"Add image (image) on top of (unit) at (X), (Y)", 5},
    {"imgul_on", L"Add image below unit", L"Add image (image) below (unit) at (X), (Y)", 5},
    {"uflunstable", L"Create flingy", L"Create flingy {0}", 5},
    {"creategasoverlays", L"Add gas smoke", L"Add gas smoke {0}", 5},
    {"move", L"Move", L"Move {0} pixels", 7},
    {"setflspeed", L"Set speed", L"Set speed to {0} {=}", 7},
    {"setfldirect", L"Set direction", L"Set direction to {0}", 7},
    {"turncwise", L"Turn right", L"Turn right by {0} {=}", 7},
    {"turnccwise", L"Turn left", L"Turn left by {0} {=}", 7},
    {"turnrand", L"Turn right or left", L"Turn right or left by {0} {=}", 7},
    {"turn1cwise", L"Turn right without target", L"Turn right without target", 7},
    {"setspawnframe", L"Set start direction", L"Set start direction to {0}", 7},
    // The plugin aice's (sdl_script_plugin.inc has their blocks).
    {"if", L"If", L"If (condition), go to (label)", 2},
    {"if call", L"If, run and return", L"If (condition), run (label) and return", 2},
    {"set", L"Change value", L"Change (variable or value): (change) (number)", 2},
    {"set_flag", L"Set flags", L"Set flags (number) of (flags)", 2},
    {"clear_flag", L"Clear flags", L"Clear flags (number) of (flags)", 2},
    {"create_unit", L"Create unit", L"Create (unit) at (position), for (player)", 6},
    {"issue_order", L"Give order", L"Give order (order) at (position)", 6},
    {"transform", L"Change unit type", L"Change type of (unit) to (unit type)", 6},
    {"give_unit", L"Give unit to player", L"Give (unit) to (player)", 6},
    {"hide_unit", L"Hide unit", L"Hide (unit)", 6},
    {"show_unit", L"Show unit", L"Show (unit)", 6},
    {"print", L"Print message", L"Print (text)", 8},
    {"print_stat_txt", L"Print game string", L"Print game string (name)", 8},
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
        for (const wchar_t* name : {L"Attack overlay", L"Damage overlay", L"Special overlay", L"Landing dust overlay", L"Lift-off overlay"}) add(i++, tr(name));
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

// A part of a step's sentence: words, or a value that a click changes (views_block_rows.inc).
struct Part : blockrows::Part {
    bool mono = false, dim = false;
    std::string dat;     // the entry that it shows
    int id = -1;
    int frame = -1;      // the frame of the image
    std::string label;   // a click goes there, and `edit` is for the button Change target
    std::function<void()> remove;  // its line can go
    const wchar_t* removeTip = L"";
};
struct Block {
    std::vector<Part> parts;
    std::function<void(draw::Rect)> add;
    const wchar_t* addTip = L"";
    int width = 0, height = 0;  // as it was measured last
};

// What the tab shows. A step is known by its place in `flow`: a change can move the lines of the text.
struct State {
    Steps steps;
    std::vector<Step> flow;
    std::vector<size_t> places;             // where each step's command is in the file (0: none)
    std::map<std::string, int> startsAt;    // the labels that animations start at
    int id = -1, edits = -1, image = -1, anim = 0, flowAnim = -1;
    int step = -1;                          // the selected one
    int drag = -1, dragTicks = 0, dragFrom = 0, dragX = 0;  // a wait that the timeline drags: its ticks now and before, and where the drag began
    std::vector<int> shared;                // the other animations that come to these steps
    std::set<int> marks;                    // several of them (else the selected one), as in the triggers
    int anchor = -1, focus = -1;            // the step that Shift+click reaches from; the value that Tab is on
    int next = 0;                           // Tab in a value's pop-out: 1 or -1
    std::pair<int, int> goOn{-1, 0};        // the step and the value that opens at the next paint
    std::vector<std::optional<Block>> blocks;  // of `flow`, made when they show
    int rowsFor = 0;                        // the sizes that the blocks were measured with
    std::wstring words;                     // (a word in the program's language: another one makes new blocks)
    std::vector<draw::Rect> rects;          // the blocks of the last paint
    struct Chip {
        int step, index;
        draw::Rect r;
        std::function<void(draw::Rect)> edit;
    };
    std::vector<Chip> chips;                // those of the blocks that show
    std::set<std::string> folded;           // labels
    bool dragging = false, reveal = false;
    int drop = -1, dragOf = 0, dragEdits = 0;
    stardraft::iscript::Variables vars;     // aice's, of all scripts
};
State g;

void refresh() {
    const int id = dataState().entry;
    if (g.id == id && g.edits == dataState().edits && g.flowAnim == g.anim) return;
    const bool other = g.id != id;
    if (other) g.step = -1, g.image = -1, g.anim = 0, g.folded.clear();
    if (g.flowAnim != g.anim) g.step = g.anchor = -1;
    if (other || g.edits != dataState().edits) {
        g.steps.set(dataExtras().scripts.text().script(id), dataExtras().scripts.plugin());
        g.vars = dataExtras().scripts.plugin() ? dataExtras().scripts.text().variables() : stardraft::iscript::Variables();
    }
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
    g.blocks.clear(), g.marks.clear(), g.focus = -1;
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
// Step `n` of `made` without its labels, in the open script. (`made`: the steps of the change. A copy of shared code can have one more goto.)
int commandAt(const std::vector<Step>& made, int n) {
    size_t at = 0;
    for (const Step& s : made) {
        if (s.kind == Step::Label) continue;
        const auto skip = [&] { return g.flow[at].kind == Step::Label || (g.flow[at].op == "goto" && s.kind != Step::GoesOn && s.op != "goto"); };
        while (at < g.flow.size() && skip()) ++at;
        if (at >= g.flow.size()) return -1;
        if (n-- == 0) return int(at);
        ++at;
    }
    return -1;
}
// A change of the open script: one undo step. `step`: the one that is selected then (a label that nothing uses can go: the steps are counted without them).
void changeTo(const std::function<void(Steps&)>& f, int count, int several = 1) {  // (`count`: as commandAt has it)
    refresh();
    Steps s = g.steps;
    f(s);
    if (s.text() == g.steps.text()) return;
    std::wstring why;
    const bool ok = dataScriptSet(g.id, s.text(), why);
    sdlScriptDone(ok, why, tr(L"Changed the IScript"));
    if (!ok) return;
    refresh();
    const std::vector<Step> made = count < 0 ? std::vector<Step>{} : s.flow(g.anim);
    g.step = g.anchor = commandAt(made, count);
    for (int k = 0; several > 1 && k < several; ++k)
        if (const int i = commandAt(made, count + k); i >= 0) g.marks.insert(i);
}
void change(const std::function<void(Steps&)>& f, int step) {
    refresh();
    changeTo(f, step < 0 ? -1 : commandsBefore(g.flow, step) + std::max(0, step - int(g.flow.size())));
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
    return at = i + 1, s.line + s.lines;
}
void insertAfter(int i, const std::vector<std::string>& commands) {
    int at = 0;
    const int line = lineAfter(i, at);
    if (line < 0) return setMessage(tr(L"Edit this step as text"));
    changeTo([&](Steps& s) {
        for (size_t k = commands.size(); k-- > 0;) s.insert(line, commands[k]);
    }, commandsBefore(g.flow, at) + std::max(0, at - int(g.flow.size())), int(commands.size()));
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
    std::wstring out = s.kind == Step::Raw && !w ? widen(s.raw) : w ? std::wstring(tr(w->text)) : widen(s.op);
    if (s.kind == Step::Raw && w) out += L"  " + widen(s.raw.substr(std::min(s.raw.size(), s.op.size() + 1)));
    if (s.kind != Step::Command) return out;
    std::vector<Value> kinds;
    stardraft::iscript::valuesOf(s.op, int(s.args.size()) - 1, kinds);
    const bool list = s.op == "playsndrand" || s.op == "attackmelee";
    for (size_t k = list ? 1 : 0; k < s.args.size(); ++k)
        out += (k > (list ? 1u : 0u) ? L", " : L"  ") + valueText(list ? "" : s.op, int(k), list ? Value::Sound : k < kinds.size() ? kinds[k] : Value::Number, s.args[k]);
    return out;
}

// --- The values ---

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
    if (at >= 0) g.marks.clear(), g.focus = -1, g.anchor = at, g.folded.erase(label), g.reveal = true, select(at), gSdlDataForm.invalidate();
}
// Where a step goes to: an animation of the script, or a step of this one (which gets a label).
void pickLabel(int step, const std::string& now, draw::Rect box, const std::function<void(Steps&, int, const std::string&)>& set) {
    refresh();
    if (!there(step)) return;
    std::vector<ListPickItem> items;
    for (int a = 0; a < int(std::size(kAnimNames)); ++a)
        if (const std::string l = g.steps.start(a); !l.empty()) items.push_back({tr(kAnimNames[a]), tr(L"Animations"), "=" + l});
    for (const std::string& l : g.steps.labels())
        if (!g.startsAt.count(l)) items.push_back({widen(l), tr(L"Labels"), "=" + l});
    for (int i = 0; i < int(g.flow.size()); ++i)
        if (const Step& s = g.flow[size_t(i)]; s.line >= 0 && s.kind != Step::Label && !(i && g.flow[size_t(i) - 1].kind == Step::Label))
            items.push_back({lineText(s), tr(L"Steps"), std::to_string(i)});
    std::string picked;
    if (!sdlChoose(tr(L"Go to"), items, "=" + now, picked, box) || !there(step)) return;
    const int line = g.flow[size_t(step)].line;
    if (picked[0] == '=') return change([&](Steps& s) { set(s, line, picked.substr(1)); }, step);
    const int to = std::stoi(picked);
    if (!there(to)) return;
    const int target = g.flow[size_t(to)].line;
    change([&](Steps& s) {
        const std::string label = s.labelAt(target);
        set(s, target <= line ? line + 1 : line, label);  // (the label is a line of its own)
    }, step);
}
void pickTarget(int step, int k, draw::Rect box) {
    refresh();
    if (there(step, k)) pickLabel(step, g.flow[size_t(step)].args[size_t(k)], box, [k](Steps& s, int line, const std::string& label) { s.setValue(line, k, label); });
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
    spec.problem = [&](const std::string& t) { return t.empty() || t == text ? std::wstring() : trMessage(problem(t)); };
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
}  // namespace scriptsview
#include "sdl_script_plugin.inc"  // aice's commands as steps
namespace scriptsview {
// Why aice would not read a step that is a row of text.
std::wstring rawProblem(const Step& s) { return dataExtras().scripts.plugin() ? trMessage(stardraft::iscript::pluginLine(g.steps.lineText(s.line), g.vars).problem) : L""; }
bool pluginOp(const std::string& op) {  // (one of kWords that only aice has)
    std::vector<Value> kinds;
    return !stardraft::iscript::valuesOf(op, 1, kinds);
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
    std::string tab;
    if (s.kind == Step::Raw) {  // (as it is, with its spaces and its comment)
        const std::string& line = g.steps.lineText(s.line);
        tab = line.substr(0, line.find_first_not_of(" \t")), t = line.substr(tab.size());
    }
    const auto put = [&](Steps& x, const std::string& typed) { s.kind == Step::Raw ? x.setLines(s.line, 1, {tab + typed}) : x.setCommand(s.line, typed); };
    if (askLine(tr(L"Step"), t, box, [&](const std::string& typed) {
            Steps x = g.steps;
            put(x, typed);
            return narrow(dataScriptCheck(x.text(), g.id));
        }))
        change([&](Steps& x) { put(x, t); }, step);
}
void moveSteps(const std::set<int>& all, int before) {  // `before`: the step that they go before
    refresh();
    const int n = int(g.flow.size());
    std::vector<int> lines;
    std::set<int> rows;
    for (const int i : all)
        if (i > 0 && there(i) && g.flow[size_t(i)].line >= 0 && g.flow[size_t(i)].kind != Step::Label && !last(g.flow[size_t(i)])) rows.insert(i), lines.push_back(g.flow[size_t(i)].line);
    if (rows.empty()) return;
    before = std::clamp(before, 1, n);
    while (before > 1 && last(g.flow[size_t(before) - 1])) --before;  // (nothing runs after a jump)
    if (*rows.rbegin() - *rows.begin() + 1 == int(rows.size()) && before >= *rows.begin() && before <= *rows.rbegin() + 1) return;
    int at = 0;
    const int line = before < n && g.flow[size_t(before)].line >= 0 ? g.flow[size_t(before)].line : lineAfter(before - 1, at);
    if (line < 0) return setMessage(tr(L"Edit this step as text"));
    changeTo([&](Steps& s) { s.move(lines, line); }, commandsBefore(g.flow, before) - int(std::distance(rows.begin(), rows.lower_bound(before))), int(rows.size()));
}

// What can be done with a step: the row's icons, its menu and the keys.
enum class StepDo { Duplicate, Cut, Copy, Paste, Up, Down, Remove };
struct {
    std::vector<std::string> lines;
    std::wstring of;  // the mod they are of (its images and sounds are numbers there)
} gStepClip;
// The steps of `rows` that a command takes: a label can only be removed, and the last step stays.
std::vector<int> stepsOf(StepDo what, const std::set<int>& rows) {
    std::vector<int> out;
    for (const int i : rows)
        if (there(i) && g.flow[size_t(i)].line >= 0 && !last(g.flow[size_t(i)]) && (g.flow[size_t(i)].kind != Step::Label || (what == StepDo::Remove && rows.size() == 1))) out.push_back(i);
    return out;
}
bool stepCan(StepDo what, const std::set<int>& rows) {
    if (what == StepDo::Paste) return !gStepClip.lines.empty() && gStepClip.of == sdlButtonSource();
    const std::vector<int> all = stepsOf(what, rows);
    if (all.empty()) return false;
    return (what != StepDo::Up || all.front() > 1) && (what != StepDo::Down || (all.back() + 1 < int(g.flow.size()) && !last(g.flow[size_t(all.back()) + 1])));
}
void stepDo(StepDo what, const std::set<int>& rows) {
    refresh();
    if (!stepCan(what, rows)) return;
    if (what == StepDo::Paste) return insertAfter(rows.empty() ? endStep() : *rows.rbegin(), gStepClip.lines);
    const std::vector<int> all = stepsOf(what, rows);
    if (g.flow[size_t(all[0])].kind == Step::Label) return removeLabel(all[0]);
    std::vector<std::string> texts;
    std::vector<int> lines;
    for (const int i : all) {
        const Step& s = g.flow[size_t(i)];
        std::string t = s.kind == Step::Raw ? "" : s.op;
        for (int l = 0; s.kind == Step::Raw && l < s.lines; ++l) t += g.steps.lineText(s.line + l) + "\n";  // (as they are)
        if (s.kind != Step::Raw)
            for (const std::string& a : s.args) t += " " + a;
        texts.push_back(std::move(t)), lines.push_back(s.line);
    }
    switch (what) {
    case StepDo::Duplicate: return insertAfter(all.back(), texts);
    case StepDo::Copy: return gStepClip = {texts, sdlButtonSource()}, setMessage(tr(L"Copied the step"));
    case StepDo::Cut: gStepClip = {texts, sdlButtonSource()}; [[fallthrough]];
    case StepDo::Remove: return change([&](Steps& x) { x.remove(lines); }, std::max(0, all.front() - 1));
    case StepDo::Up: return moveSteps({all.begin(), all.end()}, all.front() - 1);
    case StepDo::Down: return moveSteps({all.begin(), all.end()}, all.back() + 2);
    default: return;
    }
}
void stepDo(StepDo what, int i) { stepDo(what, std::set<int>{i}); }
std::set<int> chosen();
void stepMenu(draw::Point at, int i, draw::Rect row) {
    struct Item {
        const wchar_t *label, *keys;
        UiIcon icon;
        StepDo what;
    };
    static const Item all[] = {{L"Cut", L"Ctrl+X", UiIcon::Cut, StepDo::Cut},                   {L"Copy", L"Ctrl+C", UiIcon::Copy, StepDo::Copy},
                               {L"Paste", L"Ctrl+V", UiIcon::Paste, StepDo::Paste},             {L"Duplicate", L"Ctrl+D", UiIcon::Duplicate, StepDo::Duplicate},
                               {L"Move up", L"Alt+Up", UiIcon::MoveUp, StepDo::Up},             {L"Move down", L"Alt+Down", UiIcon::MoveDown, StepDo::Down},
                               {L"Delete", L"Del", UiIcon::Delete, StepDo::Remove}};
    refresh();
    if (!there(i)) return;
    if (!chosen().count(i)) g.marks.clear(), g.anchor = i, select(i);
    std::vector<kit::MenuItem> items;
    const auto add = [&](const wchar_t* label, UiIcon icon, bool on, std::function<void()> run) {
        items.emplace_back();
        items.back().label = tr(label), items.back().icon = int(icon), items.back().enabled = on, items.back().run = std::move(run);
    };
    const bool label = g.flow[size_t(i)].kind == Step::Label;
    if (label) add(L"Rename label", UiIcon::Edit, g.flow[size_t(i)].line >= 0, [i, row] { renameLabel(i, row); });
    if (!label && chosen().size() < 2) add(L"Add label", UiIcon::Add, g.flow[size_t(i)].line >= 0, [row] { addLabel(row); });
    if (!label && g.flow[size_t(i)].kind != Step::GoesOn && chosen().size() < 2) add(L"Edit as text", UiIcon::Edit, g.flow[size_t(i)].line >= 0, [i, row] { editRaw(i, row); });
    if (!items.empty()) items.push_back(blockrows::menuLine());  // (then as each block's menu: blockrows::addMenu)
    for (const Item& it : all) {
        if (it.what == StepDo::Remove || (it.what == StepDo::Up && !label)) items.push_back(blockrows::menuLine());
        if (label && it.what != StepDo::Paste && it.what != StepDo::Remove) continue;
        add(it.label, it.icon, stepCan(it.what, chosen()), [what = it.what] { stepDo(what, chosen()); });
        items.back().shortcut = it.keys;
    }
    gSdlDataForm.invalidate();
    sdlPopupMenu(gSdlDataForm, at, std::move(items), L"IScript");
}

}  // namespace scriptsview
#include "sdl_script_blocks.inc"  // the steps as blocks
namespace scriptsview {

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
                            g.marks.clear(), g.drag = g.step = g.anchor = step, g.dragTicks = std::clamp(g.dragFrom + int(std::lround((p.x - g.dragX) / px)), 1, 255), gImagePlayer.playing = false;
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

// The keys while the form has the focus on the IScript tab: those of the triggers' blocks.
bool sdlStepsKey(const draw::KeyEvent& e) {
    using namespace scriptsview;
    using draw::Key;
    if (dataState().datTab != scriptsTab() || gSdlDataEntry.visible() || g.id != dataState().entry) return false;
    const bool ctrl = (e.mods & draw::kCtrl) != 0, alt = (e.mods & draw::kAlt) != 0, shift = (e.mods & draw::kShift) != 0, plain = !ctrl && !alt;
    const auto run = [](StepDo what) { return stepDo(what, chosen()), g.reveal = true, gSdlDataForm.invalidate(), true; };
    if (ctrl && !alt && !shift) {
        if (int(e.key) == 'D') return run(StepDo::Duplicate);
        if (int(e.key) == 'C') return run(StepDo::Copy);
        if (int(e.key) == 'X') return run(StepDo::Cut);
        if (int(e.key) == 'V') return run(StepDo::Paste);
        if (int(e.key) == 'A' && g.step >= 0) {  // (the steps of the label)
            int from = g.step, to = g.step;
            while (from > 0 && g.flow[size_t(from)].kind != Step::Label) --from;
            while (to + 1 < int(g.flow.size()) && g.flow[size_t(to) + 1].kind != Step::Label) ++to;
            g.marks.clear();
            for (int k = from; k <= to; ++k)
                if (movable(k)) g.marks.insert(k);
            if (!g.marks.empty()) g.step = g.anchor = *g.marks.begin();
            return gSdlDataForm.invalidate(), true;
        }
        return false;
    }
    if (!ctrl && alt && e.key == Key::Up) return run(StepDo::Up);
    if (!ctrl && alt && e.key == Key::Down) return run(StepDo::Down);
    if (plain && !shift && e.key == Key::Delete) return run(StepDo::Remove);
    if (plain && !shift && int(e.key) == 'Q') return addStep({}, g.step), true;
    if (!plain || g.step < 0 || g.step >= int(g.flow.size())) return false;
    if (e.key == Key::Up || e.key == Key::Down) {
        const int by = e.key == Key::Up ? -1 : 1;
        int to = g.step + by;
        while (there(to) && to < int(g.rects.size()) && g.rects[size_t(to)].empty()) to += by;  // (under a label that is folded)
        if (!there(to)) return true;
        if (shift && movable(g.step) && movable(to)) {
            if (g.anchor < 0) g.anchor = g.step;
            g.marks.clear();
            for (int k = std::min(g.anchor, to); k <= std::max(g.anchor, to); ++k)
                if (movable(k)) g.marks.insert(k);
        } else {
            g.marks.clear(), g.anchor = to;
        }
        return g.focus = -1, g.reveal = true, select(to), gSdlDataForm.invalidate(), true;
    }
    if (e.key == Key::Tab || e.key == Key::Enter) {
        int values = 0;
        for (const State::Chip& c : g.chips) values += c.step == g.step;
        const int next = e.key == Key::Enter ? std::max(0, g.focus) : g.focus + (shift ? -1 : 1);
        if (!values) return false;
        if (next < 0 || next >= values) return g.focus = -1, gSdlDataForm.invalidate(), true;
        return openChip(g.step, next), true;
    }
    if (e.key == Key::Escape && (g.focus >= 0 || !g.marks.empty())) return g.focus = -1, g.marks.clear(), gSdlDataForm.invalidate(), true;
    return false;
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
        if (one.kind == Step::Raw) s += one.raw.substr(std::min(one.raw.size(), one.op.size()));
    }
    const DataModel& d = dataState();
    return s + "; " + std::to_string(d.history.undo.size()) + " undo steps, " + std::to_string(d.history.redo.size()) + " redo steps; " + (g.marks.size() > 1 ? std::to_string(g.marks.size()) + " selected; " : "") + sdlScriptTextState();
}

DataPicturesHost& sdlPicturesHost();  // (sdl_data.inc: the form's host)
void sdlScriptTextRefresh(int id, int line);  // (sdl_script_text.inc)
void sdlScriptStepNone() { scriptsview::g.step = -1, scriptsview::g.marks.clear(); }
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
    // Beside the steps: the player stays in view while they scroll.
    static int playerH = 0, stepsH = 0;
    const int keep = playerH + scale(20) <= gSdlDataForm.height() ? scale(12) : gSdlDataForm.height() - playerH - scale(8);
    const int player = l.twoCol ? std::max(top, std::min(keep, top + std::max(0, stepsH - playerH))) : top;
    int py = player;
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
            for (const int i : std::vector<int>(dataScriptImagesOf(id))) items.push_back(ofKind({numberedLabel(i, datEntryName("images", i)), L"", std::to_string(i), "images", i}, "images"));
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
    y += scale(14);
    if (l.twoCol) playerH = py - player, stepsH = y - top, y = std::max(y, top + playerH);
    else if (g.image >= 0) y = frames(y);
}
