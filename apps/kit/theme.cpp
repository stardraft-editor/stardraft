#include "theme.h"

#include "view.h"

namespace stardraft::kit {

Theme& theme() {
    static Theme t;
    return t;
}

void drawWheelRing(draw::Canvas& c, draw::Rect r) { c.roundBox(r, draw::kNone, theme().accent, float(px(kRadius))); }

namespace {
const bool gRingSet = (draw::View::wheelRing = drawWheelRing, true);
}

}  // namespace stardraft::kit
