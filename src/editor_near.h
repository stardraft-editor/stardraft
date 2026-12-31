#pragma once
// The units near a place, for the placement checks of src/editor.cpp and src/editor_objects.cpp.
#include "stardraft/editor.h"

#include <algorithm>
#include <vector>

namespace stardraft {

// The units whose places are in `area` grown by `grow` pixels (each side), with their indices in `all` (in order). A
// placement check of a unit sees only the units within twice UnitTypes::boxReach and the resource distance of it
// (checkPlacement): the units near the ones checked are all it needs.
struct NearUnits {
    std::vector<Unit> units;
    std::vector<int> index;
    int self(int i) const {  // (a unit's index among them; -1: not one of them)
        const auto it = std::lower_bound(index.begin(), index.end(), i);
        return it != index.end() && *it == i ? int(it - index.begin()) : -1;
    }
};
inline NearUnits unitsNear(const std::vector<Unit>& all, const Rect& area, int grow) {
    NearUnits n;
    for (int i = 0; i < int(all.size()); ++i) {
        const Unit& u = all[size_t(i)];
        if (u.x >= area.left - grow && u.x <= area.right + grow && u.y >= area.top - grow && u.y <= area.bottom + grow)
            n.units.push_back(u), n.index.push_back(i);
    }
    return n;
}

}  // namespace stardraft
