// The pictures of units, without game data: a unit whose image has no picture (a mod's unit with no graphics yet) has the
// box with a question mark, also with a turret, in each owner's color (UnitSprites::kNoPicture).
#include <cstdio>

#include "stardraft/game_data.h"
#include "stardraft/sprites.h"
#include "stardraft/tileset.h"

using namespace stardraft;

namespace {
int failures = 0;
#define CHECK(ok, what) \
    do { \
        if (!(ok)) ++failures, std::printf("FAIL  %s (line %d)\n", what, __LINE__); \
    } while (0)

struct NoFiles : FileSource {
    bool readFile(const std::string&, Bytes&, std::string& error) const override { return error = "no such file", false; }
    bool hasFile(const std::string&, uint64_t*) const override { return false; }
    std::vector<std::string> listFiles() const override { return {}; }
};

bool isBox(const Sprite* s) { return s && s->width == 32 && s->height == 32 && s->originX == 16 && s->originY == 16 && s->rgba.size() == 32 * 32 * 4 && s->rgba[3]; }
}  // namespace

int main() {
    GameData data;
    data.open(std::make_unique<NoFiles>());
    // Unit 0 and its flingy, sprite and image, none with a picture; unit 1 has unit 0 as its turret and a direction of its
    // own; unit 2's image does not turn.
    UnitSprites::Tables t;
    t.unitFlingy = {0, 0, 1}, t.unitSubunit = {228, 0, 228}, t.unitDirection = {32, 5, 32};
    t.flingySprite = {0, 1}, t.spriteImage = {0, 1};
    t.imageGrp = {0, 0}, t.imageTurns = {1, 0};
    t.imagePaths = {"none.grp"};
    UnitSprites sprites;
    std::string error;
    CHECK(sprites.loadTables(data, t, error), "the tables load");
    Tileset ts;
    for (uint16_t unit = 0; unit < 3; ++unit) {
        const int image = sprites.imageFor(unit);
        bool flip = true;
        CHECK(sprites.isNoPicture(image) && sprites.grp(image) && sprites.grp(image)->frames.size() == 1, "the box is the unit's image");
        CHECK(sprites.defaultFrame(unit, image, flip) == 0 && !flip, "it has one frame, not mirrored");
        for (uint8_t owner : {0, 7, 11}) CHECK(isBox(sprites.unitSprite(unit, owner, ts)), "a unit without a picture has the box as its picture");
        CHECK(isBox(sprites.unitSpriteRgb(unit, 0x3050F0, ts)), "also in a color of the map's own");
        SpriteSim sim(sprites, image, 0, 12, 1);
        sim.tick();
        CHECK(!sim.running() && sim.draws().empty(), "it has no animation");
    }
    CHECK(sprites.imageFor(3) == -1 && !sprites.unitSprite(3, 0, ts), "no such unit: no picture");
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
