// The map view's preview rules of a project's .dat edits (include/stardraft/dat_preview.h; docs/spec/map-view.md
// VIEW-72 to VIEW-76, data-editor.md DAT-109): which fields the view shows, and the graphics key that a value that is
// not graphics does not change. No game data: the tables are made of zeros.
//
// usage: dat_preview_test

#include <cstdio>
#include <string>

#include "stardraft/dat_edit.h"
#include "stardraft/dat_preview.h"

using namespace stardraft;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

// A table of the schema `dat` with all values 0 (the game's and the edited ones).
static DatTable zeros(const char* dat) {
    const DatSchema* s = DatSchema::find(dat);
    DatTable t;
    if (s) t.setValues(*s, Bytes(s->fileSize, 0), Bytes(s->fileSize, 0));
    return t;
}

int main() {
    // Each field that the rules name is a field of the schema (a renamed field would make a rule do nothing).
    const char* shown[][2] = {{"units", "Graphics"},       {"units", "Subunit 1"},        {"units", "Unit Direction"},   {"flingy", "Sprite"},
                              {"sprites", "Image File"},   {"sprites", "Sel.Circle Image"}, {"sprites", "Sel.Circle Offset"},
                              {"images", "Gfx Turns"},     {"images", "Draw Function"},   {"images", "Remapping"},       {"images", "Iscript ID"}};
    const char* notShown[][2] = {{"units", "Construction Animation"}, {"units", "Elevation Level"}, {"units", "Unit Size Left"},
                                 {"units", "Unit Size Down"}, {"units", "StarEdit Placement Box Width"}, {"sprites", "Health Bar"},
                                 {"images", "GRP File"}, {"images", "Special Overlay"}, {"images", "Lift-Off Overlay"}};
    auto inSchema = [](const char* dat, const char* name) {
        const DatSchema* s = DatSchema::find(dat);
        if (!s) return false;
        for (const DatField& f : s->fields)
            if (f.name == name) return true;
        return false;
    };
    for (auto& f : shown) {
        check(inSchema(f[0], f[1]), std::string(f[0]) + ".dat has " + f[1]);
        check(datFieldMapLook(f[0], f[1]) == DatMapLook::Shown, std::string(f[0]) + " " + f[1] + ": shown on the map (VIEW-72)");
    }
    for (auto& f : notShown) {
        check(inSchema(f[0], f[1]), std::string(f[0]) + ".dat has " + f[1]);
        check(datFieldMapLook(f[0], f[1]) == DatMapLook::NotShown, std::string(f[0]) + " " + f[1] + ": not shown on the map (DAT-109)");
    }
    check(datFieldMapLook("units", "Hit Points") == DatMapLook::None, "units Hit Points: no part of the look");
    check(datFieldMapLook("units", "Unit Size") == DatMapLook::None, "units Unit Size (the damage size): no part of the look");
    check(datFieldMapLook("weapons", "Graphics") == DatMapLook::None, "weapons Graphics: not on a still map");

    // The graphics key (VIEW-76): a hit point edit keeps it, a draw function edit changes it, and so does each shown field.
    DatTable units = zeros("units"), flingy = zeros("flingy"), sprites = zeros("sprites"), images = zeros("images");
    check(!units.bytes().empty() && !images.bytes().empty(), "the tables of zeros are made");
    const uint64_t k0 = datGraphicsKey(&units, &flingy, &sprites, &images);
    check(!datGraphicsEdited(&units, &flingy, &sprites, &images), "no edits: no graphics edits");
    units.set(*units.field("Hit Points"), 0, 5000);
    check(datGraphicsKey(&units, &flingy, &sprites, &images) == k0, "a hit point edit keeps the graphics key (no reload)");
    check(!datGraphicsEdited(&units, &flingy, &sprites, &images), "a hit point edit is not a graphics edit (Edited graphics stays off by default)");
    images.set(*images.field("Draw Function"), 239, 16);
    const uint64_t k1 = datGraphicsKey(&units, &flingy, &sprites, &images);
    check(k1 != k0, "a draw function edit changes the graphics key");
    check(datGraphicsEdited(&units, &flingy, &sprites, &images), "a draw function edit is a graphics edit (Edited graphics on by default)");
    images.reset(*images.field("Draw Function"), 239);
    check(datGraphicsKey(&units, &flingy, &sprites, &images) == k0, "the edit undone: the key as before");
    sprites.set(*sprites.field("Sel.Circle Image"), 200, 3);
    check(datGraphicsKey(&units, &flingy, &sprites, &images) != k0, "a selection circle edit changes the key");
    sprites.reset(*sprites.field("Sel.Circle Image"), 200);
    units.set(*units.field("Unit Direction"), 7, 4);
    check(datGraphicsKey(&units, &flingy, &sprites, &images) != k0, "a Unit Direction edit changes the key");
    units.reset(*units.field("Unit Direction"), 7);
    images.set(*images.field("GRP File"), 1, 99);
    check(datGraphicsKey(&units, &flingy, &sprites, &images) == k0, "a GRP File edit (not shown) keeps the key");
    check(datGraphicsKey(&units, &flingy, nullptr, &images) != k0, "a missing table changes the key");

    std::printf("%s\n", failures ? "dat_preview_test: FAILED" : "dat_preview_test: all passed");
    return failures ? 1 : 0;
}
