#include "stardraft/dat_checks.h"

#include <algorithm>
#include <set>
#include <tuple>

#include "byteio.h"
#include "stardraft/dat_edit.h"
#include "stardraft/game_data.h"
#include "stardraft/iscript.h"
#include "stardraft/sprites.h"
#include "tbl.h"

namespace stardraft {

namespace {

// The animations of a script that the checks name (iscript::animations()).
enum Anim { Init = 0, Death = 1, GndAttkInit = 2, AirAttkInit = 3, GndAttkRpt = 5, AirAttkRpt = 6, CastSpell = 7, GndAttkToIdle = 8, AirAttkToIdle = 9, Walking = 11, WalkingToIdle = 12, AlmostBuilt = 15, Built = 16, IsWorking = 19, WorkingToIdle = 20 };

// The commands of a script (disassembleIscript has their names).
enum Op : uint8_t {
    playfram = 0x00, wait = 0x05, waitrand = 0x06, go = 0x07, imgol = 0x08, imgul = 0x09, imgolorig = 0x0A, switchul = 0x0B, imgoluselo = 0x0D,
    imguluselo = 0x0E, sprol = 0x0F, highsprol = 0x10, lowsprul = 0x11, spruluselo = 0x13, sprul = 0x14, sproluselo = 0x15, end = 0x16,
    domissiledmg = 0x1B, attackmelee = 0x1C, turnccwise = 0x1F, turncwise = 0x20, turn1cwise = 0x21, turnrand = 0x22, sigorder = 0x24,
    attackwith = 0x25, attack = 0x26, castspell = 0x27, useweapon = 0x28, move = 0x29, nobrkcodestart = 0x2E, ignorerest = 0x30,
    attkshiftproj = 0x31, setfldirect = 0x34, ret = 0x36, setflspeed = 0x37, creategasoverlays = 0x38, imgulnextid = 0x3D, grdsprol = 0x42,
};

// The commands that change the unit that the script runs for: with no unit, the game reads a unit at address 0.
bool needsUnit(uint8_t op) {
    switch (op) {
    case domissiledmg: case attackmelee: case turnccwise: case turncwise: case turn1cwise: case turnrand: case sigorder: case attackwith: case attack:
    case castspell: case useweapon: case move: case nobrkcodestart: case attkshiftproj: case setfldirect: case setflspeed: return true;
    default: return false;
    }
}
bool bulletCommand(uint8_t op) { return op == sigorder || op == domissiledmg; }

// The overlay fields of images.dat, in the order that a script counts them.
const char* const kOverlays[] = {"Attack Overlay", "Damage Overlay", "Special Overlay", "Landing Dust Overlay", "Lift-Off Overlay", "Shield Overlay"};

constexpr int Special = 2;  // (of kOverlays)
constexpr int kNoWeapon = 130, kStartLocation = 214;
const char* const kCreated = "the unit is created";
constexpr int kAttackOrder = 10, kSpellcaster = 0x200000, kIscriptControl = 2;

}  // namespace

bool DatChecks::load(const GameData& data, std::string& error) {
    Bytes file, images, names;
    if (!data.readFile("scripts\\iscript.bin", file, error) || !data.readFile("arr\\images.tbl", names, error)) return false;
    scripts_.clear(), code_.clear(), frames_.clear();
    if (file.size() < 2) return error = "iscript.bin is damaged", false;
    for (size_t p = readU16(file, 0); p + 4 <= file.size() && readU16(file, p) != 0xFFFF; p += 4) {
        const int id = readU16(file, p);
        const size_t head = readU16(file, p + 2);
        if (scripts_.count(id) || head + 8 > file.size()) continue;
        Starts& starts = scripts_[id];
        for (int k = 0; k < iscript::typeCount(file[head + 4]) && head + 10 + 2 * size_t(k) <= file.size(); ++k)
            if (const size_t at = readU16(file, head + 8 + 2 * size_t(k))) starts[k] = at;
    }
    for (const auto& [id, starts] : scripts_)
        for (const auto& [anim, at] : starts) {
            if (code_.count(at)) continue;
            for (const IscriptLine& l : disassembleIscript(file, at, 100000)) {
                if (l.op.empty()) continue;  // (a label)
                Command c;
                c.op = l.opcode;
                for (const IscriptArg& a : l.argv) {
                    if (a.ref == "label") c.jump = a.value;
                    c.args.push_back(a.value);
                }
                if (c.op != go && c.op != end && c.op != ret && c.op != ignorerest) c.next = l.offset + l.size;
                code_[l.offset] = std::move(c);
            }
        }
    // The frames of each graphic (a GRP starts with their number). Remastered keeps an image's graphic whatever GRP File says.
    DatTable t;
    if (!t.load(data, *DatSchema::find("images"), error)) return false;
    const TblStrings paths = parseTbl(names);
    const DatField* grp = t.field("GRP File");
    std::map<uint32_t, int> count;
    for (int i = 0; grp && i < t.schema().entries; ++i) {
        const uint32_t n = t.value(*grp, i);
        auto [it, fresh] = count.try_emplace(n, 0);
        Bytes b;
        std::string none;
        if (fresh && n && n <= paths.strings.size() && data.readFile("unit\\" + paths.strings[n - 1], b, none) && b.size() >= 2) it->second = readU16(b, 0);
        frames_.push_back(it->second);
    }
    return true;
}

uint64_t DatCheckTables::changes() const {
    static const std::pair<const DatTable* DatCheckTables::*, std::vector<const char*>> used[] = {
        {&DatCheckTables::units, {"Graphics", "Subunit 1", "Special Ability Flags", "Ground Weapon", "Air Weapon", "Attack Unit"}},
        {&DatCheckTables::weapons, {"Graphics"}},
        {&DatCheckTables::flingy, {"Sprite", "Movement Control"}},
        {&DatCheckTables::sprites, {"Image File"}},
        {&DatCheckTables::images, {"Iscript ID", "Use Full Iscript", "Draw Function"}},
    };
    uint64_t hash = 14695981039346656037ull;
    bool any = false;
    int place = 0;
    for (const auto& [table, fields] : used)
        for (const char* name : fields) {
            const DatTable* d = this->*table;
            const DatField* f = d->field(name);
            for (int i = 0; f && i < d->schema().entries; ++i, ++place)
                if (f->covers(i) && d->changed(*f, i)) any = true, hash = ((hash ^ uint64_t(place)) * 1099511628211ull ^ d->value(*f, i)) * 1099511628211ull;
        }
    return any ? std::max<uint64_t>(hash, 1) : 0;
}

size_t DatChecks::start(int script, int anim) const {
    const auto s = scripts_.find(script);
    if (s == scripts_.end()) return 0;
    const auto a = s->second.find(anim);
    return a == s->second.end() ? 0 : a->second;
}

// One run over the tables.
struct DatCheckRun {
    using Place = DatProblem::Place;
    const DatChecks& c;
    const DatCheckTables& t;
    const bool all;
    std::vector<DatProblem> out;

    // Who runs a script. A unit's image is made before the unit is there. A bullet and a sprite run their first tick for
    // the unit that makes them, and later for none.
    enum class Role { Unit, Bullet, Sprite };
    // An image that runs its script, and the sprite it is of (-1: a unit's or a bullet's own).
    struct Step {
        int image = 0, sprite = -1;
        bool overlay = false;  // an image over or under the sprite's main one
    };
    enum class Kind { NeedsUnit, Overlay, Ends, Switch, Frames, Draw };
    struct Found {
        Kind kind;
        std::vector<Step> steps;  // each one made the next one
        int image() const { return steps.back().image; }
        bool inSprite() const { return std::any_of(steps.begin(), steps.end(), [](const Step& s) { return s.sprite >= 0; }); }
    };

    int value(const DatTable* d, const char* field, int entry) const {
        const DatField* f = d->field(field);
        return f && f->covers(entry) ? int(d->value(*f, entry)) : -1;
    }
    int stock(const DatTable* d, const char* field, int entry) const {
        const DatField* f = d->field(field);
        return f && f->covers(entry) ? int(d->stock(*f, entry)) : -1;
    }
    int script(int image) const { return value(t.images, "Iscript ID", image); }
    size_t start(int image, int anim) const { return c.start(script(image), anim); }
    bool full(int image) const { return value(t.images, "Use Full Iscript", image) != 0; }

    // Draw functions 2, 4, 5 and 7 (the cloak) read the unit, and 11 reads its health. A bullet can have 2 and 5.
    static bool drawable(int function, Role role) {
        if (function == 11) return false;
        if (role != Role::Unit && (function == 4 || function == 7)) return false;
        return role != Role::Sprite || (function != 2 && function != 5);
    }

    // --- What a script runs ---
    struct Walk {
        std::vector<Found> found;
        std::set<int> overlays;  // the images made over and under the main one
        std::set<int> ends;      // of those, the ones that go away by themselves
        std::set<std::tuple<int, int, int, int>> done;
    };
    // `ticks`: how long the sprite is there (2: more).
    void walk(Walk& w, std::vector<Step>& steps, int anim, Role role, int ticks) const {
        const int image = steps.back().image;
        const bool overlay = steps.back().overlay;
        if (image < 0 || image >= int(c.frames_.size()) || !w.done.insert({image * 2 + overlay, anim, int(role), ticks}).second) return;
        auto add = [&](Kind k) {
            if (std::none_of(w.found.begin(), w.found.end(), [&](const Found& o) { return o.kind == k && o.image() == image; })) w.found.push_back({k, steps});
        };
        if (anim == Init && !drawable(value(t.images, "Draw Function", image), role)) add(Kind::Draw);
        auto child = [&](int id, int now) {
            if (role == Role::Unit && id >= 0 && id < int(c.frames_.size())) w.overlays.insert(id);
            steps.push_back({id, -1, true});
            walk(w, steps, Init, role, now);
            steps.pop_back();
        };
        auto sprite = [&](int id, int now) {
            const int main = value(t.sprites, "Image File", id);
            if (main < 0) return;
            steps.push_back({main, id, false});
            walk(w, steps, Init, Role::Sprite, (role == Role::Unit ? now > 1 : now == 0) ? 0 : 1);
            steps.pop_back();
        };
        const int frames = c.frames_[size_t(image)];
        std::set<std::pair<size_t, int>> seen;
        std::vector<std::pair<size_t, int>> todo{{start(image, anim), ticks}};
        while (!todo.empty()) {
            const auto [at, now] = todo.back();
            todo.pop_back();
            const auto it = c.code_.find(at);
            if (it == c.code_.end() || !seen.insert({at, now}).second) continue;
            const DatChecks::Command& x = it->second;
            const auto arg = [&](size_t i) { return i < x.args.size() ? x.args[i] : 0; };
            // (the game's images keep their overlay files: Remastered does not take a changed one)
            const auto file = [&](int i) { if (i >= 0 && i < 6 && !stock(t.images, kOverlays[i], image)) add(Kind::Overlay); };
            const bool unit = role == Role::Unit ? now > (bulletCommand(x.op) ? 1 : 0) : now == 0;
            if (needsUnit(x.op) && !unit && !(role == Role::Bullet && bulletCommand(x.op))) add(Kind::NeedsUnit);
            int then = now;
            switch (x.op) {
            case playfram: if (frames && arg(0) >= frames) add(Kind::Frames); break;
            case wait: case waitrand: then = std::min(2, now + arg(0)); break;
            case ignorerest: then = 2; break;
            case end:
                if (overlay) w.ends.insert(image);
                else if (steps.size() == 1 && anim != Death) add(Kind::Ends);
                break;
            case switchul: if (overlay) add(Kind::Switch); break;
            case imgol: case imgul: child(arg(0), now); break;
            case imgolorig: file(2), child(arg(0), now); break;
            case imgoluselo: case imguluselo: file(arg(1)), child(arg(0), now); break;
            case imgulnextid: child(image + 1, now); break;
            case creategasoverlays: file(2); break;
            case sproluselo: file(arg(1)), sprite(arg(0), now); break;
            case sprol: case highsprol: case lowsprul: case spruluselo: case sprul: case grdsprol: sprite(arg(0), now); break;
            default: break;
            }
            if (x.jump >= 0) todo.push_back({size_t(x.jump), then});
            if (x.next) todo.push_back({x.next, then});
        }
    }

    // --- The problems ---
    bool changed(const Place& p) const {
        for (const DatTable* d : {t.units, t.weapons, t.flingy, t.sprites, t.images})
            if (d->schema().name == p.dat)
                if (const DatField* f = d->field(p.field); f && f->covers(p.entry)) return d->changed(*f, p.entry);
        return false;
    }
    void add(bool crash, const Place& owner, std::vector<Place> places, std::string text) {
        if (!all) std::erase_if(places, [&](const Place& p) { return !changed(p); });
        std::vector<Place> once;
        for (Place& p : places)
            if (std::find(once.begin(), once.end(), p) == once.end()) once.push_back(std::move(p));
        if (once.empty()) return;
        for (const DatProblem& o : out)
            if (o.owner == owner && (o.crash || !crash) && (o.crash || o.text == text)) return;  // (a crash is the one problem of its unit)
        if (crash) std::erase_if(out, [&](const DatProblem& o) { return o.owner == owner; });
        out.push_back({crash, owner, std::move(once), std::move(text)});
    }
    // The values between a unit (a weapon) and its image, from the image on. `more` comes first.
    struct Chain {
        Place owner;
        int flingy, sprite, image;
    };
    Chain chainOf(const DatTable* d, int entry) const {
        Chain h{{d->schema().name, entry, "Graphics"}, value(d, "Graphics", entry), -1, -1};
        h.sprite = value(t.flingy, "Sprite", h.flingy);
        h.image = value(t.sprites, "Image File", h.sprite);
        return h;
    }
    std::vector<Place> places(const Chain& h, std::vector<Place> more, const std::vector<Step>& steps) const {
        for (size_t i = steps.size(); i-- > 0;) {
            more.push_back({"images", steps[i].image, "Iscript ID"});
            if (steps[i].sprite >= 0) more.push_back({"sprites", steps[i].sprite, "Image File"});
        }
        more.push_back({"sprites", h.sprite, "Image File"});
        more.push_back({"flingy", h.flingy, "Sprite"});
        more.push_back(h.owner);
        return more;
    }

    static std::string crash(const std::string& when, const std::string& why) { return "The game crashes when " + when + ". " + why; }

    // What a walk found. `when`: "the unit is created"; `who`: "units".
    void report(const Chain& h, const Walk& w, const std::string& when, const char* who, const std::vector<Place>& more = {}) {
        const bool created = when == kCreated;
        for (const Found& f : w.found) {
            const std::string image = "image " + std::to_string(f.image());
            std::string why;
            switch (f.kind) {
            case Kind::Frames: continue;
            case Kind::Draw: {
                const int function = value(t.images, "Draw Function", f.image());
                why = function == 11 ? "Draw function 11 is only for health bars." : "Draw function " + std::to_string(function) + " of " + image + " needs a unit.";
                break;
            }
            case Kind::NeedsUnit:
                why = f.inSprite() ? "The script of sprite " + std::to_string(spriteOf(f)) + " needs a unit." : std::string("Its script is not made for ") + who + ".";
                break;
            case Kind::Overlay: why = "The script needs an overlay file that " + image + " does not have."; break;
            case Kind::Ends: why = "Its script removes the image."; break;
            case Kind::Switch: why = "The script of " + image + " is not made for overlays."; break;
            }
            add(true, h.owner, f.kind == Kind::Draw ? drawPlaces(h, f) : places(h, more, f.steps), crash(f.kind == Kind::Ends && created ? "the animation of the unit ends" : when, why));
        }
        for (const Found& f : w.found)
            if (f.kind == Kind::Frames)
                return add(false, h.owner, places(h, more, f.steps), "Image " + std::to_string(f.image()) + " is invisible at times. Its script uses frames that the image does not have.");
    }
    std::vector<Place> drawPlaces(const Chain& h, const Found& f) const {
        std::vector<Place> p = places(h, {{"images", f.image(), "Draw Function"}}, f.steps);
        std::erase(p, Place{"images", f.image(), "Iscript ID"});  // (the image's own script does not matter)
        return p;
    }
    static int spriteOf(const Found& f) {
        for (auto s = f.steps.rbegin(); s != f.steps.rend(); ++s)
            if (s->sprite >= 0) return s->sprite;
        return -1;
    }

    // Has the script the `move` command in its walking animation?
    bool moves(int script) const {
        std::set<size_t> seen;
        std::vector<size_t> todo{c.start(script, Walking)};
        while (!todo.empty()) {
            const size_t at = todo.back();
            todo.pop_back();
            const auto it = c.code_.find(at);
            if (it == c.code_.end() || !seen.insert(at).second) continue;
            if (it->second.op == move) return true;
            if (it->second.jump >= 0) todo.push_back(size_t(it->second.jump));
            if (it->second.next) todo.push_back(it->second.next);
        }
        return false;
    }

    void unit(int u) {
        const Chain h = chainOf(t.units, u);
        if (h.image < 0) return;
        const std::vector<Step> main{{h.image}};
        Walk init;
        std::vector<Step> steps = main;
        walk(init, steps, Init, Role::Unit, 0);
        report(h, init, kCreated, "units");

        const int sub = value(t.units, "Subunit 1", u);
        if (sub >= 0 && sub < t.units->schema().entries && !stock(t.images, kOverlays[Special], h.image))
            add(true, h.owner, places(h, {{"units", u, "Subunit 1"}}, main),
                crash(kCreated, "Subunits need a Special Overlay file, and image " + std::to_string(h.image) + " has none."));

        // The animations that the game plays on each of the unit's images.
        const uint32_t flags = uint32_t(value(t.units, "Special Ability Flags", u));
        const bool building = flags & 1, caster = flags & kSpellcaster;
        const int ground = value(t.units, "Ground Weapon", u), air = value(t.units, "Air Weapon", u);
        struct Play { int anim; const char* when; const char* by; };  // (`by`: the field of units.dat that turns it on)
        std::vector<Play> plays{{Death, "the unit dies", nullptr}};
        if (building) for (int a : {AlmostBuilt, Built, IsWorking, WorkingToIdle}) plays.push_back({a, "the building changes its animation", "Special Ability Flags"});
        else for (int a : {Walking, WalkingToIdle}) plays.push_back({a, "the unit moves", "Special Ability Flags"});
        if (ground != kNoWeapon) for (int a : {GndAttkInit, GndAttkRpt, GndAttkToIdle}) plays.push_back({a, "the unit attacks", "Ground Weapon"});
        if (air != kNoWeapon) for (int a : {AirAttkInit, AirAttkRpt, AirAttkToIdle}) plays.push_back({a, "the unit attacks", "Air Weapon"});
        if (caster) plays.push_back({CastSpell, "the unit casts a spell", "Special Ability Flags"});
        for (const Play& p : plays) {
            const auto play = [&](int image, std::vector<Step> from) {
                if (p.anim != Death && !full(image)) return;
                Walk w;
                walk(w, from, p.anim, Role::Unit, 2);
                std::vector<Place> on;
                if (p.by) on = {{"units", u, p.by}, {"images", image, "Use Full Iscript"}};
                report(h, w, p.when, "units", on);
            };
            play(h.image, main);
            for (int o : init.overlays) play(o, {main[0], {o, -1, true}});
        }

        // Death: each overlay needs the animation, or it must go away by itself (else it is there after its unit).
        if (!start(h.image, Death)) add(false, h.owner, places(h, {}, main), "The unit stays on the map after its death. Its script has no death animation.");
        for (int o : init.overlays)
            if (!start(o, Death) && !init.ends.count(o))
                add(true, h.owner, places(h, {}, {main[0], {o, -1, true}}), crash("the unit dies", "The script of image " + std::to_string(o) + " has no death animation."));

        // What the unit cannot do: its script has no such animation, and the game's unit has it.
        const Chain g = stockChain(u);
        const int was = stock(t.images, "Iscript ID", g.image), now = script(h.image);
        const bool wasFull = stock(t.images, "Use Full Iscript", g.image) != 0, isFull = full(h.image);
        const auto had = [&](int anim) { return wasFull && c.start(was, anim); };
        const auto has = [&](int anim) { return isFull && c.start(now, anim); };
        // (in an attack with no animation, the game shows a rock doodad in place of the unit)
        // `inScript`: the script has the animation, and only Use Full Iscript keeps it off.
        const auto stops = [&](const std::string& what, std::vector<Place> at, bool inScript, bool rock = false) {
            if (inScript) at.push_back({"images", h.image, "Use Full Iscript"});
            add(false, h.owner, places(h, std::move(at), main), "The unit cannot " + what + (rock && isFull ? " and turns into a rock. " : ". ") +
                                                                    (inScript ? "Turn on Use Full Iscript." : "Its script has no animation for this."));
        };
        if (!building && value(t.flingy, "Movement Control", h.flingy) == kIscriptControl && !(isFull && moves(now))) {
            const bool moved = stock(t.flingy, "Movement Control", g.flingy) == kIscriptControl ? wasFull && moves(was) : stock(t.flingy, "Speed", g.flingy) > 0;
            if (moved) stops("move", {{"flingy", h.flingy, "Movement Control"}}, moves(now));
        }
        const bool attacks = value(t.units, "Attack Unit", u) == kAttackOrder;
        const auto weaponStops = [&](const char* field, int weapon, int anim) {
            return weapon != kNoWeapon && !has(anim) && (attacks || (stock(t.units, field, u) != kNoWeapon && had(anim)));
        };
        const bool noGround = weaponStops("Ground Weapon", ground, GndAttkInit), noAir = weaponStops("Air Weapon", air, AirAttkInit);
        if (noGround && noAir) stops("attack", {{"units", u, "Ground Weapon"}, {"units", u, "Air Weapon"}}, c.start(now, GndAttkInit) && c.start(now, AirAttkInit), true);
        else if (noGround) stops("attack ground units", {{"units", u, "Ground Weapon"}}, c.start(now, GndAttkInit) != 0, true);
        else if (noAir) stops("attack air units", {{"units", u, "Air Weapon"}}, c.start(now, AirAttkInit) != 0, true);
        if (caster && had(CastSpell) && !has(CastSpell)) stops("cast spells", {{"units", u, "Special Ability Flags"}}, c.start(now, CastSpell) != 0);
    }
    Chain stockChain(int u) const {
        Chain h{{"units", u, "Graphics"}, stock(t.units, "Graphics", u), -1, -1};
        h.sprite = stock(t.flingy, "Sprite", h.flingy);
        h.image = stock(t.sprites, "Image File", h.sprite);
        return h;
    }

    void weapon(int n) {
        const Chain h = chainOf(t.weapons, n);
        if (h.image < 0 || h.flingy == 0) return;  // (0: the weapon has no graphics)
        Walk w;
        std::vector<Step> steps{{h.image}};
        walk(w, steps, Init, Role::Bullet, 0);
        std::erase_if(w.found, [](const Found& f) { return f.kind == Kind::Ends; });  // (a bullet may end)
        report(h, w, "the weapon fires", "weapons");
    }
};

std::vector<DatProblem> DatChecks::run(const DatCheckTables& t, bool all) const {
    DatCheckRun r{*this, t, all, {}};
    if (!loaded() || !t.complete()) return {};
    for (int u = 0; u < t.units->schema().entries; ++u)
        if (u != kStartLocation) r.unit(u);
    for (int w = 0; w < t.weapons->schema().entries; ++w) r.weapon(w);
    return std::move(r.out);
}

std::vector<DatProblem> datProblems(const GameData& data, const std::vector<const DatTable*>& tables) {
    const auto find = [&](const char* name) -> const DatTable* {
        for (const DatTable* t : tables)
            if (t && t->schema().name == name) return t;
        return nullptr;
    };
    const DatCheckTables t{find("units"), find("weapons"), find("flingy"), find("sprites"), find("images")};
    if (!t.complete()) return {};
    if (!t.changes()) return {};
    DatChecks checks;
    std::string error;
    return checks.load(data, error) ? checks.run(t) : std::vector<DatProblem>{};
}

std::vector<std::string> datProblemNotes(const std::vector<DatProblem>& problems, bool crash, const std::vector<std::string>& unitNames) {
    std::vector<std::string> out;
    std::set<std::string> done;
    for (const DatProblem& p : problems) {
        if (p.crash != crash || !done.insert(p.text).second) continue;
        const int more = int(std::count_if(problems.begin(), problems.end(), [&](const DatProblem& o) { return o.crash == crash && o.text == p.text; })) - 1;
        const std::vector<std::string>& names = p.owner.dat == "units" ? unitNames : DatSchema::entryNames(p.owner.dat);
        const size_t e = size_t(p.owner.entry);
        const std::string name = e < names.size() && !names[e].empty() ? names[e] : p.owner.dat + ".dat entry " + std::to_string(e);
        out.push_back(name + (more ? " and " + std::to_string(more) + " more" : "") + ": " + p.text);
    }
    return out;
}

}  // namespace stardraft
