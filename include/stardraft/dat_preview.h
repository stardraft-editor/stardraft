#pragma once

// The map view's preview of a project's .dat edits (View > Graphics > Edited graphics; docs/spec/map-view.md VIEW-72 to VIEW-76):
// which .dat fields the view shows on the map, which it does not, and a key of the graphics values only, so that an
// edit of another value (hit points) does not reload the pictures.

#include <cstdint>
#include <string>

namespace stardraft {

class DatTable;

// What a .dat field does on the map view.
enum class DatMapLook {
    None,      // no part of how a still map looks (hit points, weapons, orders)
    Shown,     // the map view shows the edit (image, subunit, facing, draw function, script, selection circle)
    NotShown,  // the edit changes the look in the game, but the map view does not show it (GRP File, sizes, overlays)
};
DatMapLook datFieldMapLook(const std::string& dat, const std::string& field);

// A key of the values of the Shown fields of the four graphics tables (FNV-1a). Equal keys: the same pictures. A
// missing table counts as empty.
uint64_t datGraphicsKey(const DatTable* units, const DatTable* flingy, const DatTable* sprites, const DatTable* images);

// True when one or more Shown fields of the four tables differ from the game's values.
bool datGraphicsEdited(const DatTable* units, const DatTable* flingy, const DatTable* sprites, const DatTable* images);

}  // namespace stardraft
