#include "stardraft/bullet_sim.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace stardraft {

namespace {

constexpr double kPi = 3.14159265358979;

// `length` pixels toward `heading`.
std::pair<double, double> ahead(int heading, double length) {
    const double r = heading * kPi / 128;
    return {length * std::sin(r), -length * std::cos(r)};
}
int headingOf(double dx, double dy) { return int(std::lround(std::atan2(dx, -dy) * 128 / kPi)) & 255; }
// The shorter way from one heading to another: -128 to 127.
int turnBetween(int from, int to) { return int(int8_t(uint8_t(to - from))); }
int facing32(int heading) { return ((heading + 4) / 8) & 31; }

}  // namespace

BulletKind bulletKind(int weapon, const DatValueReader& value) {
    BulletKind k;
    const int flingy = value("weapons", "Graphics", weapon, 0), sprite = value("flingy", "Sprite", flingy, -1);
    k.image = sprite < 0 ? -1 : value("sprites", "Image File", sprite, -1);
    k.shown = value("sprites", "Is Visible", sprite, 1) != 0;
    k.behavior = value("weapons", "Weapon Behavior", weapon, 0);
    k.forward = value("weapons", "Forward Offset", weapon, 0), k.upward = value("weapons", "Upward Offset", weapon, 0);
    k.spin = value("weapons", "Launch Spin", weapon, 0);
    k.removeAfter = value("weapons", "Remove After", weapon, 0);
    k.maximumRange = value("weapons", "Maximum Range", weapon, 0);
    k.speed = value("flingy", "Speed", flingy, 0), k.acceleration = value("flingy", "Acceleration", flingy, 0);
    k.turnRadius = value("flingy", "Turn Radius", flingy, 0);
    k.scriptMoves = value("flingy", "Movement Control", flingy, 0) == 2;
    k.turnGrows = (flingy >= 141 && flingy <= 171) || (flingy >= 201 && flingy <= 206);
    k.count = value("weapons", "Damage Factor", weapon, 1) == 2 ? 2 : 1;
    return k;
}

int bulletWeapon(const SpriteSim::Attack& attack, int unit, bool air, const DatValueReader& value) {
    int weapon = -1;
    if (attack.op == 0x28) weapon = attack.arg;  // useweapon
    else if (attack.op == 0x25 || attack.op == 0x26 || attack.op == 0x31) {
        // attackwith 1 and attkshiftproj: the ground weapon, another attackwith the air one; attack: by its target
        const bool airWeapon = attack.op == 0x25 ? attack.arg != 1 : attack.op == 0x26 && air;
        if (unit >= 0) weapon = value("units", airWeapon ? "Air Weapon" : "Ground Weapon", unit, -1);
    }
    return weapon >= 0 && weapon < 130 && value("weapons", "Graphics", weapon, 0) > 0 ? weapon : -1;
}

BulletSim::BulletSim(UnitSprites& sprites, const BulletKind& kind, const Shot& shot, uint32_t number, int tilesetIndex)
    : kind_(kind), sprites_(&sprites), number_(number), turn_(kind.turnRadius), life_(kind.removeAfter), targetX_(shot.targetX), targetY_(shot.targetY) {
    heading_ = (shot.heading + (shot.side < 0 ? -kind.spin : kind.spin)) & 255;
    // On the target (2 its unit, 3 and 4 its place), else ahead of the attacker and above it.
    const bool there = shot.atTarget || (kind.behavior >= 2 && kind.behavior <= 4);
    const auto [fx, fy] = ahead(shot.heading, kind.forward);
    const double x = there ? shot.targetX : shot.x + fx, y = there ? shot.targetY : shot.y + fy - kind.upward;
    if (kind.behavior == 9) {  // (to its maximum range and 20 pixels more, from the attacker)
        const auto [dx, dy] = ahead(heading_, kind.maximumRange + 20);
        targetX_ = shot.x + dx, targetY_ = shot.y + dy;
    }
    sim_ = SpriteSim(sprites, kind.image, 0, facing32(heading_), number, tilesetIndex, x, y);
    if (!flies()) start();  // (one that hits where it is does so in the tick that makes it, when its script says so then)
}

void BulletSim::setTarget(double x, double y) {
    if (kind_.behavior == 1 || kind_.behavior == 7 || kind_.behavior == 8) targetX_ = x, targetY_ = y;
}

// Its script gives the signal (sigorder 1): then it flies (animation 2), stays (3: animation 14) or hits.
bool BulletSim::start() {
    signals_ |= sim_.takeSignals();
    if (!(signals_ & 1)) return false;
    if (flies()) state_ = State::Fly, sim_.playAnim(2);
    else if (kind_.behavior == 3) state_ = State::Stay, sim_.playAnim(14);
    else land();
    return true;
}

// The hit: its Death animation, which ends it (a script without one: it goes at once).
void BulletSim::land() {
    state_ = State::Hit;
    if (sprites_->animOffset(kind_.image, 1)) sim_.playAnim(1);
    else ended_ = true;
}

void BulletSim::tick() {
    sim_.tick();
    if (state_ == State::Wait && !start()) return;
    if (state_ == State::Fly) fly();
    else if (state_ == State::Stay && life_-- == 0) land();
}

// A tick of the flight, as the game moves a flingy that does not brake at its target. It turns toward the target by its
// turn radius at most. It speeds up when it faces the target or is 32 pixels away or more; nearer, only when it has the
// room to turn, else it slows down (so it does not circle round the target).
void BulletSim::fly() {
    auto [x, y] = sim_.position();
    const double left = std::hypot(targetX_ - x, targetY_ - y);
    const int to = left > 0 ? headingOf(targetX_ - x, targetY_ - y) : heading_;
    const int turn = turnBetween(heading_, to);
    heading_ = (heading_ + (turn_ ? std::clamp(turn, -turn_, turn_) : turn)) & 255;
    if (kind_.turnGrows) turn_ = (turn_ + 1) & 255;
    if (!kind_.scriptMoves) {
        bool faster = heading_ == to || left >= 32;
        if (!faster) {
            const int rate = std::max(1, turn_), ticks = (2 * std::abs(turnBetween(heading_, to)) + rate - 1) / rate;
            faster = ticks * 3 / 2 <= int(left);
        }
        speed_ = std::clamp(speed_ + (faster ? std::max(kind_.acceleration, 1) : -kind_.acceleration), 0, std::max(0, kind_.speed));
        if (kind_.speed <= 0 || speed_ >= left * 256) {
            x = targetX_, y = targetY_;
        } else {
            const auto [dx, dy] = ahead(heading_, speed_ / 256.0);
            x += dx, y += dy;
        }
        sim_.setPosition(x, y);
    }
    sim_.setDirection(facing32(heading_));
    // The end of its flight: at the target, or its time is over (7, a bounce, has no time).
    const bool late = kind_.behavior != 7 && life_-- == 0;
    if (late || std::hypot(targetX_ - x, targetY_ - y) < 1) land();
}

}  // namespace stardraft
