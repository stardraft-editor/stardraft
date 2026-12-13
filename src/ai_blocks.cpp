#include "stardraft/ai_blocks.h"

#include <algorithm>
#include <fstream>
#include <functional>
#include <map>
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
        {K::Attack, "attack", "Attack", "Attack with", {"Units"},
         "Clear the attack group, add the units in it (Add to the attack), train and gather them, then attack."},
        {K::StartTown, "starttown", "Start town", "Start town", {},
         "The usual start of a town script: wait 1, start_town, defaultbuild_off, default_min 0, wait 1."},
        {K::Label, "label", "Label", "Label {name}", {}, "A name for the place. The jump commands (Go to, Run and come back, ...) go to it."},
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
    return n;
}
std::vector<ParamInfo> nodeParams(const Node& n) {
    switch (n.kind) {
    case K::Command:
        if (const CommandInfo* ci = command(n.op)) return ci->params;
        return {};
    case K::If: return conditionParams(n.op);
    case K::Every: return {{Param::Frames, "time"}};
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
            cmd(0x0E, {});
            break;
        case K::StartTown:
            cmd(0x02, {1}), cmd(0x03, {}), cmd(0x23, {}), cmd(0x22, {0}), cmd(0x02, {1});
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
        if (n.kind == K::Attack && !n.lists.empty() && hasWait(n.lists[0])) return true;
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
    return problems.empty();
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
    std::string o = "{\n  \"version\": " + std::to_string(kVersion) + ",\n  \"keepGame\": " + (keepGame ? "true" : "false") + ",\n  \"scripts\": [";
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
    out.keepGame = j.boolean("keepGame", true);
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

std::vector<std::string> checkProject(const Project& p, const Bytes& game) {
    std::vector<std::string> problems;
    std::vector<Script> scripts;
    for (const Doc& d : p.scripts) {
        Script s;
        compile(d, s, problems);
        scripts.push_back(std::move(s));
    }
    // (ids: a compile checks one script; two with one id, here)
    std::set<std::string> ids;
    for (const Doc& d : p.scripts)
        if (d.id.size() == 4 && !ids.insert(d.id).second) problems.push_back(d.id + ": two scripts have this id");
    if (problems.empty()) {
        Bytes out;
        std::string err;
        if (!build(p.keepGame ? game : Bytes{}, scripts, out, err, game.empty() ? 0 : game.size() + kGameBufferExtra)) problems.push_back(err);
    }
    return problems;
}

bool buildProject(const Project& p, const Bytes& game, Bytes& out, std::string& err) {
    std::vector<std::string> problems;
    std::vector<Script> scripts;
    for (const Doc& d : p.scripts) {
        Script s;
        compile(d, s, problems);
        scripts.push_back(std::move(s));
    }
    if (!problems.empty()) return err = problems.front(), false;
    return build(p.keepGame ? game : Bytes{}, scripts, out, err, game.empty() ? 0 : game.size() + kGameBufferExtra);
}

}  // namespace stardraft::aiscript
