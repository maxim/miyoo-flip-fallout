#pragma once

#include "obj_types.h"
#include <cstdlib>

namespace fallout::thumb {

// CE's screen-space basis (_off_tile, dword_51D984) is ±32,0
// or ±16,±12. Up/down must alternate slants. A 45° line takes
// seven steps on the dominant slant and one on the other.
// Commit error only on arrival: cancelled and blocked steps don't count.
struct HexHeading {
    int dx = 0;
    int dy = 0;
    int error = 0;

    template<class Clear>
    Rotation choose(int x, int y, Clear clear)
    {
        if (dx != x || dy != y) {
            dx = x;
            dy = y;
            error = 0;
        }
        if (!y) {
            Rotation side = x > 0 ? ROTATION_E : ROTATION_W;
            return x && clear(side) ? side : ROTATION_INVALID;
        }
        int desired = 12 * x - error;
        Rotation east = y > 0 ? ROTATION_SE : ROTATION_NE;
        Rotation west = y > 0 ? ROTATION_SW : ROTATION_NW;
        Rotation best = desired >= 0 ? east : west;
        if (clear(best)) return best;
        // Tie at the start of a vertical pair: either is exactly as
        // good. Otherwise stop, never sidestep or pathfind around a wall.
        if (!desired && clear(west)) return west;
        return ROTATION_INVALID;
    }

    void arrived(Rotation direction)
    {
        if (dy) {
            bool east = direction == ROTATION_SE || direction == ROTATION_NE;
            error += (east ? 16 : -16) - 12 * dx;
        }
    }
};

} // namespace fallout::thumb
