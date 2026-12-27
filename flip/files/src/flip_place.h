#pragma once

#include <utility>

namespace fallout {

// Keeps the player's place while the Flip sleeps or is off.
//
// spruce suspends the whole device, game included, so opening the lid in time
// needs nothing. After its "Shutdown after sleeping" time it wakes the device
// only to power it off, and restarts the game at the next boot. The place is a
// save outside the player's slots, waiting for that launch. It's saved when the
// power goes off, and also when the lid closes in case the battery dies.
namespace place {

// What spruce is doing. `sleep` identifies one sleep, and is 0 while awake.
struct Signals {
    long long sleep = 0;
    bool slept = false; // the device has been suspended since then
    bool shutdown = false;
};

enum class Step {
    None,
    Save,
    LeaveMenus, // power is about to go: get to where the game can be saved
    Forget, // awake again: the game itself goes on, so the save is out of date
};

struct Keeper {
    static constexpr long long kPowerOff = -1;
    long long kept = 0; // the sleep the place was saved in, or kPowerOff

    // `ready`: the game can be saved right now.
    Step next(const Signals& now, bool ready)
    {
        if (!now.sleep && !now.shutdown) return std::exchange(kept, 0) ? Step::Forget : Step::None;

        // Awake again, spruce just hasn't said so yet: saving would only stall the game.
        if (now.slept && !now.shutdown) return Step::None;

        // A power-off saves again: the game may have gone on since the lid closed.
        const long long wanted = now.shutdown ? kPowerOff : now.sleep;
        if (kept == wanted) return Step::None;
        if (!ready) return now.shutdown ? Step::LeaveMenus : Step::None;
        kept = wanted;
        return Step::Save;
    }
};

} // namespace place

// Every poll. `inPlay`: the world or the player's turn is asking for input
// itself, not a menu, conversation or map on top of it.
void flipPlaceWatch(bool inPlay);

// The main loop and the player's turn, where the game can be saved.
void flipPlaceKeep();

// True if a loop was asked to quit only to get here, and should go on instead.
bool flipPlaceReached();

// Power is about to go: answer whatever is asking for input with Escape.
bool flipPlaceEscape();

// Power is about to go and the place isn't saved yet: play others' turns fast.
bool flipPlaceHurry();

// Between games: there is no place to keep.
void flipPlaceInGame(bool playing);

// At launch: a place is waiting, and going back to it.
bool flipPlaceWaiting();
bool flipPlaceRestore();

} // namespace fallout
