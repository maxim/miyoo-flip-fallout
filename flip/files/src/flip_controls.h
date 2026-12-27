#pragma once

#include <SDL.h>
#include <algorithm>
#include <cmath>

namespace fallout::thumb {

// Mask bits 0..10 correspond to the *raw* MIYOO Player1 buttons in spruce's
// gamecontrollerdb_nintendo.txt. Do not apply the Xbox face-label swap again.
using Keys = unsigned;
enum Button : Keys {
    B = 1, A = 2, Y = 4, X = 8, L1 = 16, R1 = 32, Select = 64, Start = 128,
    L3 = 512, R3 = 1024, L2 = 2048, R2 = 4096,
    Up = 1 << 13, Right = 1 << 14, Down = 1 << 15, Left = 1 << 16,
    StickUp = 1 << 17, StickRight = 1 << 18, StickDown = 1 << 19, StickLeft = 1 << 20,
};
constexpr Keys directions = Up | Right | Down | Left;
constexpr Keys stick = StickUp | StickRight | StickDown | StickLeft;
constexpr int deadzone = 6500;
constexpr int panThreshold = 15500;
constexpr int triggerThreshold = 10000;
constexpr Uint32 guideDelay = 240; // Select alone: a shorter tap opens the panels
constexpr Uint32 kR1TapMs = 280; // R1 alone: a longer hold is only fine aim
constexpr Uint32 firstRepeat = 285;
constexpr Uint32 repeatPeriod = 75;
// World zoom steps: L3 out, R3 in. Nothing else ever changes the step.
constexpr int worldZoomMax = 3;
constexpr float worldZoomScale[worldZoomMax + 1] = { 1.0f, 1.5f, 1.75f, 2.0f };

// Conversations zoom in steps too: the whole screen, the reply reader (speech
// and replies enlarged, with hints), then plain 2x around the pointer.
enum class DialogZoom { Full, Reader, Double };

// R3 in, L3 out, B all the way out. With no replies there's no reader to stop at.
constexpr DialogZoom stepDialogZoom(DialogZoom level, Keys pressed, bool replies)
{
    if (pressed & B) return DialogZoom::Full;
    if (pressed & R3) return level == DialogZoom::Full && replies ? DialogZoom::Reader : DialogZoom::Double;
    if (pressed & L3) return level == DialogZoom::Double && replies ? DialogZoom::Reader : DialogZoom::Full;
    return level;
}

enum class Screen { Menu, World, OtherTurn, Turn };
enum class Command { None, EnterCombat, LeaveCombat, EndTurn, OpenSkilldex, QuickPanels };
struct Input {
    Keys keys;
    int x;
    int y;
    Uint32 time;
    // Either physical stick is off center, also while x and y are withheld
    // (Select held, or not centered since).
    bool stirred = false;
    bool centered() const { return x * double(x) + y * double(y) <= deadzone * deadzone; }
    bool still() const { return centered() && !stirred; }
};

struct Motion {
    double dx = 0, dy = 0;
    Uint32 last = 0;

    SDL_Point move(const Input& pad, bool fine)
    {
        // Integrate in game pixels, not frames. Ignore elapsed loading/sleep time.
        constexpr double fullSpeed = 455.0, fineSpeed = 125.0;
        const auto elapsed = std::min<Uint32>(pad.time - last, 35);
        last = pad.time;
        if (pad.centered()) {
            dx = dy = 0;
            return {};
        }
        double length = std::sqrt(double(pad.x) * pad.x + double(pad.y) * pad.y);
        double t = (std::min(length, 32767.0) - deadzone) / (32767.0 - deadzone);
        double velocity = (fine ? fineSpeed : fullSpeed) * (0.15 * t + 0.85 * t * t);
        double scale = velocity * elapsed / (1000.0 * length);
        dx += pad.x * scale;
        dy += pad.y * scale;
        SDL_Point step { static_cast<int>(dx), static_cast<int>(dy) };
        dx -= step.x;
        dy -= step.y;
        return step;
    }
};

// Normal mode starts moving immediately. Only fine mode reserves a quiet
// interval for a deliberate single-pixel tap, even across a diagonal roll.
struct DpadMotion {
    static constexpr Uint32 fineTapMs = 165, fineRampMs = 420;
    static constexpr Uint32 initialMs = 80, rampMs = 240;
    static constexpr int normalStep = 3;
    Keys previous = 0;
    Uint32 last = 0, age = 0;
    double dx = 0, dy = 0;

    static SDL_Point vector(Keys dirs)
    {
        return { int(bool(dirs & Right)) - int(bool(dirs & Left)),
            int(bool(dirs & Down)) - int(bool(dirs & Up)) };
    }

    // Integral of the linear speed ramp. Identical distance at different
    // frame rates, with fractional pixels retained only while moving.
    static double distance(Uint32 ms, bool fine)
    {
        const double start = fine ? 20 : 64;
        const double cruise = fine ? 80 : 440;
        const auto lead = std::min(ms, fine ? fineTapMs : initialMs);
        const auto duration = fine ? fineRampMs : rampMs;
        // A normal press keeps travelling at about a pixel per 60 Hz frame
        // before acceleration, so a short correction doesn't feel stuck.
        const double initial = fine ? 0.0 : start * lead;
        const double t = ms - lead;
        const double ramp = std::min<double>(t, duration);
        const double area = ramp * (start + (cruise - start) * ramp / (2 * duration));
        return (initial + area + (t - ramp) * cruise) / 1000;
    }

    SDL_Point move(Keys dirs, Uint32 now, bool fine)
    {
        auto elapsed = std::min<Uint32>(now - last, 35);
        last = now;
        auto v = vector(dirs);
        auto old = vector(previous);
        auto added = vector(dirs & ~previous);
        previous = dirs;
        if (!dirs || (!old.x && !old.y) || old.x * v.x < 0 || old.y * v.y < 0) {
            age = 0;
            dx = dy = 0;
            int step = fine ? 1 : normalStep;
            return { v.x * step, v.y * step };
        }
        if (v.x != old.x) dx = 0;
        if (v.y != old.y) dy = 0;
        auto next = age + elapsed;
        double pixels = distance(next, fine) - distance(age, fine);
        // Keep a common age across R1 presses. Switching speeds must not
        // replay the difference between the two accumulated distances.
        age = std::min(next, std::max(initialMs + rampMs, fineTapMs + fineRampMs));
        if (fine && age <= fineTapMs) return added;
        if (v.x && v.y) pixels /= std::sqrt(2.0);
        dx += v.x * pixels;
        dy += v.y * pixels;
        SDL_Point delta { static_cast<int>(dx), static_cast<int>(dy) };
        dx -= delta.x;
        dy -= delta.y;
        return delta;
    }
};

struct Controls {
    bool rpu = false;
    bool walk = true;
    bool walkContext = false;
    bool releaseHat = false;
    bool run = false; // D-pad walking with Y held
    SDL_Point walking = {};
    bool fine = false; // R1 held
    int worldZoomStep = 0; // index into worldZoomScale, kept for the session
    bool uiZoom = false; // temporary 2x reading zoom of menus
    bool zoomed = false; // this update handled a world L3 or R3
    bool recenter = false; // this update sent HOME
    bool guide = false;
    bool highlight = false;
    Keys clicks = 0;
    Keys previous = 0;
    Keys suppressed = 0;
    Keys repeating = 0;
    Keys selectY = 0; // Y was down together with Select: no run until released
    bool slotList = false;
    bool dpadEnabled = false;
    DpadMotion cursor;
    Uint32 repeatStart = 0, repeatLast = 0, selectTime = 0;
    bool usedSelect = false;
    // R1 or Select went down alone on the map, and nothing else has happened
    // since. Letting go in time is a tap: Skilldex or the quick panels.
    bool r1Tap = false, selectTap = false;
    Uint32 r1Time = 0;

    // Also for a system chord, whose keys vanish here as if released.
    void cancelTaps() { r1Tap = selectTap = false; }

    void reset(const Input& now)
    {
        // No held key may acquire a new meaning across a modal flush or wake.
        // Select stays a modifier: entering combat flushes input, and a fresh
        // Y under a still-held Select must not turn into a plain End Turn.
        previous = now.keys;
        suppressed = now.keys & ~Select;
        releaseHat = (now.keys & directions) != 0;
        walking = {};
        dpadEnabled = false;
        cursor = {};
        repeating = clicks = 0;
        guide = highlight = run = fine = false;
        usedSelect = true;
        cancelTaps();
    }

    Keys repeat(Keys held, Keys pressed, Uint32 now, Uint32 delay)
    {
        if (held != repeating) {
            repeating = held;
            repeatStart = repeatLast = now;
            return pressed & held;
        }
        if (held && now - repeatStart >= delay && now - repeatLast >= repeatPeriod) {
            repeatLast = now;
            return held;
        }
        return 0;
    }

    // A hat held across mode changes, combat transitions or a modal
    // must not become a new command, even if rolled onto a diagonal.
    void routeHat(const Input& pad, Keys before, bool direct)
    {
        if (!(pad.keys & directions)) releaseHat = false;
        else if ((direct != walkContext && (before & directions))
            || (pad.keys & Select) || (suppressed & directions)) releaseHat = true;
        walkContext = direct;
        walking = {};
        if (direct && dpadEnabled && !releaseHat && !(pad.keys & ~(directions | stick | R1 | L3 | R3 | L1 | Y))) {
            walking = DpadMotion::vector(pad.keys);
        }
        run = (walking.x || walking.y) && (pad.keys & Y) && !selectY;
        if (direct || releaseHat) dpadEnabled = false;
    }

    SDL_Point nudge(const Input& pad)
    {
        // Some drag loops poll the mouse without a new keyboard poll.
        Keys dirs = dpadEnabled && !(pad.keys & Select) ? pad.keys & directions & ~suppressed : 0;
        return cursor.move(dirs, pad.time, fine);
    }

    // The view alone: safe to change on another critter's turn, too.
    void zoomWorld(Keys pressed)
    {
        if (!(pressed & (L3 | R3))) return;
        const int step = (pressed & R3) ? 1 : -1;
        worldZoomStep = std::clamp(worldZoomStep + step, 0, worldZoomMax);
        zoomed = true;
    }

    // Follows R1 and Select from press to release. `pressed` and `released`
    // leave out suppressed keys; pad.keys has everything physically held.
    Command takeTap(const Input& pad, Keys pressed, Keys released, bool allowed)
    {
        if (pressed & R1) {
            r1Tap = true;
            r1Time = pad.time;
        }
        if (pressed & Select) selectTap = true;
        if (!allowed || !pad.still()) cancelTaps();
        if ((pad.keys & ~R1) || pad.time - r1Time > kR1TapMs) r1Tap = false;
        if ((pad.keys & ~Select) || pad.time - selectTime >= guideDelay) selectTap = false;
        const bool skilldex = r1Tap && (released & R1);
        const bool panels = selectTap && (released & Select);
        if (!(pad.keys & R1)) r1Tap = false;
        if (!(pad.keys & Select)) selectTap = false;
        return skilldex ? Command::OpenSkilldex : panels ? Command::QuickPanels : Command::None;
    }

    template<class Emit>
    Command update(Input pad, Screen screen, bool accepting, Emit emit, bool slots = false)
    {
        Keys held = pad.keys;
        dpadEnabled = zoomed = recenter = false;
        selectY = (held & Select) ? held & Y : selectY & held;
        if (slotList != slots) {
            // Opening Save while moving must not change the selected slot.
            suppressed |= held & previous & directions;
            slotList = slots;
            repeating = 0;
        }
        Keys pressed = held & ~previous;
        const Keys released = previous & ~held & ~suppressed;
        // On leaving Select, a held reply must not click, spend a turn or pan.
        if ((previous & Select) && !(held & Select)) suppressed |= held & previous;
        previous = held;
        suppressed &= held;
        held &= ~suppressed;
        pressed &= held;
        guide = highlight = false;
        clicks &= held;
        fine = (held & R1) && !(held & (Select | Start));
        if (pressed & Select) selectTime = pad.time;
        const Command tapped = takeTap(pad, pressed, released,
            accepting && (screen == Screen::World || screen == Screen::Turn));
        if (!accepting) {
            repeating = 0;
            if (screen != Screen::Menu && !(held & (Select | Start))) zoomWorld(pressed);
            return Command::None;
        }
        // Don't leak a brightness, exit or screenshot combination into CE. This
        // cannot undo an individual button the player already pressed earlier.
        if (((held & Start) && (held & (L1 | R1 | Select)))
            || ((held & (L2 | R2)) == (L2 | R2))) {
            suppressed |= held;
            repeating = 0;
            clicks = 0;
            return Command::None;
        }
        if (tapped != Command::None) {
            repeating = 0;
            return tapped;
        }
        if (held & Select) {
            repeating = 0;
            if (pressed & Select) usedSelect = false;
            // Keep long chords like loot highlighting visible, not covered by help.
            if ((held & ~Select) || !pad.still()) usedSelect = true;
            guide = !usedSelect && pad.time - selectTime >= guideDelay;
            highlight = (held & R1) != 0;
            if ((pressed & L3) && held == (Select | L3) && pad.centered()) {
                walk = !walk;
            } else if (pressed & R2) emit(SDL_SCANCODE_F4);
            else if (pressed & L2) emit(SDL_SCANCODE_F5);
            else if (pressed & L1) emit(SDL_SCANCODE_TAB);
            else if (pressed & X) emit(SDL_SCANCODE_1);
            else if (pressed & A) emit(SDL_SCANCODE_2);
            else if (pressed & B) emit(SDL_SCANCODE_3);
            else if (pressed & Y) {
                // One chord starts and ends a fight; in a conversation it's
                // reply 4. Never sent as a key, so it can't outlive the turn.
                if (screen == Screen::World) return Command::EnterCombat;
                if (screen == Screen::Turn) return Command::LeaveCombat;
                if (screen == Screen::Menu) emit(SDL_SCANCODE_4);
            } else if (pressed & StickUp) emit(SDL_SCANCODE_C);
            else if (pressed & StickDown) emit(SDL_SCANCODE_I);
            else if (pressed & StickLeft) emit(SDL_SCANCODE_S);
            else if (pressed & StickRight) emit(SDL_SCANCODE_P);
            else if (rpu && (pressed & Up)) emit(SDL_SCANCODE_R);
            else if (rpu && (pressed & Down)) emit(SDL_SCANCODE_G);
            else if (rpu && (pressed & Left)) emit(SDL_SCANCODE_H);
            else if (rpu && (pressed & Right)) emit(SDL_SCANCODE_F);
            return Command::None;
        }
        dpadEnabled = !slotList;
        // Y on the Walk map means run. Keep that press from ending a turn,
        // confirming a menu or answering after a mode change: release first.
        if (walk && screen == Screen::World && (pressed & Y)) {
            suppressed |= Y;
            held &= ~Y;
            pressed &= ~Y;
        }
        clicks |= pressed & (A | B);
        // L3 is out and R3 is in everywhere. Menus have their own zoom.
        if (screen != Screen::Menu) zoomWorld(pressed);
        else if (pressed & R3) uiZoom = !uiZoom;
        else if (pressed & L3) uiZoom = false;
        if (pressed & Start) emit(SDL_SCANCODE_ESCAPE);
        else if (pressed & X) emit(SDL_SCANCODE_I);
        else if ((pressed & Y) && !(held & (L2 | R2))) {
            if (screen == Screen::Turn) return Command::EndTurn;
            if (screen == Screen::Menu) emit(SDL_SCANCODE_RETURN);
        } else if (pressed & L1) {
            emit(SDL_SCANCODE_HOME);
            recenter = true;
        } else if (pressed & L2) emit(SDL_SCANCODE_B);
        else if (pressed & R2) emit(SDL_SCANCODE_N);

        Keys arrows = slotList ? directions | stick : stick;
        Keys move = repeat(held & arrows, pressed, pad.time,
            screen == Screen::Menu ? firstRepeat : repeatPeriod);
        if (move & (Up | StickUp)) emit(SDL_SCANCODE_UP);
        else if (move & (Down | StickDown)) emit(SDL_SCANCODE_DOWN);
        if (move & (Left | StickLeft)) emit(SDL_SCANCODE_LEFT);
        else if (move & (Right | StickRight)) emit(SDL_SCANCODE_RIGHT);
        return Command::None;
    }
};

} // namespace fallout::thumb
