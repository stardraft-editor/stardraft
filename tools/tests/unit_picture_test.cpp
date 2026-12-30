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
    {  // The Refinery: Init plays the half-built frame 1, Built the finished one, frame 0. The map shows the finished one.
        Bytes script(2);
        auto word = [&](int v) { script.push_back(uint8_t(v & 255)), script.push_back(uint8_t(v >> 8)); };
        auto header = [&](std::initializer_list<std::pair<int, int>> anims) {  // "SCPE", its type (24 animations), their places
            const int at = int(script.size());
            for (const char c : {'S', 'C', 'P', 'E'}) script.push_back(uint8_t(c));
            word(21), word(0);
            for (int a = 0; a < 24; ++a) {
                int to = 0;
                for (const auto& [anim, place] : anims) to = anim == a ? place : to;
                word(to);
            }
            return at;
        };
        auto play = [&](int frame) {  // playfram, wait 125, end
            const int at = int(script.size());
            script.push_back(0), word(frame), script.push_back(5), script.push_back(125), script.push_back(0x16);
            return at;
        };
        const int half = play(1), done = play(0), last = play(4);
        const int building = header({{0, half}, {15, last}, {16, done}}), other = header({{0, half}, {16, done}});
        script[0] = uint8_t(script.size() & 255), script[1] = uint8_t(script.size() >> 8);
        word(0), word(building), word(1), word(other), word(0xFFFF), word(0);
        UnitSprites::Tables b = t;
        b.imageScriptId = {0, 1}, b.iscripts = {script}, b.iscriptFiles = {"made.bin"};
        UnitSprites made;
        CHECK(made.loadTables(data, b, error), "the tables with a script load");
        CHECK(made.script(0).initFrame == 0 && made.script(0).startFrame == 1, "a building that starts half-built shows finished");
        CHECK(made.script(1).initFrame == 1, "an image that is not built in steps shows its first frame");
    }
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
