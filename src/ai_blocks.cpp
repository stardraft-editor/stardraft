#include "stardraft/ai_blocks.h"

#include <algorithm>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string_view>
#include <set>

#include "file_write.h"
#include "json.h"

namespace stardraft::aiscript {

using K = Node::Kind;

const std::vector<KindInfo>& kinds() {
    static const std::vector<KindInfo> k = {
        {K::Command, "cmd", "Command", "", {}, ""},
        {K::If, "if", "If", "If {condition}", {"Then", "Else"}, "Run Then when the condition is true, else run Else."},
        {K::Repeat, "repeat", "Repeat", "Repeat", {"Do"}, "Run the blocks again and again. Put a wait in it."},
        {K::Every, "every", "Repeat every", "Repeat every {time}", {"Do"}, "Run the blocks, wait, and run them again."},
        {K::Parallel, "parallel", "In parallel", "In parallel", {"Do"},
         "Run the blocks as a new thread of the script (multirun). The blocks after this one run at the same time."},
        {K::ByRace, "race", "By enemy race", "By enemy race", {"Terran", "Zerg", "Protoss"}, "Run the blocks of the enemy's race."},
        {K::Attack, "attack", "Attack", "Attack with", {"Units", "Before the attack"},
         "Clear the attack group, add the units in Units (Add to the attack), train and gather them, run Before the attack (for "
         "example a Wait), then attack."},
        {K::StartTown, "starttown", "Start town", "Start town", {},
         "The usual start of a town script: wait 1, start_town, defaultbuild_off, default_min 0, wait 1."},
        {K::Label, "label", "Label", "Label {name}", {}, "A name for the place. The jump commands (Go to, Run and come back, ...) go to it."},
        {K::BuildStep, "step", "Build step", "Build {count} {unit}, priority {priority}, and wait until it starts", {},
         "Build until the town has this count in all (not this many more), then wait until the last one has started (build and "
         "wait_buildstart). The usual step of a build order."},
        {K::BuildOrder, "buildorder", "Build order", "Build order", {"Steps"},
         "Its blocks in order: each Build step waits until its unit starts, so the next step comes after it."},
    };
    return k;
}
const KindInfo& kindInfo(K k) {
    for (const KindInfo& i : kinds())
        if (i.kind == k) return i;
    return kinds().front();
}

const std::vector<uint8_t>& conditions() {
    static const std::vector<uint8_t> c = {0x6A, 0x01, 0x54, 0x5D, 0x5E, 0x31, 0x30, 0x3C, 0x70, 0x3A, 0x49, 0x5F};
    return c;
}
const char* conditionSentence(uint8_t op) {
    switch (op) {
    case 0x01: return "the AI has no {unit}";
    case 0x30: return "a chance of {chance}/256";
    case 0x31: return "{minutes} game minutes have passed";
    case 0x3A: return "the town has fewer than {number} × 32 regions";
    case 0x3C: return "the enemy can be reached by ground";
    case 0x49: return "rush {kind} is seen";
    case 0x54: return "the AI has {minerals} minerals and {gas} gas";
    case 0x5D: return "the enemy has {unit}";
    case 0x5E: return "the enemy has {minerals} minerals and {gas} gas";
    case 0x5F: return "the difficulty is {compare} {number}";
    case 0x6A: return "the AI has {unit}";
    case 0x70: return "the AI does not have exactly {count} expansions";
    }
    return "";
}
std::vector<ParamInfo> conditionParams(uint8_t op) {
    const CommandInfo* ci = command(op);
    if (!ci) return {};
    std::vector<ParamInfo> p = ci->params;
    if (!p.empty() && p.back().type == Param::Block) p.pop_back();
    return p;
}

namespace {
uint32_t defaultArg(const ParamInfo& p) {
    const std::string n = p.name;
    switch (p.type) {
    case Param::Unit:
    case Param::Military: return 0;     // Terran Marine
    case Param::Building: return 109;   // Supply Depot
    case Param::Priority: return 80;
    case Param::Frames: return 24;
    case Param::Percent: return 128;
    default: return n == "count" || n == "level" || n == "number" || n == "minutes" ? 1 : 0;
    }
}
}  // namespace

Node makeCommand(uint8_t op) {
    Node n;
    n.kind = K::Command, n.op = op;
    if (const CommandInfo* ci = command(op))
        for (const ParamInfo& p : ci->params) {
            n.args.push_back(defaultArg(p));
            if (p.type == Param::Block) n.labels.push_back("");
        }
    if (op == 0x06) n.args = {1, 109, 80};
    return n;
}
Node makeNode(K kind) {
    Node n;
    n.kind = kind;
    n.lists.resize(kindInfo(kind).lists.size());
    if (kind == K::Command) return makeCommand(0x02);
    if (kind == K::If) {
        n.op = 0x6A;
        for (const ParamInfo& p : conditionParams(n.op)) n.args.push_back(defaultArg(p));
    }
    if (kind == K::Every) n.args = {24 * 60};
    if (kind == K::Label) n.text = "label";
    if (kind == K::BuildStep) n.args = {1, 109, 80};  // (1 Supply Depot)
    return n;
}
std::vector<ParamInfo> nodeParams(const Node& n) {
    switch (n.kind) {
    case K::Command:
        if (const CommandInfo* ci = command(n.op)) return ci->params;
        return {};
    case K::If: return conditionParams(n.op);
    case K::Every: return {{Param::Frames, "time"}};
    case K::BuildStep: return {{Param::Byte, "count"}, {Param::Unit, "unit"}, {Param::Priority, "priority"}};
    default: return {};
    }
}
std::string nodeSentence(const Node& n) {
    if (n.kind == K::Command) {
        const CommandInfo* ci = command(n.op);
        return ci ? ci->sentence : "Unknown command";
    }
    if (n.kind == K::If) return std::string("If ") + conditionSentence(n.op);
    return kindInfo(n.kind).sentence;
}

// --- Compile ------------------------------------------------------------------------------------------------

namespace {
struct Emit {
    // (a command with its jumps by label, or a label's place)
    struct Item {
        bool mark = false;
        std::string label;  // mark: its name
        Command cmd;
        std::vector<std::string> to;  // the block parameters' labels
    };
    std::vector<Item> items;
    int next = 0;
    bool badLabel = false;  // (a label's name starts with @: the names of the places compile makes)
    std::vector<std::pair<std::string, const std::vector<Node>*>> later;  // In parallel: the thread's blocks, after the rest
    std::string fresh() { return "@" + std::to_string(++next); }
    void mark(const std::string& l) { items.push_back({true, l, {}, {}}); }
    void cmd(uint8_t op, std::vector<uint32_t> args, std::vector<std::string> to = {}, std::string text = {}) {
        Item i;
        i.cmd.op = op, i.cmd.args = std::move(args), i.cmd.text = std::move(text), i.to = std::move(to);
        items.push_back(std::move(i));
    }
    // (the end of a thread: stop, when the flow does not end there already)
    void end() {
        const CommandInfo* ci = items.empty() || items.back().mark ? nullptr : command(items.back().cmd.op);
        if (!ci || !ci->endsFlow) cmd(0x24, {});
    }
    void list(const std::vector<Node>& l) {
        for (const Node& n : l) node(n);
    }
    void node(const Node& n) {
        if (!n.enabled) return;
        const auto L = [&](size_t i) -> const std::vector<Node>& {
            static const std::vector<Node> none;
            return i < n.lists.size() ? n.lists[i] : none;
        };
        switch (n.kind) {
        case K::Command: {
            Item i;
            i.cmd.op = n.op, i.cmd.args = n.args, i.cmd.text = n.text, i.to = n.labels;
            items.push_back(std::move(i));
            break;
        }
        case K::Label:
            if (!n.text.empty() && n.text[0] == '@') badLabel = true;
            mark(n.text);
            break;
        case K::If: {
            const std::string yes = fresh(), end = fresh();
            std::vector<uint32_t> a = n.args;
            a.push_back(0);
            cmd(n.op, a, {yes});
            list(L(1));
            cmd(0x00, {0}, {end});
            mark(yes);
            list(L(0));
            mark(end);
            break;
        }
        case K::Repeat: {
            const std::string top = fresh();
            mark(top);
            list(L(0));
            cmd(0x00, {0}, {top});
            break;
        }
        case K::Every: {
            const std::string top = fresh();
            mark(top);
            list(L(0));
            cmd(0x02, {n.args.empty() ? 24u * 60 : n.args[0]});
            cmd(0x00, {0}, {top});
            break;
        }
        case K::Parallel: {
            const std::string at = fresh();
            cmd(0x48, {0}, {at});
            later.push_back({at, &L(0)});
            break;
        }
        case K::ByRace: {
            const std::string t = fresh(), z = fresh(), p = fresh(), end = fresh();
            cmd(0x39, {0, 0, 0}, {t, z, p});
            mark(t), list(L(0)), cmd(0x00, {0}, {end});
            mark(z), list(L(1)), cmd(0x00, {0}, {end});
            mark(p), list(L(2));
            mark(end);
            break;
        }
        case K::Attack:
            cmd(0x0B, {});
            list(L(0));
            cmd(0x0D, {});
            list(L(1));
            cmd(0x0E, {});
            break;
        case K::StartTown:
            cmd(0x02, {1}), cmd(0x03, {}), cmd(0x23, {}), cmd(0x22, {0}), cmd(0x02, {1});
            break;
        case K::BuildStep: {
            const uint32_t count = n.args.size() > 0 ? n.args[0] : 1, unit = n.args.size() > 1 ? n.args[1] : 0, pri = n.args.size() > 2 ? n.args[2] : 80;
            cmd(0x06, {count, unit, pri});
            cmd(0x0A, {count, unit});
            break;
        }
        case K::BuildOrder:
            list(L(0));
            break;
        }
    }
};
bool endsFlow(const Command& c) {
    const CommandInfo* ci = command(c.op);
    return ci && ci->endsFlow;
}
}  // namespace

namespace {
// (a wait that always waits: the AI's thread gives the game its turn there. The wait_* commands wait only until what
// they wait for is there, so they do not count)
bool hasWait(const std::vector<Node>& l) {
    for (const Node& n : l) {
        if (!n.enabled) continue;
        if ((n.kind == K::Command && n.op == 0x02 && !n.args.empty() && n.args[0] > 0) || n.kind == K::Every || n.kind == K::StartTown) return true;
        if (n.kind == K::Repeat && !n.lists.empty() && hasWait(n.lists[0])) return true;
        // (If and By enemy race: a wait in each of their lists)
        if ((n.kind == K::If || n.kind == K::ByRace) && !n.lists.empty() &&
            std::all_of(n.lists.begin(), n.lists.end(), [](const std::vector<Node>& sub) { return hasWait(sub); }))
            return true;
        if ((n.kind == K::Attack || n.kind == K::BuildOrder) &&
            std::any_of(n.lists.begin(), n.lists.end(), [](const std::vector<Node>& sub) { return hasWait(sub); }))
            return true;
    }
    return false;
}
void checkRepeats(const std::vector<Node>& l, const std::string& who, std::vector<std::string>& problems) {
    for (const Node& n : l) {
        if (!n.enabled) continue;
        if (n.kind == K::Repeat && (n.lists.empty() || !hasWait(n.lists[0])))
            problems.push_back(who + "a Repeat needs a Wait in it (in each list of an If or By enemy race): without one the AI never lets the game go on");
        for (const auto& sub : n.lists) checkRepeats(sub, who, problems);
    }
}
}  // namespace

bool compile(const Doc& d, Script& out, std::vector<std::string>& problems) {
    out = {};
    out.id = d.id, out.name = d.name, out.flags = d.flags;
    const std::string who = (d.id.empty() ? std::string("(no id)") : d.id) + ": ";
    checkRepeats(d.body, who, problems);
    Emit e;
    e.list(d.body);
    if (e.badLabel) problems.push_back(who + "a label's name cannot start with @");
    e.end();  // (the end of the script: stop, not the next script's code)
    for (size_t k = 0; k < e.later.size(); ++k) {  // (In parallel: each thread's blocks, then stop; a thread in a thread too)
        e.mark(e.later[k].first);
        e.list(*e.later[k].second);
        e.end();
    }
    // (blocks: a new one at each label; the first one where the script starts)
    std::map<std::string, size_t> blockOf;
    std::set<std::string> userLabels;
    out.blocks.push_back({"@start", {}});
    for (const Emit::Item& i : e.items) {
        if (i.mark) {
            if (i.label.empty()) problems.push_back(who + "a label has no name");
            else if (i.label[0] != '@' && !userLabels.insert(i.label).second) problems.push_back(who + "two labels are named \"" + i.label + "\"");
            // (a new block after commands (the one before runs into it, as in the file); labels at one place: one block)
            if (!out.blocks.back().commands.empty()) out.blocks.push_back({i.label, {}});
            blockOf[i.label] = out.blocks.size() - 1;
            continue;
        }
        out.blocks.back().commands.push_back(i.cmd);
    }
    blockOf["@start"] = 0;
    // (the jumps: their labels' blocks)
    size_t bi = 0, ci = 0;
    auto nextCmd = [&]() -> Command* {
        while (bi < out.blocks.size()) {
            if (ci < out.blocks[bi].commands.size()) return &out.blocks[bi].commands[ci++];
            ++bi, ci = 0;
        }
        return nullptr;
    };
    for (const Emit::Item& i : e.items) {
        if (i.mark) continue;
        Command* c = nextCmd();
        if (!c) break;
        const CommandInfo* info = command(c->op);
        if (!info) continue;
        size_t t = 0;
        for (size_t k = 0; k < info->params.size() && k < c->args.size(); ++k) {
            if (info->params[k].type != Param::Block) continue;
            const std::string l = t < i.to.size() ? i.to[t] : std::string();
            ++t;
            if (const auto it = blockOf.find(l); it != blockOf.end()) c->args[k] = uint32_t(it->second);
            else {
                problems.push_back(who + info->name + (l.empty() ? std::string(" goes to no label") : " goes to \"" + l + "\", but there is no label with that name"));
                c->args[k] = 0;
            }
        }
    }
    // (the last block ends the flow: compile ends with stop)
    if (out.blocks.back().commands.empty() || !endsFlow(out.blocks.back().commands.back())) out.blocks.back().commands.push_back({0x24, {}, {}});
    // (labels the editor shows, not "@n": the block's first label)
    for (const auto& [l, b] : blockOf)
        if (!l.empty() && l[0] != '@' && out.blocks[b].label[0] == '@') out.blocks[b].label = l;
    for (const std::string& p : check({out})) problems.push_back(p);
    if (problems.empty())
        for (const std::string& l : waitlessLoops(out))
            problems.push_back(who + (l[0] == '@' ? std::string("a loop") : "the loop at \"" + l + "\"") +
                               " has no Wait: the AI never lets the game go on (put a Wait in it)");
    return problems.empty();
}

namespace {
bool isCmd(const Node& n, uint8_t op) { return n.kind == K::Command && n.op == op; }
// (a command that may be in an Attack or a Build order: not a jump, not the end of the flow)
bool plainCommand(const Node& n) {
    if (n.kind == K::BuildStep) return true;
    if (n.kind != K::Command) return false;
    const CommandInfo* ci = command(n.op);
    if (!ci || ci->endsFlow) return false;
    return std::none_of(ci->params.begin(), ci->params.end(), [](const ParamInfo& p) { return p.type == Param::Block; });
}
bool buildCommand(const Node& n) {
    if (n.kind == K::BuildStep) return true;
    const CommandInfo* ci = n.kind == K::Command ? command(n.op) : nullptr;
    return ci && plainCommand(n) && (std::string_view(ci->group) == "Build and research" || std::string_view(ci->group) == "Defense");
}
// The usual shapes of the game's scripts as the blocks that hold them (each compiles to the same commands).
std::vector<Node> liftShapes(std::vector<Node> in) {
    std::vector<Node> a;
    // (Start town, Build step)
    for (size_t i = 0; i < in.size(); ++i) {
        if (i + 4 < in.size() && isCmd(in[i], 0x02) && in[i].args == std::vector<uint32_t>{1} && isCmd(in[i + 1], 0x03) && isCmd(in[i + 2], 0x23) &&
            isCmd(in[i + 3], 0x22) && in[i + 3].args == std::vector<uint32_t>{0} && isCmd(in[i + 4], 0x02) && in[i + 4].args == std::vector<uint32_t>{1}) {
            a.push_back(makeNode(K::StartTown));
            i += 4;
            continue;
        }
        if (i + 1 < in.size() && isCmd(in[i], 0x06) && isCmd(in[i + 1], 0x0A) && in[i].args.size() == 3 && in[i + 1].args.size() == 2 &&
            in[i].args[0] == in[i + 1].args[0] && in[i].args[1] == in[i + 1].args[1]) {
            Node st = makeNode(K::BuildStep);
            st.args = in[i].args;
            a.push_back(std::move(st));
            ++i;
            continue;
        }
        a.push_back(std::move(in[i]));
    }
    // (Attack: attack_clear, plain commands, attack_prepare, plain commands, attack_do)
    std::vector<Node> b;
    const auto plainHere = [&](size_t j) { return plainCommand(a[j]) && !isCmd(a[j], 0x0B) && !isCmd(a[j], 0x0D) && !isCmd(a[j], 0x0E); };
    for (size_t i = 0; i < a.size(); ++i) {
        if (isCmd(a[i], 0x0B)) {
            size_t j = i + 1;
            while (j < a.size() && plainHere(j)) ++j;
            size_t k = j + 1;
            while (k < a.size() && plainHere(k)) ++k;
            if (j < a.size() && isCmd(a[j], 0x0D) && k < a.size() && isCmd(a[k], 0x0E)) {
                Node at = makeNode(K::Attack);
                for (size_t m = i + 1; m < j; ++m) at.lists[0].push_back(std::move(a[m]));
                for (size_t m = j + 1; m < k; ++m) at.lists[1].push_back(std::move(a[m]));
                b.push_back(std::move(at));
                i = k;
                continue;
            }
        }
        b.push_back(std::move(a[i]));
    }
    // (Build order: 3 or more Build steps in a run of build commands)
    std::vector<Node> c;
    for (size_t i = 0; i < b.size();) {
        size_t j = i, steps = 0;
        while (j < b.size() && buildCommand(b[j])) steps += b[j++].kind == K::BuildStep;
        if (steps >= 3) {
            Node bo = makeNode(K::BuildOrder);
            for (size_t k = i; k < j; ++k) bo.lists[0].push_back(std::move(b[k]));
            c.push_back(std::move(bo));
            i = j;
            continue;
        }
        if (j == i) ++j;
        for (size_t k = i; k < j; ++k) c.push_back(std::move(b[k]));
        i = j;
    }
    return c;
}
}  // namespace

std::vector<Template> templates(const std::vector<Script>& melee) {
    std::vector<Template> out;
    {
        Node par = makeNode(K::Parallel), every = makeNode(K::Every), att = makeNode(K::Attack), add = makeCommand(0x0C);
        every.args = {24 * 90};
        add.args = {6, 0};  // (6 Terran Marines)
        att.lists[0].push_back(add);
        every.lists[0].push_back(att);
        par.lists[0].push_back(every);
        out.push_back({"Attack waves (in parallel, every 90 s)", "", {par}});
    }
    for (const Script& s : melee) {
        const char* race = s.id.size() == 4 ? (s.id[0] == 'T' ? "Terran" : s.id[0] == 'Z' ? "Zerg" : s.id[0] == 'P' ? "Protoss" : nullptr) : nullptr;
        if (!race) continue;
        const Doc d = fromScript(s);
        const std::string from = "the game's melee AI, " + s.id;
        // (the first of a kind in the script)
        auto firstOf = [&](K k) -> const Node* {
            for (const Node& n : d.body)
                if (n.kind == k && (n.lists.empty() || !n.lists[0].empty())) return &n;
            return nullptr;
        };
        if (const Node* bo = firstOf(K::BuildOrder)) out.push_back({std::string(race) + " opening", from, {*bo}});
        if (const Node* at = firstOf(K::Attack)) out.push_back({std::string(race) + " attack wave", from, {*at}});
        // (the first run of `least` or more commands of one kind, in any list: the defense, the army limits)
        std::function<std::vector<Node>(const std::vector<Node>&, const std::function<bool(const Node&)>&, size_t)> runOf =
            [&](const std::vector<Node>& l, const std::function<bool(const Node&)>& is, size_t least) -> std::vector<Node> {
            for (size_t i = 0; i < l.size(); ++i) {
                size_t j = i;
                while (j < l.size() && is(l[j])) ++j;
                if (j - i >= least) return std::vector<Node>(l.begin() + long(i), l.begin() + long(j));
                if (j > i) i = j - 1;
                for (const auto& sub : l[i].lists)
                    if (auto r = runOf(sub, is, least); !r.empty()) return r;
            }
            return {};
        };
        const auto defense = runOf(d.body, [](const Node& n) {
            const CommandInfo* ci = n.kind == K::Command ? command(n.op) : nullptr;
            return ci && (std::string_view(ci->name).rfind("defensebuild", 0) == 0 || std::string_view(ci->name).rfind("defenseuse", 0) == 0);
        }, 2);
        if (!defense.empty()) out.push_back({std::string(race) + " defense", from, defense});
        const auto limits = runOf(d.body, [](const Node& n) { return isCmd(n, 0x4B); }, 4);
        if (!limits.empty()) out.push_back({std::string(race) + " army limits", from, limits});
    }
    // (at the location: run the script with "Run AI script at location")
    auto cmd = [](uint8_t op, std::vector<uint32_t> args = {}) {
        Node n = makeCommand(op);
        if (!args.empty()) n.args = std::move(args);
        return n;
    };
    const Node nuke = cmd(0x59), recall = cmd(0x68), make = cmd(0x6B);
    out.push_back({"Nuke here", "at the location", {make, nuke}});
    out.push_back({"Recall here", "at the location", {recall}});
    out.push_back({"Recall, then nuke here", "at the location", {recall, cmd(0x02, {24 * 2}), make, nuke}});
    {
        Node every = makeNode(K::Every);
        every.args = {24 * 180};
        every.lists[0] = {make, nuke};
        out.push_back({"Keep nuking here (every 3 minutes)", "at the location", {every}});
    }
    out.push_back({"Harass here", "at the location", {cmd(0x5A)}});
    out.push_back({"Defend here", "at the location", {cmd(0x2A)}});
    out.push_back({"Disruption Web here", "at the location", {cmd(0x67)}});
    return out;
}

bool usesLocation(const std::vector<Node>& nodes) {
    for (const Node& n : nodes) {
        if (n.kind == K::Command)
            if (const CommandInfo* ci = command(n.op); ci && ci->location) return true;
        for (const auto& l : n.lists)
            if (usesLocation(l)) return true;
    }
    return false;
}

Doc fromScript(const Script& s) {
    Doc d;
    d.id = s.id, d.name = s.name, d.flags = s.flags;
    for (size_t b = 0; b < s.blocks.size(); ++b) {
        if (b > 0) {
            Node l = makeNode(K::Label);
            l.text = s.blocks[b].label;
            d.body.push_back(std::move(l));
        }
        for (const Command& c : s.blocks[b].commands) {
            Node n;
            n.kind = K::Command, n.op = c.op, n.args = c.args, n.text = c.text;
            if (const CommandInfo* ci = command(c.op))
                for (size_t k = 0; k < ci->params.size() && k < c.args.size(); ++k)
                    if (ci->params[k].type == Param::Block) {
                        n.labels.push_back(c.args[k] < s.blocks.size() ? s.blocks[c.args[k]].label : std::string());
                        n.args[k] = 0;
                    }
            d.body.push_back(std::move(n));
        }
    }
    // (a jump to the start: the start needs a label too)
    bool toStart = false;
    for (const Node& n : d.body)
        for (const std::string& l : n.labels) toStart = toStart || (!s.blocks.empty() && l == s.blocks[0].label);
    if (toStart) {
        Node l = makeNode(K::Label);
        l.text = s.blocks[0].label;
        d.body.insert(d.body.begin(), std::move(l));
    }
    d.body = liftShapes(std::move(d.body));
    return d;
}

// --- The file -----------------------------------------------------------------------------------------------

namespace {
std::string nodeJson(const Node& n, int depth);
std::string listJson(const std::vector<Node>& l, int depth) {
    if (l.empty()) return "[]";
    std::string o = "[\n";
    for (size_t i = 0; i < l.size(); ++i) o += std::string(size_t(depth + 1) * 2, ' ') + nodeJson(l[i], depth + 1) + (i + 1 < l.size() ? ",\n" : "\n");
    return o + std::string(size_t(depth) * 2, ' ') + "]";
}
std::string nodeJson(const Node& n, int depth) {
    std::string o = "{\"k\": " + quote(kindInfo(n.kind).key);
    if (n.kind == K::Command || n.kind == K::If) {
        const CommandInfo* ci = command(n.op);
        o += ", \"op\": " + quote(ci ? ci->name : std::to_string(n.op));
    }
    if (!n.args.empty()) {
        o += ", \"args\": [";
        for (size_t i = 0; i < n.args.size(); ++i) o += (i ? ", " : "") + std::to_string(n.args[i]);
        o += "]";
    }
    if (!n.labels.empty()) {
        o += ", \"to\": [";
        for (size_t i = 0; i < n.labels.size(); ++i) o += (i ? ", " : "") + quote(n.labels[i]);
        o += "]";
    }
    if (!n.text.empty()) o += ", \"text\": " + quote(n.text);
    if (!n.enabled) o += ", \"off\": true";
    if (!n.lists.empty()) {
        o += ", \"lists\": [";
        for (size_t i = 0; i < n.lists.size(); ++i) o += (i ? ", " : "") + listJson(n.lists[i], depth);
        o += "]";
    }
    return o + "}";
}
bool nodeFrom(const Json& j, Node& n, std::string& err) {
    const std::string k = j.str("k");
    const KindInfo* ki = nullptr;
    for (const KindInfo& i : kinds())
        if (k == i.key) ki = &i;
    if (!ki) return err = "unknown block kind \"" + k + "\"", false;
    n = {};
    n.kind = ki->kind;
    if (n.kind == K::Command || n.kind == K::If) {
        const std::string op = j.str("op");
        const CommandInfo* ci = commandByName(op);
        if (!ci) return err = "unknown command \"" + op + "\"", false;
        n.op = ci->op;
    }
    if (const Json* a = j.get("args"))
        for (const Json& v : a->items) n.args.push_back(v.n < 0 ? 0u : uint32_t(v.n));
    if (const Json* t = j.get("to"))
        for (const Json& v : t->items) n.labels.push_back(v.s);
    n.text = j.str("text");
    n.enabled = !j.boolean("off", false);
    if (const Json* ls = j.get("lists"))
        for (const Json& l : ls->items) {
            n.lists.emplace_back();
            for (const Json& c : l.items) {
                Node child;
                if (!nodeFrom(c, child, err)) return false;
                n.lists.back().push_back(std::move(child));
            }
        }
    n.lists.resize(std::max(n.lists.size(), ki->lists.size()));
    // (the values a command has: as many as its parameters)
    const size_t want = n.kind == K::Command ? (command(n.op) ? command(n.op)->params.size() : 0)
                        : n.kind == K::If    ? conditionParams(n.op).size()
                        : n.kind == K::Every ? 1
                        : n.kind == K::BuildStep ? 3
                                             : 0;
    n.args.resize(want, 0);
    if (n.kind == K::Command) {
        size_t blocks = 0;
        for (const ParamInfo& p : command(n.op)->params) blocks += p.type == Param::Block;
        n.labels.resize(blocks);
    }
    return true;
}
}  // namespace

std::string Project::text() const {
    std::string o = "{\n  \"version\": " + std::to_string(kVersion) + ",\n  \"keep\": " + quote(keepKey(keep)) + ",\n  \"scripts\": [";
    for (size_t i = 0; i < scripts.size(); ++i) {
        const Doc& d = scripts[i];
        o += std::string(i ? "," : "") + "\n    {\"id\": " + quote(d.id) + ", \"name\": " + quote(d.name) + ", \"flags\": " + std::to_string(d.flags) +
             ", \"body\": " + listJson(d.body, 2) + "}";
    }
    return o + (scripts.empty() ? "]\n}\n" : "\n  ]\n}\n");
}

bool Project::fromText(const std::string& text, std::string& error) {
    JsonParser p{text};
    const Json j = p.value();
    if (!p.ok || j.type != Json::Type::Object) return error = "aiscripts.json is not valid", false;
    if (j.integer("version", 1) > kVersion) return error = "aiscripts.json is from a newer version of StarDraft", false;
    Project out;
    if (j.get("keepGame")) out.keep = j.boolean("keepGame", true) ? Keep::Auto : Keep::None;  // (the first files: kept or left out)
    for (Keep k : {Keep::Auto, Keep::Used, Keep::Melee, Keep::Actions, Keep::None})
        if (j.str("keep") == keepKey(k)) out.keep = k;  // ("all": Auto)
    if (const Json* ss = j.get("scripts"))
        for (const Json& s : ss->items) {
            Doc d;
            d.id = s.str("id"), d.name = s.str("name"), d.flags = uint32_t(std::max(0, s.integer("flags", 0)));
            if (const Json* b = s.get("body"))
                for (const Json& c : b->items) {
                    Node n;
                    if (!nodeFrom(c, n, error)) return error = "aiscripts.json: " + d.id + ": " + error, false;
                    d.body.push_back(std::move(n));
                }
            out.scripts.push_back(std::move(d));
        }
    *this = std::move(out);
    return true;
}

bool Project::load(const std::filesystem::path& file, std::string& error) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return *this = {}, true;
    std::ifstream f(file, std::ios::binary);
    if (!f) return error = "cannot read aiscripts.json", false;
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return fromText(text, error);
}
bool Project::save(const std::filesystem::path& file, std::string& error) const { return writeFile(file, text(), error); }

const char* keepKey(Keep k) {
    switch (k) {
    case Keep::Auto: return "auto";
    case Keep::Used: return "used";
    case Keep::All: return "all";
    case Keep::Melee: return "melee";
    case Keep::Actions: return "actions";
    case Keep::None: return "none";
    }
    return "all";
}
const std::vector<std::string>& actionScriptIds() {
    static const std::vector<std::string> ids = {
        "Suic", "SuiR", "Rscu", "+Vi0", "+Vi1", "+Vi2", "+Vi3", "+Vi4", "+Vi5", "+Vi6", "+Vi7", "-Vi0", "-Vi1", "-Vi2", "-Vi3", "-Vi4", "-Vi5",
        "-Vi6", "-Vi7", "MvTe", "ClrC", "Enmy", "Ally", "VluA", "EnBk", "StTg", "StPt", "EnTr", "ExTr", "NuHe", "HaHe", "JYDg", "DWHe", "ReHe"};
    return ids;
}
const std::vector<std::string>& meleeScriptIds() {
    static const std::vector<std::string> ids = {"TMCu", "ZMCu", "PMCu", "TMCx", "ZMCx", "PMCx"};
    return ids;
}
namespace {
// (the names of the scripts above, in their order, as the triggers' Run AI script has them)
const std::vector<std::string>& actionScriptNames() {
    static const std::vector<std::string> n = {
        "Send All Units on Strategic Suicide Missions", "Send All Units on Random Suicide Missions", "Switch Computer Player to Rescue Passive",
        "Turn ON Shared Vision for Player 1", "Turn ON Shared Vision for Player 2", "Turn ON Shared Vision for Player 3", "Turn ON Shared Vision for Player 4",
        "Turn ON Shared Vision for Player 5", "Turn ON Shared Vision for Player 6", "Turn ON Shared Vision for Player 7", "Turn ON Shared Vision for Player 8",
        "Turn OFF Shared Vision for Player 1", "Turn OFF Shared Vision for Player 2", "Turn OFF Shared Vision for Player 3", "Turn OFF Shared Vision for Player 4",
        "Turn OFF Shared Vision for Player 5", "Turn OFF Shared Vision for Player 6", "Turn OFF Shared Vision for Player 7", "Turn OFF Shared Vision for Player 8",
        "Move Dark Templars to Region", "Clear Previous Combat Data", "Set Player to Enemy", "Set Player to Ally", "Value This Area Higher", "Enter Closest Bunker",
        "Set Generic Command Target", "Make These Units Patrol", "Enter Transport", "Exit Transport", "AI Nuke Here", "AI Harass Here",
        "Set Unit Order To: Junk Yard Dog", "Disruption Web Here", "Recall Here"};
    return n;
}
const std::vector<std::string>& meleeScriptNames() {
    static const std::vector<std::string> n = {"Terran Custom Level",           "Zerg Custom Level",           "Protoss Custom Level",
                                               "Terran Expansion Custom Level", "Zerg Expansion Custom Level", "Protoss Expansion Custom Level"};
    return n;
}
}  // namespace

std::string gameScriptId(const std::string& name) {
    for (const auto& [names, ids] : {std::pair{&actionScriptNames(), &actionScriptIds()}, std::pair{&meleeScriptNames(), &meleeScriptIds()}})
        for (size_t i = 0; i < names->size() && i < ids->size(); ++i)
            if ((*names)[i] == name) return (*ids)[i];
    return name;
}

bool isRoomProblem(const std::string& p) { return p.find("too large") != std::string::npos; }

bool keepsGameScript(Keep k, const std::string& id) {
    auto in = [&](const std::vector<std::string>& l) { return std::find(l.begin(), l.end(), id) != l.end(); };
    if (k == Keep::Melee && (in(actionScriptNames()) || in(meleeScriptNames()))) return true;
    if (k == Keep::Actions && in(actionScriptNames())) return true;
    switch (k) {
    case Keep::Auto:
    case Keep::Used:
    case Keep::All: return true;
    case Keep::Melee: return in(actionScriptIds()) || in(meleeScriptIds());
    case Keep::Actions: return in(actionScriptIds());
    case Keep::None: return false;
    }
    return true;
}

namespace {
// The base file and the scripts that go in the file: the project's, after the game's that it keeps (when it does not
// keep them all: decoded from the game's file, so that they move to new places).
size_t limitOf(const Bytes& game) { return game.empty() ? 0 : game.size() + kGameBufferExtra; }

void assemble(const Project& p, const Bytes& game, Bytes& base, std::vector<Script>& scripts, std::vector<std::string>& problems) {
    base.clear();
    scripts.clear();
    std::vector<Script> mine;
    for (const Doc& d : p.scripts) {
        Script s;
        compile(d, s, problems);
        mine.push_back(std::move(s));
    }
    const bool automatic = p.keep == Keep::Auto || p.keep == Keep::All;
    auto mineHas = [&](const std::string& id) { return std::any_of(p.scripts.begin(), p.scripts.end(), [&](const Doc& d) { return d.id == id; }); };
    auto inList = [](const std::vector<std::string>& l, const std::string& id) { return std::find(l.begin(), l.end(), id) != l.end(); };
    if (p.keep != Keep::None && !game.empty()) {
        // (the game's file read once: its entries and its scripts as decoded (each edit checks the project again))
        struct Cache {
            size_t key = 0;
            std::vector<Entry> entries;
            std::map<std::string, Script> scripts;
            std::map<std::string, std::string> errors;
        };
        static std::mutex lock;
        static Cache cache;
        std::lock_guard<std::mutex> hold(lock);
        const size_t key = std::hash<std::string_view>{}(std::string_view(reinterpret_cast<const char*>(game.data()), game.size())) ^ game.size();
        if (cache.key != key || cache.entries.empty()) {
            cache = Cache{};
            cache.key = key;
            cache.entries = readEntries(game);
            for (const Entry& e : cache.entries) {
                if (!e.offset) continue;
                Script s;
                std::string err;
                if (decode(game, e, s, err)) cache.scripts[e.id] = std::move(s);
                else cache.errors[e.id] = err;
            }
        }
        // (the game scripts to keep, in order: those that the triggers run first. An entry with no offset has its code
        // in bwscript.bin (Brood War): it is kept as its header entry only)
        std::vector<Entry> pick;
        for (int pass = 0; pass < (automatic ? 4 : 1); ++pass)
            for (const Entry& e : cache.entries) {
                if (mineHas(e.id)) continue;
                const bool used = inList(p.used, e.id), action = inList(actionScriptIds(), e.id), melee = inList(meleeScriptIds(), e.id);
                const bool take = !automatic ? (p.keep == Keep::Used ? used : keepsGameScript(p.keep, e.id))
                                  : pass == 0 ? used
                                  : pass == 1 ? action && !used
                                  : pass == 2 ? melee && !used
                                              : !used && !action && !melee;
                if (take) pick.push_back(e);
            }
        // (automatic: the triggers' scripts always; the others while they fit with the project's. The file: 4 bytes,
        // the code, 16 bytes a script, 4 bytes)
        size_t code = 4, count = mine.size(), usedCount = 0;
        for (const Script& s : mine) code += codeSize(s);
        for (const Entry& e : pick) usedCount += inList(p.used, e.id);
        const size_t limit = limitOf(game);
        std::vector<Entry> headerOnly;
        for (size_t i = 0; i < pick.size(); ++i) {
            const Entry& e = pick[i];
            const Script* s = nullptr;
            if (e.offset) {
                if (const auto it = cache.scripts.find(e.id); it != cache.scripts.end()) s = &it->second;
                else {
                    problems.push_back(e.id + ": the game's script does not read: " + cache.errors[e.id]);
                    continue;
                }
            }
            const size_t c = s ? codeSize(*s) : 0;
            if (automatic && i >= usedCount && (code + c > 0x10000 || code + c + 16 * (count + 1) + 4 > limit)) continue;
            code += c, ++count;
            if (s) scripts.push_back(*s);
            else headerOnly.push_back(e);
        }
        // (the base: no code, a header with the Brood War entries as they are)
        if (!headerOnly.empty()) {
            auto put = [&](uint32_t v) {
                for (int b = 0; b < 4; ++b) base.push_back(uint8_t(v >> (8 * b)));
            };
            put(4);
            for (const Entry& e : headerOnly) {
                uint32_t id = 0;
                for (size_t b = 0; b < 4 && b < e.id.size(); ++b) id |= uint32_t(uint8_t(e.id[b])) << (8 * b);
                put(id), put(0), put(e.nameString), put(e.flags);
            }
            put(0);
        }
    }
    for (Script& s : mine) scripts.push_back(std::move(s));
}
}  // namespace

size_t projectSpaceLeft(const Project& p, const Bytes& game) {
    Bytes base;
    std::vector<Script> scripts;
    std::vector<std::string> problems;
    Project q = p;
    if (q.keep == Keep::Auto || q.keep == Keep::All) q.keep = Keep::Used;  // (automatic: the others fill what is left)
    assemble(q, game, base, scripts, problems);
    return spaceLeft(base, scripts, limitOf(game));
}

std::vector<std::string> checkProject(const Project& p, const Bytes& game) {
    std::vector<std::string> problems;
    std::vector<Script> scripts;
    Bytes base;
    assemble(p, game, base, scripts, problems);
    // (ids: a compile checks one script; two with one id, here)
    std::set<std::string> ids;
    for (const Doc& d : p.scripts)
        if (d.id.size() == 4 && !ids.insert(d.id).second) problems.push_back(d.id + ": two scripts have this id");
    if (problems.empty()) {
        Bytes out;
        std::string err;
        if (!build(base, scripts, out, err, limitOf(game))) problems.push_back(err);
    }
    return problems;
}

bool buildProject(const Project& p, const Bytes& game, Bytes& out, std::string& err) {
    std::vector<std::string> problems;
    std::vector<Script> scripts;
    Bytes base;
    assemble(p, game, base, scripts, problems);
    if (!problems.empty()) return err = problems.front(), false;
    return build(base, scripts, out, err, limitOf(game));
}

}  // namespace stardraft::aiscript
