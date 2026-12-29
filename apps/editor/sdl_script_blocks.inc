// The steps of the IScript tab as blocks (docs/spec/game-mods.md, SCR-76, SCR-310): a step looks and works as an action of a trigger
// (core/views_block_rows.inc). A label is a card, and the steps under it are its rows. Included by sdl_data_scripts.inc.

std::string showStepPicker(const BlockPickSet& steps);  // (sdl_triggers.inc)

namespace scriptsview {

// --- The sentences of the game's commands ---

// The value of a game's command: a number in its pop-out, an entry or one of a few in a list.
void commandValue(Builder& b, const Step& s, int step, int k, Value v) {
    const std::string& op = s.op;
    const std::string arg = s.args[size_t(k)];
    const auto n = numberOf(arg);
    if (v == Value::Label) return b.target(arg, [step, k](draw::Rect box) { pickTarget(step, k, box); });
    if (op == "setflipstate" && n) {
        const auto turn = [step, k, on = *n & 1] { setValue(step, k, on ? "0" : "1"); };
        b.chip(tr(*n & 1 ? L"on" : L"off"), [turn](draw::Rect) { turn(); }).step = [turn](int) { turn(); };
        return;
    }
    const char* dat = datOf(op, k, v);
    if (dat || !choicesOf(op, k).empty()) {
        std::wstring name = valueText(op, k, v, arg);
        if (v == Value::Sound) name = name.substr(name.find_last_of(L'\\') + 1);  // (its file without the folders)
        Part& p = b.choice(name, [step, k, v](draw::Rect box) { pickEntry(step, k, v, box); });
        if (dat && n) p.dat = dat, p.id = *n, p.room = datHasIcons(dat) && *n < datEntries(dat);
        return;
    }
    Part& p = b.chip(widen(arg), [step, k, op](draw::Rect box) {
        refresh();
        if (!there(step, k)) return;
        int least = 0, most = 0;
        stardraft::iscript::valueRange(op, k, least, most);
        ValuePopSpec spec;
        spec.type = "Number", spec.constantOnly = true, spec.title = tr(L"Value"), spec.initial = g.flow[size_t(step)].args[size_t(k)];
        const bool plugin = op == "playfram" && dataExtras().scripts.plugin();  // (aice: also a calculation)
        if (plugin) spec.type = "Text", spec.inserts = formulaItems(false);
        spec.problem = [&](const std::string& t) -> std::wstring {
            const auto n = numberOf(t);
            if (t.empty() || (n && *n >= least && *n <= (least < 0 ? 255 : most))) return L"";
            if (plugin && !n) return widen(stardraft::iscript::pluginNumberProblem(t, g.vars));
            return tr(L"Type a number from ") + std::to_wstring(least) + tr(L" to ") + std::to_wstring(most);
        };
        std::string t;
        if (popValue(box, spec, t) && spec.problem(t).empty() && !t.empty()) setValue(step, k, t);
    });
    if (n) p.step = [step, k](int by) { stepValue(step, k, by); };
    if (v == Value::Frames && (op == "playfram" || op == "playframtile") && n) p.frame = *n, p.room = true;
}
// The words of a sentence with its values: {0} is the first one, {*} all sounds, {=} what a number is in a unit that says more.
void commandBlock(Block& out, const Words& w, const Step& s, int step) {
    Builder b{out, step};
    const bool list = std::wstring_view(w.sentence).find(L"{*}") != std::wstring_view::npos;
    std::vector<Value> kinds;
    stardraft::iscript::valuesOf(s.op, int(s.args.size()) - 1, kinds);
    std::wstring text = tr(w.sentence);
    if (s.op == "wait" && !s.args.empty() && s.args[0] == "1") text = tr(L"Wait {0} tick");
    for (size_t at = 0; at < text.size();) {
        const size_t open = std::min(text.find(L'{', at), text.size());
        const size_t from = std::min(text.find_first_not_of(L' ', at), open), to = open > from ? text.find_last_not_of(L' ', open - 1) + 1 : from;
        if (to > from) b.word(text.substr(from, to - from));
        if (open + 2 >= text.size()) break;
        const wchar_t what = text[open + 1];
        if (what == L'*') {
            for (int k = 1; k < int(s.args.size()); ++k) {
                commandValue(b, s, step, k, Value::Sound);
                if (k > 1) out.parts.back().line = true, out.parts.back().removeTip = L"Remove sound", out.parts.back().remove = [step, k] { changeSounds(step, k, false); };
            }
        } else if (what == L'=') {
            for (size_t k = s.args.size(); k-- > 0;)
                if (const auto n = numberOf(s.args[k]); n && (k >= kinds.size() || kinds[k] != Value::Label)) {
                    if (const std::wstring note = noteOf(s.op, s.args, *n); !note.empty()) b.part(L"(" + note + L")").dim = true;
                    break;
                }
        } else if (const size_t k = size_t(what - L'0'); k < s.args.size() && k < kinds.size()) commandValue(b, s, step, int(k), kinds[k]);
        at = open + 3;
    }
    if (list) out.addTip = L"Add sound", out.add = [step](draw::Rect) { changeSounds(step, 0, true); };
}

// The block of step `i`; it stays until the script changes.
const Block& blockOf(int i) {
    if (g.blocks.size() != g.flow.size()) g.blocks.assign(g.flow.size(), std::nullopt);
    auto& kept = g.blocks[size_t(i)];
    if (kept) return *kept;
    Block& out = kept.emplace();
    const Step& s = g.flow[size_t(i)];
    Builder b{out, i};
    if (s.kind == Step::GoesOn) return b.word(tr(L"Continue at")), b.target(s.op, [](draw::Rect) {}), out;
    if (s.kind == Step::Label) {
        if (s.line >= 0 && !g.startsAt.count(s.op)) b.chip(widen(s.op), [i](draw::Rect box) { renameLabel(i, box); });
        else b.word(labelText(s.op));
        return out.parts.back().bold = true, out;
    }
    if (pluginBlock(i, out)) return out;
    out = {};
    const Words* w = s.kind == Step::Command ? wordsOf(s.op) : nullptr;
    std::vector<Value> kinds;
    if (w) stardraft::iscript::valuesOf(s.op, int(s.args.size()) - 1, kinds);
    if (w && (kinds.size() == s.args.size() || std::wstring_view(w->sentence).find(L"{*}") != std::wstring_view::npos)) return commandBlock(out, *w, s, i), out;
    Part& p = b.part(s.kind == Step::Raw ? widen(s.raw) : lineText(s));
    p.mono = true;
    return out;
}

// --- What the rows do ---

std::set<int> chosen() { return g.step < 0 ? std::set<int>{} : g.marks.size() > 1 && g.marks.count(g.step) ? g.marks : std::set<int>{g.step}; }
bool movable(int i) { return there(i) && g.flow[size_t(i)].line >= 0 && g.flow[size_t(i)].kind != Step::Label && !last(g.flow[size_t(i)]); }
// A plain click, Ctrl+click and Shift+click, as in the triggers.
void pressStep(int i) {
    draw::Host* h = gSdlDataForm.host();
    const unsigned mods = h ? h->modifiers() : 0;
    g.focus = -1;
    if (movable(i) && g.step >= 0 && (mods & draw::kShift)) {
        if (g.anchor < 0) g.anchor = g.step;
        g.marks.clear();
        for (int k = std::min(i, g.anchor); k <= std::max(i, g.anchor); ++k)
            if (movable(k)) g.marks.insert(k);
        select(i);
    } else if (movable(i) && g.step >= 0 && (mods & draw::kCtrl)) {
        g.marks = chosen();
        if (!g.marks.erase(i)) g.marks.insert(i), select(i);
        else if (g.marks.empty()) g.marks = {i};
        else if (g.step == i) select(*g.marks.begin());
        g.anchor = i;
    } else {
        g.marks.clear(), g.anchor = i;
        select(i);
    }
    gSdlDataForm.invalidate();
}
// A click on value `k` of step `i`, or Tab to it.
void openChip(int i, int k) {
    if (!there(i)) return;
    const State::Chip* at = nullptr;
    for (const State::Chip& c : g.chips)
        if (c.step == i && c.index == k) at = &c;
    if (!at) return;
    const auto edit = at->edit;
    const draw::Rect r = at->r;
    if (g.step != i) g.marks.clear(), g.anchor = i, select(i);
    g.focus = k, g.next = 0;
    const int steps = int(g.flow.size());
    edit(r);
    if (const int by = std::exchange(g.next, 0); by && int(g.flow.size()) == steps && k + by >= 0) g.goOn = {i, k + by};  // (Tab: when it is painted again)
    gSdlDataForm.invalidate();
}
void showStep(int i) {
    if (i < 0 || i >= int(g.rects.size())) return;
    const draw::Rect r = g.rects[size_t(i)];
    int& scroll = dataState().formScroll;
    if (r.top < scale(8)) scroll = std::max(0, scroll + r.top - scale(40));
    else if (r.bottom > gSdlDataForm.height() - scale(8)) scroll += r.bottom - gSdlDataForm.height() + scale(40);
}

// --- Add step ---

std::vector<std::string> gRecentSteps;
std::string gLastStepCategory;
// The steps for the picker: the common ones first, then by what they do.
const BlockPickSet& stepPickSet() {
    static std::vector<stardraft::TriggerDef> defs;
    static BlockPickSet set{{}, {}, &gRecentSteps, &gLastStepCategory, L"Search steps", L"Add step"};
    if (!defs.empty()) return set;
    static const std::vector<std::string> common = {"playfram", "wait", "goto", "if", "set", "playsnd", "create_unit", "imgol", "issue_order", "attack"};
    static const char* const kinds[] = {"image", "sprite", "sound", "weapon", "number"};
    std::vector<const Words*> words;
    for (const std::string& op : common) words.push_back(wordsOf(op));
    for (int group = 0; group < int(std::size(kGroups)); ++group) {
        set.categories.push_back(narrow(kGroups[group]));
        for (const Words& w : kWords)
            if (w.group == group && !stardraft::iscript::lastCommand(w.op) && std::find(common.begin(), common.end(), w.op) == common.end()) words.push_back(&w);
    }
    for (const Words* w : words) {
        stardraft::TriggerDef d;
        d.id = std::string("step.") + w->op, d.title = narrow(w->text), d.category = narrow(kGroups[w->group]);
        std::vector<Value> values;
        const bool plugin = !stardraft::iscript::valuesOf(w->op, 1, values);
        std::string text = narrow(w->sentence);
        for (size_t at; (at = text.find(" ,")) != text.npos;) text.erase(at, 1);
        for (size_t at = 0; at < text.size();) {
            const size_t open = std::min(text.find('{', at), text.size());
            d.sentence += text.substr(at, open - at);
            if (open + 2 >= text.size()) break;
            const size_t k = size_t(text[open + 1] - '0');
            const Value v = text[open + 1] == '*' ? Value::Sound : k < values.size() ? values[k] : Value::Number;
            if (text[open + 1] != '=') d.sentence += std::string("(") + (v == Value::Label ? "label" : kinds[v == Value::Image ? 0 : v == Value::Sprite ? 1 : v == Value::Sound ? 2 : v == Value::Weapon ? 3 : 4]) + ")";
            at = open + 3;
        }
        d.docs = std::string(plugin ? "Command of aice: " : "Command: ") + (std::string_view(w->op) == "if call" ? "if" : w->op);
        defs.push_back(std::move(d));
    }
    for (const auto& d : defs) set.blocks.push_back(&d);
    return set;
}
// `after`: the step that it goes after.
void addStep(draw::Rect box, int after) {
    refresh();
    std::string op = showStepPicker(stepPickSet());
    if (op.empty()) return;
    std::erase(gRecentSteps, op), gRecentSteps.insert(gRecentSteps.begin(), op);
    if (gRecentSteps.size() > 10) gRecentSteps.resize(10);
    op = op.substr(5);
    if (pluginOp(op)) {
        std::string line;
        if (!pluginOn() || !newPlugin(op, line, box)) return;
        refresh();
        const int before = int(g.flow.size());
        insertAfter(there(after) ? after : endStep(), {"\t" + line + "\n"});  // (as it is: a message keeps its spaces)
        if (op.starts_with("if") && int(g.flow.size()) > before && there(g.step)) pickJump(g.step, box);
        return;
    }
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
    insertAfter(there(after) ? after : endStep(), {line});
    if (const auto label = std::find(kinds.begin(), kinds.end(), Value::Label); label != kinds.end() && int(g.flow.size()) > before) pickTarget(g.step, int(label - kinds.begin()), box);
}

// --- The paint ---

int turnedFrame(const Grp& grp, int frame, bool& flip);
// The thumbnail of frame `frame` in `r`.
void drawThumb(draw::Canvas& c, draw::Rect r, int frame) {
    const Grp* grp = dataSprites().grp(g.image);
    if (!grp || !grp->width || frame < 0 || frame >= int(grp->frames.size())) return;
    bool flip = false;
    const int f = turnedFrame(*grp, frame, flip);
    c.pushClip(r);
    drawGameImage(c, g.image, f, flip, gImagePlayer.owner, (r.left + r.right) / 2, (r.top + r.bottom) / 2, std::min(2.0f, float(r.height()) / float(std::max(grp->width, grp->height)) * 1.4f));
    c.popClip();
}
RECT toRect(draw::Rect r) { return {r.left, r.top, r.right, r.bottom}; }
COLORREF stripeOf(int group) {
    static const COLORREF colors[] = {RGB(96, 200, 210), RGB(170, 150, 240), RGB(220, 184, 104), RGB(200, 200, 120), RGB(232, 140, 110), kGood, kGood, RGB(96, 160, 230), RGB(214, 140, 200)};
    return group < 0 || group >= int(std::size(colors)) ? RGB(90, 90, 96) : colors[group];
}
int groupOf(const Step& s) {
    const Words* w = wordsOf(s.op);
    return w ? w->group : -1;
}

struct Act {
    UiIcon icon;
    kitpaint::Tone tone;
    std::wstring tip;
    std::function<void(draw::Rect)> run;
};
// What the buttons of a block do, while the mouse is on it or it is selected.
std::vector<Act> actsOf(int i, const Block& b) {
    const Step& s = g.flow[size_t(i)];
    const bool label = s.kind == Step::Label, end = last(s);
    std::vector<Act> out;
    const auto add = [&](UiIcon icon, const std::wstring& tip, std::function<void(draw::Rect)> run, kitpaint::Tone tone = kitpaint::Tone::Normal) { out.push_back({icon, tone, tip, std::move(run)}); };
    if (label) {
        if (s.line >= 0 && !g.startsAt.count(s.op)) add(UiIcon::Close, tr(L"Remove label"), [i](draw::Rect) { removeLabel(i); }, kitpaint::Tone::Danger);
        return out;
    }
    if (!b.parts.empty() && b.parts.front().remove && s.line >= 0) add(UiIcon::Remove, tr(b.parts.front().removeTip), [remove = b.parts.front().remove](draw::Rect) { remove(); });
    if (b.add && s.line >= 0) add(UiIcon::Add, tr(b.addTip), b.add);
    for (const Part& p : b.parts) {
        if (p.id >= 0 && p.dat == "sfxdata") {
            bool playing = false;
            sdlSfxPlayed(p.id, playing);
            add(playing ? UiIcon::Pause : UiIcon::Play, tr(playing ? L"Pause" : L"Play"), [n = p.id](draw::Rect) { sdlSfxToggle(n), gSdlDataForm.invalidate(); });
        }
        if (p.id >= 0 && p.id < datEntries(p.dat)) {
            add(UiIcon::OpenExternal, tr(L"Open data entry"), [d = p.dat, n = p.id](draw::Rect) { sdlDataGoTo(d, n); });
            break;
        }
    }
    for (const Part& p : b.parts)
        if (!p.label.empty() && s.line >= 0) add(UiIcon::Edit, tr(L"Change target"), p.edit);
    if (s.line < 0) return out;
    if (end) add(UiIcon::Replace, tr(L"Change the last step"), [i](draw::Rect r) { pickLast(i, r); });
    else {
        if (b.parts.size() == 1 && b.parts[0].mono) add(UiIcon::Edit, tr(L"Edit step"), [i](draw::Rect r) { editRaw(i, r); });
        add(UiIcon::Duplicate, tipKey(L"Duplicate", ID_EDIT_DUPLICATE), [i](draw::Rect) { stepDo(StepDo::Duplicate, i); });
        add(UiIcon::Delete, tipKey(L"Delete", ID_EDIT_DELETE), [i](draw::Rect) { stepDo(StepDo::Remove, i); }, kitpaint::Tone::Danger);
    }
    return out;
}
int buttonsW(const Block& b) { return scale((!b.parts.empty() && b.parts.front().remove ? 6 : 5) * stardraft::kit::kIconBox); }

// The sentence of a block. `at`: its own part of the form (the measure has none).
int paintSentence(draw::Canvas& c, const Block& b, int step, draw::Rect head, int x, int w, bool dim, bool paint) {
    int chips = 0;
    const bool move = g.dragging;
    const draw::Font mono = c.font({draw::Face::Mono});
    const auto over = [&](const Part& p, draw::Rect r) {  // the line's own button
        if (!paint || !p.remove || move || !sdlFormHot({head.left, r.top, head.right, r.bottom})) return;
        const int iw = scale(stardraft::kit::kIconBox), right = head.right - scale(6);
        sdlx::iconButton(c, {right - iw, (r.top + r.bottom - iw) / 2, right, (r.top + r.bottom - iw) / 2 + iw}, UiIcon::Remove, p.remove, tr(p.removeTip));
    };
    return blockrows::sentence(c, b.parts, x, head.top + blockrows::pad(), w, [&](const Part& p, draw::Rect r, const std::wstring& t) {
        if (!paint) return;
        const draw::Font of = p.mono ? c.setFont(mono) : draw::Font{};
        c.text(r, t, dim ? kFaint : p.dim ? kDim : kText, draw::kMiddle | draw::kEllipsis);
        if (p.mono) c.setFont(of);
        if (p.line) over(p, r);
    }, [&](const Part& p, draw::Rect r) {
        const int k = chips++;
        if (!paint) return;
        const int left = r.left + blockrows::chipPad() + (p.room ? blockrows::chipIconW() : 0);
        const draw::Rect t{left, r.top, r.right - blockrows::chipPad(), r.bottom};
        blockrows::drawChip(c, toRect(r), !move && sdlFormHot(r), dim, false, step == g.step && k == g.focus);
        if (p.frame >= 0) drawThumb(c, {r.left + blockrows::chipPad() - scale(1), r.top + scale(3), r.left + blockrows::chipPad() + scale(17), r.bottom - scale(3)}, p.frame);
        else if (p.room)
            if (const draw::Image icon = sdlDataImage(dataRefPicture(p.dat, uint32_t(p.id)))) blockrows::drawChipIcon(c, toRect(r), icon);
        c.text(t, p.text, dim ? kFaint : kTrigBlue, draw::kMiddle | draw::kEllipsis);
        const std::wstring tip = !p.label.empty() ? std::wstring(tr(L"Go to this step")) : c.measure(p.text) > t.width() ? p.text : L"";
        if (!p.label.empty()) sdlFormArea(r, [label = p.label] { goToLabel(label); }, tip, true);
        else {
            g.chips.push_back({step, k, r, p.edit});
            sdlFormArea(r, [step, k] { openChip(step, k); }, tip, true);
            if (p.step)
                sdlFormStep([step, go = p.step](int by, int mods) {
                    if (g.step != step) g.marks.clear(), g.anchor = g.step = step;
                    go((mods & draw::kShift ? 10 : 1) * by);
                });
        }
        if (p.line) over(p, r);
    });
}

// Where the dragged steps go for the mouse at `pt`.
void placeStep(draw::Point pt) {
    g.drop = -1;
    if (g.dragOf != int(g.flow.size()) || g.dragEdits != g.edits) return gSdlDataForm.invalidate();  // (other steps are there: no move)
    for (int k = 0; k < int(g.rects.size()); ++k)
        if (const draw::Rect& r = g.rects[size_t(k)]; !r.empty() && pt.y >= (g.flow[size_t(k)].kind == Step::Label ? r.top : (r.top + r.bottom) / 2)) g.drop = k + 1;
    g.drop = std::max(1, g.drop);
    while (g.drop > 1 && last(g.flow[size_t(g.drop) - 1])) --g.drop;  // (nothing runs after a jump)
    gSdlDataForm.invalidate();
}
void dragStep(int i, draw::Point pt) {
    if (!g.dragging) {
        g.dragging = true, g.dragOf = int(g.flow.size()), g.dragEdits = g.edits;
        if (!chosen().count(i)) g.marks.clear(), g.anchor = g.step = i;
    }
    static blockrows::EdgeScroll edge;
    placeStep(pt);
    edge.at(gSdlDataForm, pt.y, 0, gSdlDataForm.height(), [pt](int by) {
        if (!g.dragging) return false;
        placeStep(pt);
        int range = 0, page = 0, pos = 0;
        gSdlDataForm.windowScrollBar(range, page, pos);
        int& scroll = dataState().formScroll;
        const int was = std::exchange(scroll, std::clamp(scroll + by, 0, std::max(0, range + 1 - page)));
        return scroll != was;
    });
}

void paintSteps(draw::Canvas& c, const kitpaint::FormLayout& l, int& y) {
    const auto& ran = gImagePlayer.run.executed();
    const bool playing = g.image >= 0 && gImagePlayer.image == g.image && gImagePlayer.anim == g.anim;
    const int n = int(g.flow.size()), right = l.colRight, bottom = gSdlDataForm.height();
    if (const std::wstring now = tr(L"Go to this step"); g.words != now) g.words = now, g.blocks.clear();  // (another language)
    g.chips.clear(), g.rects.assign(size_t(n), {});
    const auto addRow = [&](draw::Rect r, const std::wstring& text, std::function<void(draw::Rect)> click) {
        if (r.bottom <= 0 || r.top >= bottom) return;
        kitpaint::drawAddRowFace(c, r, text, !g.dragging && sdlFormHot(r));
        sdlFormArea(r, [click, r] { click(r); }, L"", true);
    };
    const std::set<int> on = chosen();
    int card = -1, cardY = y;
    bool folded = false;
    const auto endCard = [&](int next) {  // the row under the steps of a label
        if (card >= 0 && !folded && next - card > 1) {
            const draw::Rect r{l.x0 + blockrows::listX(), y, right, y + blockrows::addH()};
            const bool in = g.step > card && g.step < next;
            addRow(r, tr(L"Add step"), [after = in ? g.step : next - 1](draw::Rect box) { addStep(box, after); });
            y += blockrows::addH() + blockrows::addGap();
            blockrows::drawListLine(c, l.x0, cardY, y - blockrows::listGap(), g.step == card);
        }
        if (card >= 0) y += blockrows::listGap() + scale(4);
    };
    for (int i = 0; i < n; ++i) {
        const Step& s = g.flow[size_t(i)];
        const bool label = s.kind == Step::Label;
        if (label) endCard(i), card = i, folded = g.folded.count(s.op) != 0;
        else if (folded) continue;
        const int x = label || card < 0 ? l.x0 : l.x0 + blockrows::listX(), textX = x + blockrows::textX() + (label ? scale(18) : 0);
        auto& kept = blockOf(i);
        Block& b = const_cast<Block&>(kept);
        const int w = std::max(scale(60), right - textX - buttonsW(b));
        if (b.width != w || g.rowsFor != blockrows::lineH() * 1000 + blockrows::pad()) b.width = w, b.height = paintSentence(c, b, i, {x, 0, right, 0}, textX, w, false, false) + 2 * blockrows::pad();
        const draw::Rect head{x, y, right, y + b.height};
        g.rects[size_t(i)] = head;
        y = head.bottom + blockrows::gap() + (label ? 0 : blockrows::listGap());
        if (label) cardY = head.bottom;
        if (g.dragging && g.drop == i && !label) blockrows::drawDropMark(c, x, right - x, head.top);
        if (head.bottom > 0 && head.top < bottom) {
            const bool sel = on.count(i) != 0, hot = !g.dragging && sdlFormHot(head), moving = g.dragging && sel;
            blockrows::drawFace(c, toRect(head), {sel, hot, moving, moving || s.kind == Step::GoesOn, false, label, false, label ? kAccent : stripeOf(groupOf(s)), movable(i)});
            const size_t place = g.places[size_t(i)];
            if (playing && place && !ran.empty() && std::find(ran.begin(), ran.end(), place) != ran.end())  // (what runs now, and what ran in the same tick)
                c.fill({head.left + 1, head.top + 1, head.right - 1, head.bottom - 1}, kAccent, place == ran.back() ? 60 : 24);
            const std::wstring tip = s.kind == Step::Raw && b.parts.size() == 1 && b.parts[0].mono ? rawProblem(s) : s.kind == Step::Command || s.kind == Step::Raw ? widen(s.op) : L"";
            if (movable(i))
                for (const bool grip : {false, true}) {  // (two areas: the grip has a cursor of its own)
                    sdlFormDrag({head.left, head.top, grip ? head.left + scale(20) : head.right, head.bottom}, [i](draw::Point p) { dragStep(i, p); }, [i] { pressStep(i); }, tip,
                                grip ? draw::Cursor::SizeAll : draw::Cursor::Arrow, [] {
                                    g.dragging = false;
                                    const int to = std::exchange(g.drop, -1);
                                    if (to > 0 && sdlFormDropped()) moveSteps(chosen(), to);
                                    gSdlDataForm.invalidate();
                                });
                    sdlFormMenu([i, head](draw::Point at) { stepMenu(at, i, head); });
                }
            else sdlFormArea(head, [i] { pressStep(i); }, tip, false), sdlFormMenu([i, head](draw::Point at) { stepMenu(at, i, head); });
            if (label) {
                const draw::Rect arrow{x + blockrows::textX(), head.top + blockrows::pad(), x + blockrows::textX() + scale(16), head.top + blockrows::pad() + blockrows::lineH()};
                kitpaint::drawGlyph(c, arrow, folded ? UiIcon::ChevronRight : UiIcon::ChevronDown, kDim, 9);
                sdlFormArea(arrow, [name = s.op] {
                    if (!g.folded.erase(name)) {
                        g.folded.insert(name);
                        int own = g.step;  // (a step that no longer shows is not the selected one)
                        while (own > 0 && g.flow[size_t(own)].kind != Step::Label) --own;
                        if (there(own) && g.flow[size_t(own)].op == name) g.step = g.anchor = own, g.marks.clear(), g.focus = -1;
                    }
                    gSdlDataForm.invalidate();
                }, L"", true);
            }
            paintSentence(c, b, i, head, textX, w, moving || s.kind == Step::GoesOn, true);
            if (hot || (sel && on.size() < 2 && !g.dragging)) {
                const std::vector<Act> acts = actsOf(i, b);
                for (int k = 0; k < int(acts.size()); ++k) {
                    const draw::Rect r = kitpaint::rowActionRect(blockrows::actionLine(toRect(head)), k, int(acts.size()));
                    kitpaint::drawIconFace(c, r, acts[size_t(k)].icon, acts[size_t(k)].tone, false, sdlFormHot(r));
                    sdlFormArea(r, [i, r, run = acts[size_t(k)].run] {
                        if (g.step != i) g.marks.clear(), g.anchor = g.step = i;
                        run(r);
                    }, acts[size_t(k)].tip, true);
                }
            }
        }
        if (g.dragging && g.drop == i + 1 && (i + 1 == n || g.flow[size_t(i) + 1].kind == Step::Label)) blockrows::drawDropMark(c, x, right - x, y);
    }
    g.rowsFor = blockrows::lineH() * 1000 + blockrows::pad();
    endCard(n);
    addRow({l.x0, y, right, y + blockrows::addH()}, tr(L"Add label"), [](draw::Rect box) { addLabel(box); });
    y += blockrows::addH();
    if (std::exchange(g.reveal, false)) {
        const int was = dataState().formScroll;
        showStep(g.step);
        if (dataState().formScroll != was) gSdlDataForm.invalidate();
    }
    if (g.goOn.first >= 0 && gSdlDataForm.host()) {
        const auto to = std::exchange(g.goOn, {-1, 0});
        gSdlDataForm.host()->timer(0, [to] { openChip(to.first, to.second); });
    }
}

}  // namespace scriptsview
