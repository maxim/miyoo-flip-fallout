#pragma once

// Engine side of the Flip assists (flip_assist.cc), used by flip_pad.cc.

#include "flip_assist.h"
#include "flip_pad.h"

#include <tuple>

namespace fallout {
namespace assist {

struct Target {
    Object* object;
    int verb;
    int score;
    SDL_Rect rect; // game (screen) coordinates
    char name[32] {}; // printable ASCII (assist::targetName), may be empty
};

// Interactable objects near the player, visible and centred inside `view`,
// best first.
int collectSmart(Target* out, int capacity, const SDL_Rect& view);
// Starts the safe default action if `object` is still a candidate for it.
bool performSmart(Object* object, int verb, const SDL_Rect& view);

// Living, non-party critters of another team inside `view`, nearest first.
// This includes bystanders: a different team need not be hostile.
int collectCombatTargets(Target* out, int capacity, const SDL_Rect& view);
// Switches to the attack cursor and puts it on the critter. Never attacks.
bool aimAt(Object* object);

// What decides where you'd walk to reach a melee target, and what it costs:
// target, weapon, the target's tile and yours, action points, free moves, hit
// mode, aiming.
using Reach = std::tuple<const Object*, const Object*, int, int, int, int, int, bool>;

struct Readout {
    bool valid = false;
    Object* target = nullptr;
    char name[32] {};
    int chance = 0;
    const char* problem = nullptr; // why there's no shot, or nullptr
    int ap = 0; // for the attack, without the walk
    int walkAp = -1; // to walk up to a melee target first, or -1 to attack from here
    Reach reach;
};
// Target under the attack cursor during combat.
bool hitReadout(Readout& readout);

// Healing items in the player's pack, not in bags inside it. One entry a kind,
// ordinary stimpaks last.
struct Healing {
    int pid = -1;
    int count = 0;
    char name[24] {};
};
int collectHealing(Healing* out, int capacity);
// Takes one, by the inventory's rules. In a fight that costs what opening the
// inventory does, once for as long as `paid` stays set.
void takeHealing(int pid, bool& paid);

void pollBattery(Battery& battery, Uint32 now);

} // namespace assist
} // namespace fallout
