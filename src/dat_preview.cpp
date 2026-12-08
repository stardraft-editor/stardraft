#include "stardraft/dat_preview.h"

#include <set>
#include <utility>

#include "stardraft/dat_edit.h"

namespace stardraft {

namespace {

using Key = std::pair<std::string, std::string>;

// The fields that UnitSprites::applyEdits and applyUnitEdits take (the map view draws them).
const std::set<Key>& shownFields() {
    static const std::set<Key> s = {
        {"units", "Graphics"},       {"units", "Subunit 1"},        {"units", "Unit Direction"},    {"flingy", "Sprite"},
        {"sprites", "Image File"},   {"sprites", "Sel.Circle Image"}, {"sprites", "Sel.Circle Offset"},
        {"images", "Gfx Turns"},     {"images", "Draw Function"},   {"images", "Remapping"},        {"images", "Iscript ID"},
    };
    return s;
}

// The fields that change the look in the game, but that the map view does not draw. images.dat GRP File and the
// overlay files: StarCraft: Remastered does not take a changed one. The sizes, the placement box and the elevation: the
// map view and the placement use the game's values. The health bar and the construction picture: not on a still map.
const std::set<Key>& notShownFields() {
    static const std::set<Key> s = {
        {"units", "Construction Animation"},
        {"units", "Elevation Level"},
        {"units", "Unit Size Left"},
        {"units", "Unit Size Up"},
        {"units", "Unit Size Right"},
        {"units", "Unit Size Down"},
        {"units", "StarEdit Placement Box Width"},
        {"units", "StarEdit Placement Box Height"},
        {"sprites", "Health Bar"},
        {"images", "GRP File"},
        {"images", "Shield Overlay"},
        {"images", "Attack Overlay"},
        {"images", "Damage Overlay"},
        {"images", "Special Overlay"},
        {"images", "Landing Dust Overlay"},
        {"images", "Lift-Off Overlay"},
    };
    return s;
}

}  // namespace

DatMapLook datFieldMapLook(const std::string& dat, const std::string& field) {
    const Key k{dat, field};
    if (shownFields().count(k)) return DatMapLook::Shown;
    if (notShownFields().count(k)) return DatMapLook::NotShown;
    return DatMapLook::None;
}

uint64_t datGraphicsKey(const DatTable* units, const DatTable* flingy, const DatTable* sprites, const DatTable* images) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&h](uint32_t v) {
        for (int b = 0; b < 4; ++b) h = (h ^ ((v >> (8 * b)) & 0xFF)) * 1099511628211ull;
    };
    for (const DatTable* t : {units, flingy, sprites, images}) {
        mix(0xFFFFFFFFu);  // (a table's start: a missing table differs from an empty one's place)
        if (!t || t->bytes().empty()) continue;
        for (const DatField& f : t->schema().fields) {
            if (datFieldMapLook(t->schema().name, f.name) != DatMapLook::Shown) continue;
            for (int e = f.first; e <= f.last; ++e) mix(t->value(f, e));
        }
    }
    return h;
}

bool datGraphicsEdited(const DatTable* units, const DatTable* flingy, const DatTable* sprites, const DatTable* images) {
    for (const DatTable* t : {units, flingy, sprites, images}) {
        if (!t || t->bytes().empty()) continue;
        for (const DatField& f : t->schema().fields) {
            if (datFieldMapLook(t->schema().name, f.name) != DatMapLook::Shown) continue;
            for (int e = f.first; e <= f.last; ++e)
                if (t->changed(f, e)) return true;
        }
    }
    return false;
}

}  // namespace stardraft
