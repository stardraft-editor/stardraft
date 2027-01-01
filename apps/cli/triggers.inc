// stardraft-cli: the EUD triggers of a project (the Triggers workspace's model, include/stardraft/triggers.h), as JSON, and
// their edits (included by main.cpp after project.inc; it uses main.cpp's helpers).
//
//   project-triggers <project> [--path p]        the trigger set, or one node with its blocks
//   project-triggers-apply <project> <ops>       the edits below, all or none (saved to triggers.json)
//
// A node's path: its category (0 Definitions, 1 On map start, 2 On every trigger cycle), then its folders and triggers
// by index, as "2.0.1". A block is {"block": "<block id>", "args": {"<parameter>": value}, "enabled": bool,
// "lists": [[block, ...], ...] (a container's blocks)}; its parameters are named as the block library names them.
// Operations: add_folder (parent, name), add_trigger (parent, name, comment, enabled, conditions, actions, index),
// add_variable (parent, name, kind, initial, size), set_node (path; name, comment, enabled, initial, conditions,
// actions), delete_node (path), move_node (path, parent, index), add_block (path, list, index, block, in),
// set_block (path, list, index, block, in), delete_block (path, list, index, in).
// list: "conditions" or "actions" of a trigger. in: the way into a container's blocks, as [[list, index], ...]: each step
// takes the block at `index` of the container's list `list` (its blocks, one list per the block library's lists).

namespace {

std::vector<int> nodePath(const std::string& text) {
    std::vector<int> out;
    std::stringstream ss(text);
    std::string part;
    while (std::getline(ss, part, '.')) {
        char* end = nullptr;
        const long v = std::strtol(part.c_str(), &end, 10);
        if (part.empty() || *end) fail("a node path is numbers with dots, as \"2.0.1\": \"" + text + "\"");
        out.push_back(int(v));
    }
    if (out.empty()) fail("a node path is needed");
    return out;
}

std::string pathText(const std::vector<int>& p) {
    std::string s;
    for (size_t i = 0; i < p.size(); ++i) s += (i ? "." : "") + std::to_string(p[i]);
    return s;
}

// The parameter values of a block as a JSON object (by the library's parameter names).
Json blockArgsJson(const TriggerDef& d, const TriggerCall& c) {
    Obj o;
    for (size_t i = 0; i < d.params.size() && i < c.args.size(); ++i) o.add(d.params[i].name, c.args[i]);
    return o;
}

Json blockJson(const TriggerCall& c) {
    const TriggerDef* d = TriggerDef::find(c.def);
    Obj o;
    o.add("block", c.def).add("enabled", c.enabled);
    if (!d) {
        o.add("unknown", true);
        return o;
    }
    o.add("title", d->title).add("sentence", d->shownSentence(c.args)).add("args", blockArgsJson(*d, c));
    if (!c.lists.empty()) {
        Json lists = jarr();
        for (const auto& l : c.lists) {
            Json items = jarr();
            for (const TriggerCall& k : l) items.items.push_back(blockJson(k));
            lists.items.push_back(items);
        }
        o.add("lists", lists);
    }
    return o;
}

// A block from its JSON form: its parameters by name (the defaults of the block library for the rest).
TriggerCall blockFromJson(const Json& j) {
    const std::string id = j.str("block");
    const TriggerDef* d = TriggerDef::find(id);
    if (!d) fail("no block \"" + id + "\" in the block library");
    TriggerCall c = TriggerCall::make(*d);
    c.enabled = j.boolean("enabled", true);
    if (const Json* args = j.get("args")) {
        for (const auto& f : args->fields) {
            const int i = d->param(f.first);
            if (i < 0) fail("block " + id + " has no parameter \"" + f.first + "\"");
            const Json& v = f.second;
            if (v.type == Json::Type::Number) c.args[size_t(i)] = v.n == std::floor(v.n) ? std::to_string(static_cast<long long>(v.n)) : std::to_string(v.n);
            else if (v.type == Json::Type::String) c.args[size_t(i)] = v.s;
            else if (v.type == Json::Type::Bool) c.args[size_t(i)] = v.b ? "1" : "0";
            else fail("parameter \"" + f.first + "\" must be a number, text or yes/no");
        }
    }
    if (const Json* lists = j.get("lists")) {
        for (size_t l = 0; l < lists->items.size() && l < d->lists.size(); ++l) {
            if (c.lists.size() <= l) c.lists.resize(d->lists.size());
            c.lists[l].clear();  // (the given blocks take the place of the ones a new block has, as an If's Always)
            for (const Json& k : lists->items[l].items) c.lists[l].push_back(blockFromJson(k));
        }
    }
    return c;
}

// The block list of a node: the trigger's conditions or actions, or the list of a container block on the way `in`.
std::vector<TriggerCall>& blockList(TriggerNode& node, const std::string& list, const std::vector<Json>* in) {
    if (node.kind != TriggerNode::Kind::Trigger && !node.isDrawing()) fail("only a trigger or a drawing has blocks");
    if (node.isDrawing() && list != "actions") fail("a drawing has its parts in \"actions\"");
    std::vector<TriggerCall>* v = list == "conditions" ? &node.conditions : list == "actions" ? &node.actions : nullptr;
    if (!v) fail("list must be \"conditions\" or \"actions\"");
    if (in) {
        for (const Json& step : *in) {
            if (step.items.size() != 2 || step.items[0].type != Json::Type::Number || step.items[1].type != Json::Type::Number)
                fail("\"in\" steps are [list, index]");
            const double at = step.items[1].n, l = step.items[0].n;
            if (at < 0 || at >= double(v->size()) || at != std::floor(at)) fail("\"in\": no block " + std::to_string(static_cast<long long>(at)));
            TriggerCall& call = (*v)[size_t(at)];
            // The container's lists are the block library's (TriggerDef::lists): a list the block does not have is refused.
            const TriggerDef* def = TriggerDef::find(call.def);
            if (!def || l < 0 || l >= double(def->lists.size()) || l != std::floor(l))
                fail("\"in\": block " + call.def + " has no list " + std::to_string(static_cast<long long>(l)));
            if (call.lists.size() < def->lists.size()) call.lists.resize(def->lists.size());
            v = &call.lists[size_t(l)];
        }
    }
    return *v;
}

// The kind of a variable by its name (TriggerVariable::kindLabel).
TriggerVariable::Kind variableKind(const std::string& name) {
    static const std::map<std::string, TriggerVariable::Kind> shorter = {
        {"per player", TriggerVariable::Kind::PerPlayer}, {"array", TriggerVariable::Kind::Array}, {"unit", TriggerVariable::Kind::Unit}, {"constant", TriggerVariable::Kind::Constant}};
    if (const auto it = shorter.find(name); it != shorter.end()) return it->second;
    for (int k = 0; k < TriggerVariable::kKinds; ++k)
        if (name == TriggerVariable::kindLabel(TriggerVariable::Kind(k))) return TriggerVariable::Kind(k);
    fail("kind must be one of: number, flag, per player, array, unit, constant, text, unit group, timer, text menu, command card, effect, drawing");
}
// What a number, a constant, a list or a player array holds ("holds": "UnitType", "Location", "Dat:weapons"), with its default value.
void readHolds(TriggerNode& n, const Json& op) {
    using K = TriggerVariable::Kind;
    if (n.kind != TriggerNode::Kind::Variable || !op.get("holds")) return;
    const std::string holds = textOf(op, "holds");
    if (n.variable.kind != K::Number && n.variable.kind != K::Constant && n.variable.kind != K::Array && n.variable.kind != K::PerPlayer)
        fail("\"holds\" is for a number, a constant, an array or a per player variable");
    std::string known;
    bool found = false;
    for (const std::string& t : TriggerSet::variableTypes())
        if (t != "YesNo" && t != "UnitRef") known += (known.empty() ? "" : ", ") + t, found |= t == holds;
    if (!found) fail("\"holds\" is one of: " + known);
    const std::string to = holds == "Number" ? "" : holds;
    if (to == n.variable.holds) return;
    n.variable.holds = to, n.variable.initial = TriggerSet::newParam("", holds).variable.initial;
    if (n.variable.kind == K::Array) n.variable.playerValues.clear();
    else if (!n.variable.playerValues.empty()) n.variable.playerValues.assign(8, "");
}

Json nodeJson(const TriggerNode& n, const std::vector<int>& path) {
    Obj o;
    if (n.isLine()) {  // a text menu's line: its text, when it can be clicked and what a click runs
        Json conds = jarr(), acts = jarr();
        for (const TriggerCall& c : n.conditions) conds.items.push_back(blockJson(c));
        for (const TriggerCall& c : n.actions) acts.items.push_back(blockJson(c));
        if (n.isButton())
            return o.add("path", pathText(path)).add("kind", "button").add("enabled", n.enabled).add("place", n.buttonPlace()).add("icon", std::atoi(n.buttonValue(TriggerNode::ButtonIcon).c_str())).add("text", n.lineText())
                .add("key", n.buttonValue(TriggerNode::ButtonKey)).add("off", n.buttonValue(TriggerNode::ButtonOff)).add("game", n.buttonValue(TriggerNode::ButtonGame)).add("minerals", n.buttonValue(TriggerNode::ButtonMinerals)).add("gas", n.buttonValue(TriggerNode::ButtonGas))
                .add("energy", n.buttonValue(TriggerNode::ButtonEnergy)).add("target", n.buttonValue(TriggerNode::ButtonTarget)).add("conditions", conds).add("actions", acts);
        return o.add("path", pathText(path)).add("kind", "line").add("enabled", n.enabled).add("text", n.lineText()).add("conditions", conds).add("actions", acts);
    }
    o.add("path", pathText(path)).add("name", n.name).add("enabled", n.enabled).add("comment", n.comment);
    switch (n.kind) {
    case TriggerNode::Kind::Category: o.add("kind", "category"); break;
    case TriggerNode::Kind::Folder: o.add("kind", "folder"); break;
    case TriggerNode::Kind::Trigger: o.add("kind", "trigger"); break;
    case TriggerNode::Kind::Variable: o.add("kind", "variable").add("variable_kind", TriggerVariable::kindLabel(n.variable.kind)).add("initial", n.variable.initial).add("holds", n.variable.holds.empty() ? "Number" : n.variable.holds); break;
    }
    if (n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Timer)
        o.add("unit", n.variable.timerFrames ? "f" : "s").add("end", n.variable.timerAgain ? "again" : "stop").add("start", n.variable.timerAtStart ? "map" : "trigger")
            .add("per", n.variable.timerEachPlayer ? "player" : "game");
    if (n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Effect) {
        Json layers = jarr();
        for (const stardraft::EffectLayer& l : n.variable.layers) {
            Obj x;
            x.add("image", l.image).add("first", l.first).add("last", l.last).add("step", l.step).add("look", stardraft::effectLook(l.look).key).add("x", l.x).add("y", l.y);
            x.add("moveX", l.moveX).add("moveY", l.moveY).add("start", l.start).add("length", l.length).add("hidden", !l.visible);
            if (l.pattern != stardraft::EffectPattern::None)
                x.add("pattern", stardraft::effectPatterns()[size_t(l.pattern)].key).add("copies", l.copies).add("size", l.size).add("angle", l.angle).add("delay", l.delay);
            layers.items.push_back(x.j);
        }
        Json sounds = jarr();
        for (const stardraft::EffectSound& s : n.variable.effectSounds) {
            Obj x;
            x.add("sound", s.sound).add("start", s.start);
            sounds.items.push_back(x.j);
        }
        o.add("repeat", n.variable.effectRepeat).add("layers", layers).add("sounds", sounds);
    }
    if (n.kind == TriggerNode::Kind::Variable && n.variable.kind == TriggerVariable::Kind::Unit) o.add("per", n.variable.unitEachPlayer ? "player" : "game");
    if (n.isCard()) {
        Json units = jarr();
        for (const std::string& u : n.variable.playerValues) units.items.push_back(jnum(std::atoi(u.c_str())));
        o.add("units", units);
    }
    if (n.isDrawing()) {  // its parts
        Json acts = jarr();
        for (const TriggerCall& c : n.actions) acts.items.push_back(blockJson(c));
        o.add("actions", acts);
    }
    if (n.kind == TriggerNode::Kind::Trigger) {
        Json conds = jarr(), acts = jarr();
        for (const TriggerCall& c : n.conditions) conds.items.push_back(blockJson(c));
        for (const TriggerCall& c : n.actions) acts.items.push_back(blockJson(c));
        o.add("conditions", conds).add("actions", acts);
    }
    if (!n.children.empty()) {
        Json kids = jarr();
        for (size_t i = 0; i < n.children.size(); ++i) {
            std::vector<int> p = path;
            p.push_back(int(i));
            kids.items.push_back(nodeJson(n.children[i], p));
        }
        o.add("children", kids);
    }
    return o;
}

// A timer's settings, and a unit variable's (one unit, or one for each player), by the names and values of triggers.json.
void readTimer(TriggerNode& n, const Json& op) {
    if (n.kind != TriggerNode::Kind::Variable || (n.variable.kind != TriggerVariable::Kind::Timer && n.variable.kind != TriggerVariable::Kind::Unit)) return;
    const auto set = [&](const char* key, bool& to, const char* no, const char* yes) {
        if (!op.get(key)) return;
        const std::string s = textOf(op, key);
        if (s != no && s != yes) fail(std::string("\"") + key + "\" is " + no + " or " + yes);
        to = s == yes;
    };
    if (n.variable.kind == TriggerVariable::Kind::Unit) return set("per", n.variable.unitEachPlayer, "game", "player");
    set("unit", n.variable.timerFrames, "s", "f"), set("end", n.variable.timerAgain, "stop", "again");
    set("start", n.variable.timerAtStart, "trigger", "map"), set("per", n.variable.timerEachPlayer, "game", "player");
}

// An effect's layers (from the lowest to the top one) and whether it repeats, as triggers.json has them.
void readEffect(TriggerNode& n, const Json& op) {
    if (n.kind != TriggerNode::Kind::Variable || n.variable.kind != TriggerVariable::Kind::Effect) return;
    n.variable.effectRepeat = op.boolean("repeat", n.variable.effectRepeat);
    if (op.get("sounds")) {
        std::vector<stardraft::EffectSound> sounds;
        for (const Json& j : arrayOf(op, "sounds")) sounds.push_back(stardraft::readEffectSound(j));
        if (sounds.size() > size_t(stardraft::kEffectSounds)) fail("an effect has at most " + std::to_string(stardraft::kEffectSounds) + " sounds");
        if (std::any_of(sounds.begin(), sounds.end(), [](const auto& s) { return s.sound.empty(); })) fail("a sound of an effect needs \"sound\", its file");
        n.variable.effectSounds = std::move(sounds);
    }
    if (!op.get("layers")) return;
    std::vector<stardraft::EffectLayer> layers;
    for (const Json& j : arrayOf(op, "layers")) {
        std::string looks;
        bool known = !j.get("look");
        for (const auto& l : stardraft::effectLooks()) looks += (looks.empty() ? "" : ", ") + std::string(l.key), known |= j.str("look") == l.key;
        if (!known) fail("a layer's look is one of: " + looks);
        std::string patterns;
        known = !j.get("pattern");
        for (const auto& p : stardraft::effectPatterns()) patterns += (patterns.empty() ? "" : ", ") + std::string(p.key), known |= j.str("pattern") == p.key;
        if (!known) fail("a layer's pattern is one of: " + patterns);
        layers.push_back(stardraft::readEffectLayer(j));
    }
    if (layers.size() > size_t(stardraft::kEffectLayers)) fail("an effect has at most " + std::to_string(stardraft::kEffectLayers) + " layers");
    n.variable.layers = std::move(layers);
}

// The category index of a parent word: a number, or the category's name.
std::vector<int> parentPath(const TriggerSet& set, const Json& op) {
    const Json* p = op.get("parent");
    if (!p) return {2};
    if (p->type == Json::Type::Number) return {int(p->n)};
    if (p->type == Json::Type::String) {
        for (size_t i = 0; i < set.roots.size(); ++i)
            if (lower(set.roots[i].name) == lower(p->s)) return {int(i)};
        return nodePath(p->s);
    }
    fail("\"parent\" is a category name or a node path");
}

TriggerNode& nodeAt(TriggerSet& set, const std::vector<int>& path) {
    TriggerNode* n = set.at(path);
    if (!n) fail("no node at " + pathText(path));
    return *n;
}

// A trigger in Definitions as a block of the map's own: "own" (action, condition or value) and its "params".
void readOwn(TriggerSet& set, TriggerNode& n, const Json& op) {
    if (n.kind != TriggerNode::Kind::Trigger) return;
    if (op.get("own")) {
        const std::string own = textOf(op, "own");
        if (own != "action" && own != "condition" && own != "value") fail("\"own\" is action, condition or value");
        n.own = own == "condition" ? TriggerNode::Own::Condition : own == "value" ? TriggerNode::Own::Value : TriggerNode::Own::Action;
    }
    if (op.get("sentence")) n.sentence = textOf(op, "sentence");  // ("Kill {amount} {kind}": each parameter as {name})
    if (op.get("params")) {
        std::vector<TriggerNode> params;
        std::vector<int> from;  // (a parameter with the same name and type stays: its uses keep their values)
        for (const Json& j : arrayOf(op, "params")) {
            const std::string type = j.str("type", "Number");
            params.push_back(TriggerSet::newParam(j.str("name"), type));
            if (TriggerSet::paramType(params.back()) != type) {
                std::string known;
                for (const std::string& t : TriggerSet::paramTypes()) known += (known.empty() ? "" : ", ") + t;
                fail("a parameter's type is one of: " + known);
            }
            if (j.get("default")) params.back().variable.initial = j.str("default");
            const auto was = std::find_if(n.params.begin(), n.params.end(), [&](const TriggerNode& p) { return p.name == params.back().name && TriggerSet::paramType(p) == type; });
            from.push_back(was == n.params.end() ? -1 : int(was - n.params.begin()));
        }
        set.setParams(n, std::move(params), from);
    } else if (op.get("sentence")) {  // (the parameters follow the sentence's order)
        std::vector<int> from;
        for (int i = 0; i < int(n.params.size()); ++i) from.push_back(i);
        set.setParams(n, n.params, from);
    }
}

// A text menu's "lines": each a text, or {"text", "conditions", "actions"} (a line with actions can be clicked).
void readLines(TriggerNode& n, const Json& op) {
    if (!op.get("lines")) return;
    if (!n.isMenu()) fail("\"lines\" is for a text menu");
    std::vector<TriggerNode> lines;
    for (const Json& j : arrayOf(op, "lines")) {
        TriggerNode l = TriggerSet::newMenuLine(j.type == Json::Type::String ? j.s : j.str("text"));
        if (l.lineText().find('\n') != std::string::npos) fail("a line of a text menu is one line of text");
        if (j.get("conditions"))
            for (const Json& b : arrayOf(j, "conditions")) l.conditions.push_back(blockFromJson(b));
        if (j.get("actions"))
            for (const Json& b : arrayOf(j, "actions")) l.actions.push_back(blockFromJson(b));
        lines.push_back(std::move(l));
    }
    if (lines.size() > size_t(TriggerVariable::kMenuLines)) fail("a text menu has at most 11 lines");
    n.children = std::move(lines);
}

// A command card's "units" (the types that show it) and "buttons": {"place", "icon", "text", "key", "off", "game",
// "minerals", "gas", "energy", "target", "conditions", "actions"}.
void readCardButton(TriggerNode& b, const Json& j) {
    const auto put = [&](const char* name, TriggerNode::ButtonValue v) {
        if (const Json* x = j.get(name)) b.line[0].args[size_t(v)] = x->type == Json::Type::String ? x->s : std::to_string(int(num(j, name)));
    };
    put("text", TriggerNode::ButtonText), put("icon", TriggerNode::ButtonIcon), put("key", TriggerNode::ButtonKey), put("off", TriggerNode::ButtonOff), put("game", TriggerNode::ButtonGame);
    put("minerals", TriggerNode::ButtonMinerals), put("gas", TriggerNode::ButtonGas), put("energy", TriggerNode::ButtonEnergy), put("target", TriggerNode::ButtonTarget);
    if (const std::string& target = b.line[0].args[TriggerNode::ButtonTarget]; !target.empty() && target != "place" && target != "unit") fail("\"target\" is place, unit, or empty");
    const auto& a = b.line[0].args;
    const std::string &key = a[TriggerNode::ButtonKey], &off = a[TriggerNode::ButtonOff], &icon = a[TriggerNode::ButtonIcon];
    if (!key.empty() && key != "esc" && !(key.size() == 1 && key[0] >= 'a' && key[0] <= 'z')) fail("\"key\" is a letter from a to z, esc, or empty");
    if (off != "gray" && off != "hide") fail("\"off\" is gray or hide");
    if (icon.empty() || icon.size() > 4 || icon.find_first_not_of("0123456789") != std::string::npos) fail("\"icon\" is the number of an icon");
    b.line[0].normalizeText();
}
void readCard(TriggerNode& n, const Json& op) {
    if (op.get("units")) {
        if (!n.isCard()) fail("\"units\" is for a command card");
        n.variable.playerValues.clear();
        for (const Json& u : arrayOf(op, "units")) {
            const std::string id = u.type == Json::Type::String ? u.s : std::to_string(int(u.n));
            if (id.empty() || id.size() > 3 || id.find_first_not_of("0123456789") != std::string::npos || std::atoi(id.c_str()) >= kCardSets)
                fail("\"units\" has the numbers of unit types, 0 to " + std::to_string(kCardSets - 1));
            n.variable.playerValues.push_back(std::to_string(std::atoi(id.c_str())));
        }
    }
    if (!op.get("buttons")) return;
    if (!n.isCard()) fail("\"buttons\" is for a command card");
    n.children.clear();
    for (const Json& j : arrayOf(op, "buttons")) {
        const int place = int(num(j, "place"));
        if (place < 1 || place > TriggerVariable::kCardPlaces || n.buttonAt(place)) fail("each button of a command card has a place of its own, 1 to 9");
        TriggerNode b = TriggerSet::newCardButton(place);
        readCardButton(b, j);
        if (j.get("conditions"))
            for (const Json& c : arrayOf(j, "conditions")) b.conditions.push_back(blockFromJson(c));
        if (j.get("actions"))
            for (const Json& c : arrayOf(j, "actions")) b.actions.push_back(blockFromJson(c));
        n.children.insert(n.children.begin() + TriggerSet::cardIndex(n, place), std::move(b));
    }
}

// A drawing's parts: "actions" with the blocks act.drawtext, act.drawicon, act.drawbox and act.drawbutton.
void readParts(TriggerNode& n, const Json& op) {
    if (!op.get("actions") || n.kind == TriggerNode::Kind::Trigger) return;
    if (!n.isDrawing()) fail("only a trigger or a drawing has actions");
    n.actions.clear();
    for (const Json& j : arrayOf(op, "actions")) n.actions.push_back(blockFromJson(j));
}

// One edit of the set (throws CliError on a bad one).
void applyTriggerOp(TriggerSet& set, const Json& op) {
    set.publishBlocks(), set.fitCalls();  // (an own block that an earlier op made)
    const std::string name = op.str("op");
    if (name == "add_folder" || name == "add_trigger" || name == "add_variable") {
        const std::vector<int> parent = parentPath(set, op);
        TriggerNode& p = nodeAt(set, parent);
        if (p.kind == TriggerNode::Kind::Trigger || p.kind == TriggerNode::Kind::Variable) fail("a trigger or a variable holds no nodes");
        const std::string title = textOf(op, "name");
        TriggerNode n;
        if (name == "add_folder") {
            n = TriggerSet::newFolder(title);
        } else if (name == "add_variable") {
            n = TriggerSet::newVariable(title, variableKind(op.str("kind", "number")));
            readHolds(n, op);
            if (op.get("initial")) n.variable.initial = textOf(op, "initial");
            if (op.get("size")) n.variable.size = int(num(op, "size"));
            readTimer(n, op), readEffect(n, op);
            readLines(n, op);
            readCard(n, op);
            readParts(n, op);
        } else {
            n = TriggerSet::newTrigger(title);
            readOwn(set, n, op);
            if (op.get("comment")) n.comment = textOf(op, "comment");
            n.enabled = op.boolean("enabled", true);
            if (op.get("conditions")) {
                n.conditions.clear();
                for (const Json& j : arrayOf(op, "conditions")) n.conditions.push_back(blockFromJson(j));
            }
            if (op.get("actions")) {
                n.actions.clear();
                for (const Json& j : arrayOf(op, "actions")) n.actions.push_back(blockFromJson(j));
            }
        }
        const int at = op.get("index") ? int(num(op, "index")) : int(p.children.size());
        p.children.insert(p.children.begin() + std::clamp(at, 0, int(p.children.size())), n);
    } else if (name == "set_node") {
        TriggerNode& n = nodeAt(set, nodePath(textOf(op, "path")));
        if (n.isLine())
            for (const char* f : {"name", "own", "params", "sentence"})
                if (op.get(f)) fail(std::string("a line of a text menu has no ") + f);
        if (op.get("name")) {
            const std::string to = textOf(op, "name");
            if (n.kind == TriggerNode::Kind::Trigger && nodePath(textOf(op, "path"))[0] == 0) set.renameTrigger(n.name, to);
            else n.name = to;
        }
        readOwn(set, n, op);
        if (op.get("comment")) n.comment = textOf(op, "comment");
        if (op.get("enabled")) n.enabled = op.boolean("enabled", true);
        readHolds(n, op);
        if (op.get("initial") && n.kind == TriggerNode::Kind::Variable) n.variable.initial = textOf(op, "initial");
        readTimer(n, op), readEffect(n, op);
        readLines(n, op);
        readCard(n, op);
        readParts(n, op);
        if (n.isButton()) readCardButton(n, op);
        if (n.isButton() && op.get("place")) {  // (n moves in its card: after the other changes, below)
            const std::vector<int> path = nodePath(textOf(op, "path"));
            const TriggerNode* there = nodeAt(set, std::vector<int>(path.begin(), path.end() - 1)).buttonAt(int(num(op, "place")));
            if (num(op, "place") < 1 || num(op, "place") > TriggerVariable::kCardPlaces || (there && there != &n)) fail("\"place\" is a free place of the card, 1 to 9");
        }
        if (op.get("text") && !n.isButton()) {  // (a text menu's line)
            if (!n.isLine()) fail("only a line of a text menu has a text");
            if (textOf(op, "text").find('\n') != std::string::npos) fail("a line of a text menu is one line of text");
            n.line[0].args[0] = textOf(op, "text"), n.line[0].normalizeText();
        }
        if (op.get("conditions") || (op.get("actions") && !n.isDrawing())) {
            if (n.kind != TriggerNode::Kind::Trigger) fail("only a trigger has conditions and actions");
            if (op.get("conditions")) {
                n.conditions.clear();
                for (const Json& j : arrayOf(op, "conditions")) n.conditions.push_back(blockFromJson(j));
            }
            if (op.get("actions")) {
                n.actions.clear();
                for (const Json& j : arrayOf(op, "actions")) n.actions.push_back(blockFromJson(j));
            }
        }
        if (n.isButton() && op.get("place")) {
            const std::vector<int> path = nodePath(textOf(op, "path"));
            TriggerNode& card = nodeAt(set, std::vector<int>(path.begin(), path.end() - 1));
            TriggerNode moved = n;
            moved.line[0].args[TriggerNode::ButtonPlace] = std::to_string(int(num(op, "place")));
            card.children.erase(card.children.begin() + path.back());
            card.children.insert(card.children.begin() + TriggerSet::cardIndex(card, moved.buttonPlace()), std::move(moved));
        }
    } else if (name == "delete_node") {
        const std::vector<int> p = nodePath(textOf(op, "path"));
        if (p.size() < 2) fail("categories cannot be deleted");
        nodeAt(set, p);
        set.remove(p);
    } else if (name == "move_node") {
        const std::vector<int> from = nodePath(textOf(op, "path"));
        const std::vector<int> parent = parentPath(set, op);
        const int index = op.get("index") ? int(num(op, "index")) : 0;
        if (set.move(from, parent, index).empty()) fail("the node cannot move there");
    } else if (name == "add_block") {
        TriggerNode& n = nodeAt(set, nodePath(textOf(op, "path")));
        std::vector<TriggerCall>& list = blockList(n, textOf(op, "list"), op.get("in") ? &arrayOf(op, "in") : nullptr);  // (see blockList)
        const int at = op.get("index") ? int(num(op, "index")) : int(list.size());
        list.insert(list.begin() + std::clamp(at, 0, int(list.size())), blockFromJson(need(op, "block")));
    } else if (name == "set_block") {
        TriggerNode& n = nodeAt(set, nodePath(textOf(op, "path")));
        std::vector<TriggerCall>& list = blockList(n, textOf(op, "list"), op.get("in") ? &arrayOf(op, "in") : nullptr);
        const int at = int(num(op, "index"));
        if (at < 0 || at >= int(list.size())) fail("no block " + std::to_string(at));
        list[size_t(at)] = blockFromJson(need(op, "block"));
    } else if (name == "delete_block") {
        TriggerNode& n = nodeAt(set, nodePath(textOf(op, "path")));
        std::vector<TriggerCall>& list = blockList(n, textOf(op, "list"), op.get("in") ? &arrayOf(op, "in") : nullptr);
        const int at = int(num(op, "index"));
        if (at < 0 || at >= int(list.size())) fail("no block " + std::to_string(at));
        list.erase(list.begin() + at);
    } else {
        fail("unknown trigger op \"" + name + "\": add_folder, add_trigger, add_variable, set_node, delete_node, move_node, add_block, set_block, delete_block");
    }
}

}  // namespace

static Json cmdProjectTriggers(Session& s) {
    if (s.args.positional.empty()) fail("usage: stardraft-cli project-triggers <project> [--path p]");
    const EudProject pr = openProject(s.args.positional[0]);
    TriggerSet set;
    std::string err;
    if (!set.load(triggersFileOf(pr), err)) fail(err);
    if (s.args.has("path")) {
        const std::vector<int> p = nodePath(s.args.get("path"));
        const TriggerNode* n = set.at(p);
        if (!n) fail("no node at " + pathText(p));
        return nodeJson(*n, p);
    }
    Json roots = jarr();
    for (size_t i = 0; i < set.roots.size(); ++i) roots.items.push_back(nodeJson(set.roots[i], {int(i)}));
    return Obj().add("project", ustr(pr.file())).add("format", set.fileVersion).add("categories", roots);
}

static Json cmdProjectTriggersApply(Session& s) {
    if (s.args.positional.size() < 2) fail("usage: stardraft-cli project-triggers-apply <project> <ops.json | '[...]'>");
    const EudProject pr = openProject(s.args.positional[0]);
    const std::string src = s.args.positional[1];
    const bool inlineText = !src.empty() && (src[0] == '[' || src[0] == '{');
    if (src == "-") fail("project-triggers-apply takes its operations inline or from a file");
    const std::string text = inlineText ? src : readText(upath(src));
    const Json doc = parseJson(text, "the operations");
    const Json* ops = doc.type == Json::Type::Array ? &doc : doc.get("ops");
    if (!ops || ops->type != Json::Type::Array) fail("the operations must be a list, or an object with \"ops\": [...]");
    TriggerSet set;
    std::string err;
    if (!set.load(triggersFileOf(pr), err)) fail(err);
    for (size_t i = 0; i < ops->items.size(); ++i) {
        try {
            applyTriggerOp(set, ops->items[i]);
        } catch (const std::exception& e) {
            fail("op " + std::to_string(i) + " (" + ops->items[i].str("op", "?") + "): " + e.what() + "; the triggers are not changed");
        }
    }
    if (!set.save(triggersFileOf(pr), err)) fail(err);
    return Obj().add("saved", ustr(triggersFileOf(pr))).add("operations", int(ops->items.size()));
}
