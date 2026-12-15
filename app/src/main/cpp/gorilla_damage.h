// Ordered damage stages for a robot. A lethal hit is paid in full but the
// visual transitions still get separate frames. Stage progression never depends
// on a clip, drawable submesh, line of sight or another hit.
#pragma once
#include <cstdint>

struct GorillaDamage {
    enum Event : uint8_t { None, Plate, ArmCheck, Death };
    enum Part : uint8_t { Belly = 1, Left = 2, Right = 4, Intact = 8, Cracked = 16 };
    Event stage = None;
    uint8_t detached = 0;
    float wait = 0.f;

    constexpr Event step(float hp, float maximum, float dt) {
        if (wait > 0.f) {
            wait -= dt;
            if (wait > 0.f) return None;
        }
        if (stage == None && hp <= maximum * .65f) {
            wait = .18f;
            return stage = Plate;
        }
        if (stage == Plate && hp <= maximum * .35f) {
            wait = .18f;
            return stage = ArmCheck;
        }
        if (stage == ArmCheck && hp <= 0.f) return stage = Death;
        return None;
    }
    static constexpr uint8_t chooseArm(float roll, unsigned available) {
        if (roll >= .65f) return 0;
        const auto first = roll < .325f ? Left : Right;
        return (available & first) ? first : (available & (Left | Right));
    }
    static constexpr bool visible(unsigned part, unsigned lost) {
        if (part == Cracked) return (lost & Belly) != 0;
        if (part == Intact) return !(lost & Belly);
        return !(part & lost);
    }
};

constexpr bool gorillaStageTest() {
    using G = GorillaDamage;
    G g;
    if (g.step(66,100,0) != G::None || g.step(65,100,0) != G::Plate ||
        g.step(40,100,1) != G::None || g.step(35,100,0) != G::ArmCheck ||
        g.step(2,100,1) != G::None || g.step(0,100,0) != G::Death) return false;
    G lethal;
    return lethal.step(-10000,100,0) == G::Plate && lethal.step(-10000,100,0) == G::None &&
           lethal.step(-10000,100,.2f) == G::ArmCheck && lethal.step(-10000,100,0) == G::None &&
           lethal.step(-10000,100,.2f) == G::Death && lethal.step(-10000,100,1.f) == G::None &&
           G::chooseArm(.8f,6) == 0 && G::chooseArm(.1f,6) == G::Left &&
           G::chooseArm(.5f,6) == G::Right && G::chooseArm(.1f,4) == G::Right && G::chooseArm(.2f,0) == 0 &&
           !G::visible(G::Intact,3) && G::visible(G::Cracked,3) &&
           !G::visible(G::Belly,3) && !G::visible(G::Left,3) && G::visible(G::Right,3);
}
static_assert(gorillaStageTest(), "gorilla plate, one arm check, one death");
