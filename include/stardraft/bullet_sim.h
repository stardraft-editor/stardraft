#pragma once

// The bullet of a weapon as the game runs it, for the pictures of the Data workspace: its sprite with its scripts
// (SpriteSim), its start, its flight by flingy.dat and its hit. No units, damage or chance to miss.

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "stardraft/sprites.h"

namespace stardraft {

// What the .dat files say about a weapon's bullet: weapons.dat, and the flingy of its Graphics with its sprite and image.
struct BulletKind {
    int image = -1;                // sprites.dat Image File of the flingy's sprite
    bool shown = true;             // sprites.dat Is Visible: 0, the game draws only the sprites that its script makes
    int behavior = 0;              // weapons.dat Weapon Behavior (0 to 9)
    int forward = 0, upward = 0;   // Forward Offset, Upward Offset: pixels
    int spin = 0;                  // Launch Spin: 256ths of a turn
    int removeAfter = 0;           // Remove After: ticks
    int maximumRange = 0;          // Maximum Range: pixels
    int speed = 0, acceleration = 0, turnRadius = 0;  // flingy.dat Speed, Acceleration (1/256 pixels), Turn Radius
    bool scriptMoves = false;      // flingy.dat Movement Control 2: the script's `move` flies it
    bool turnGrows = false;        // each turn adds 1 to its turn radius (the flingies 141 to 171 and 201 to 206)
    int count = 1;                 // bullets of a shot (weapons.dat Damage Factor 2: two)
};
// A .dat value, or `fallback` when the field does not cover the entry (the project's values in the editor).
using DatValueReader = std::function<int(const std::string& dat, const std::string& field, int entry, int fallback)>;
BulletKind bulletKind(int weapon, const DatValueReader& value);
// The weapon (weapons.dat) whose bullet an attack in the script of `unit`'s graphics makes, or -1: a melee attack, a
// spell (castspell: the weapon is that of the unit's order), a weapon with no Graphics, no unit. `air`: the target flies.
int bulletWeapon(const SpriteSim::Attack& attack, int unit, bool air, const DatValueReader& value);

// Places are pixels, headings 256ths of a turn (0 up, clockwise).
class BulletSim {
public:
    struct Shot {
        double x = 0, y = 0;  // the attacker
        int heading = 0;      // ... and its heading
        double targetX = 0, targetY = 0;
        bool atTarget = false;  // it starts at the target, whatever its behavior (the script's useweapon)
        int side = 1;           // the side of its launch spin: 1 or -1
    };
    // `number`: its number among the bullets, which also seeds its script's random waits.
    BulletSim(UnitSprites& sprites, const BulletKind& kind, const Shot& shot, uint32_t number, int tilesetIndex);
    uint32_t number() const { return number_; }
    // One tick (42 ms at the fastest speed): its script, then its flight.
    void tick();
    // Its sprite, or one that its script made, is there.
    bool running() const { return !ended_ && sim_.anyRunning(); }
    // It has come to its target (or its time is over): its Death animation, the hit effect, plays.
    bool hit() const { return state_ == State::Hit; }
    // The target moves: a bullet that follows it flies there.
    void setTarget(double x, double y);
    std::pair<double, double> position() const { return sim_.position(); }
    int heading() const { return heading_; }
    std::vector<SpriteSim::Draw> draws() const { return sim_.draws(kind_.shown); }
    std::vector<int> takeSounds() { return sim_.takeSounds(); }

private:
    enum class State { Wait, Fly, Stay, Hit };
    bool flies() const { return kind_.behavior <= 1 || kind_.behavior >= 7; }
    bool start();
    void fly();
    void land();

    BulletKind kind_;
    SpriteSim sim_;
    UnitSprites* sprites_ = nullptr;
    State state_ = State::Wait;
    bool ended_ = false;
    uint32_t number_ = 0;
    int signals_ = 0;
    int heading_ = 0, turn_ = 0, speed_ = 0, life_ = 0;
    double targetX_ = 0, targetY_ = 0;
};

}  // namespace stardraft
