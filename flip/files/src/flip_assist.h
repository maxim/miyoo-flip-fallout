#pragma once

// The pad and overlay share the same calculations without calling the
// engine or allocating memory.

#include "flip_controls.h"
#include "flip_pad.h"
#include "kb.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace fallout::assist {

// ---------------------------------------------------------------------------
// Message toast: the newest HUD monitor messages, mirrored at 2x for a few
// seconds. Only text and arrival time are kept; the overlay decides when the
// map is visible enough to show them.
constexpr Uint32 kToastMs = 3500;
constexpr Uint32 kToastFadeMs = 600;
constexpr int kToastMessages = 4;
constexpr int kToastChars = 160;

struct Toast {
    struct Entry {
        char text[kToastChars];
        Uint32 at;
    };
    Entry entry[kToastMessages] {};
    int head = 0; // next write position
    int count = 0;
    unsigned serial = 0;

    void add(const char* message, Uint32 now)
    {
        if (message == nullptr) return;
        // Collapse whitespace and newlines into single spaces.
        char text[kToastChars];
        int length = 0;
        bool space = true;
        for (const char* p = message; *p != '\0' && length < kToastChars - 1; ++p) {
            const unsigned char ch = static_cast<unsigned char>(*p);
            if (ch == ' ' || ch == '\n' || ch == '\r' || ch == '\t') {
                if (!space) text[length++] = ' ';
                space = true;
            } else {
                text[length++] = static_cast<char>(ch);
                space = false;
            }
        }
        while (length > 0 && text[length - 1] == ' ') length--;
        text[length] = '\0';
        if (length == 0) return;
        // The same line repeated at once (e.g. hovering) only refreshes it.
        if (count > 0) {
            Entry& last = entry[(head + kToastMessages - 1) % kToastMessages];
            if (std::strcmp(last.text, text) == 0 && now - last.at < kToastMs) {
                last.at = now;
                serial++;
                return;
            }
        }
        Entry& e = entry[head];
        std::memcpy(e.text, text, length + 1);
        e.at = now;
        head = (head + 1) % kToastMessages;
        count = std::min(count + 1, kToastMessages);
        serial++;
    }

    void clear()
    {
        count = 0;
        serial++;
    }

    // Live entries, oldest first, at most `capacity` of the newest.
    int live(Uint32 now, const Entry** out, int capacity) const
    {
        int n = 0;
        const Entry* newest[kToastMessages];
        for (int i = 0; i < count && n < capacity; i++) {
            const Entry& e = entry[(head + kToastMessages - 1 - i) % kToastMessages];
            if (now - e.at >= kToastMs) break; // older ones are older still
            newest[n++] = &e;
        }
        for (int i = 0; i < n; i++) out[i] = newest[n - 1 - i];
        return n;
    }

    static int alpha(Uint32 age)
    {
        if (age >= kToastMs) return 0;
        const Uint32 left = kToastMs - age;
        return left >= kToastFadeMs ? 255 : static_cast<int>(255 * left / kToastFadeMs);
    }
};

// ---------------------------------------------------------------------------
// Zoom feedback: "ZOOM 1.5x" for a moment after every world L3 or R3.
struct ZoomBadge {
    static constexpr Uint32 kMs = 1200, kFadeMs = 300;
    bool shown = false;
    Uint32 at = 0;

    void show(Uint32 now)
    {
        shown = true;
        at = now;
    }

    int alpha(Uint32 now) const
    {
        const Uint32 age = now - at;
        if (!shown || age >= kMs) return 0;
        const Uint32 left = kMs - age;
        return left >= kFadeMs ? 255 : static_cast<int>(255 * left / kFadeMs);
    }
};

// ---------------------------------------------------------------------------
// Battery: low-battery badge policy and sysfs value parsing.
constexpr int kLowBattery = 15;
constexpr Uint32 kBatteryPollMs = 30000;

struct Battery {
    int percent = -1; // unknown
    bool charging = false;
    Uint32 next = 0;
    bool polled = false;

    bool low() const { return percent >= 0 && percent <= kLowBattery && !charging; }
    bool due(Uint32 now) const { return !polled || static_cast<int>(now - next) >= 0; }
    void schedule(Uint32 now)
    {
        polled = true;
        next = now + kBatteryPollMs;
    }
};

// "Charging" and "Full" mean external power; "Discharging", "Not charging"
// and "Unknown" don't hide the badge.
inline bool batteryCharging(const char* status)
{
    if (status == nullptr) return false;
    while (*status == ' ') status++;
    return std::strncmp(status, "Charging", 8) == 0 || std::strncmp(status, "Full", 4) == 0;
}

inline int batteryPercent(const char* capacity)
{
    if (capacity == nullptr) return -1;
    int value = 0, digits = 0;
    while (*capacity == ' ') capacity++;
    for (; *capacity >= '0' && *capacity <= '9' && digits < 4; ++capacity, ++digits) value = value * 10 + (*capacity - '0');
    if (digits == 0 || value > 100) return -1;
    return value;
}

// ---------------------------------------------------------------------------
// Smart interact ranking. Lower is better: hex distance first, then the
// direction the player faces, then a small penalty for generic scenery.
constexpr int kSmartRadius = 6;
constexpr int kSmartTargets = 6;

enum Verb {
    kVerbNone,
    kVerbTalk,
    kVerbLoot, // dead critter
    kVerbOpen, // container or closed door
    kVerbTake, // ground item
    kVerbUse, // ladder, stairs, elevator, usable scenery
};

inline const char* verbLabel(int verb)
{
    switch (verb) {
    case kVerbTalk: return "Talk";
    case kVerbLoot: return "Loot";
    case kVerbOpen: return "Open";
    case kVerbTake: return "Take";
    case kVerbUse: return "Use";
    default: return "";
    }
}

// Rotation difference on the six-sided hex compass: 0 (ahead) .. 3 (behind).
inline int facingDifference(int facing, int toward)
{
    const int d = ((toward - facing) % 6 + 6) % 6;
    return d > 3 ? 6 - d : d;
}

// Smart interact starts with a D-pad stride and lasts, at any zoom, until
// the pointer or a pan takes over or the map stops being for walking (combat,
// another cursor mode). Menus only hide it: back on the map, what's near is
// offered again right away.
inline bool smartActive(bool active, bool walking, bool steering, thumb::Screen screen, bool walkMode)
{
    if (screen == thumb::Screen::Menu) return active;
    return screen == thumb::Screen::World && walkMode && !steering && (active || walking);
}

inline int smartScore(int distance, int facingDiff, bool generic)
{
    return distance * 4 + facingDiff * 3 + (generic ? 6 : 0);
}

// ---------------------------------------------------------------------------
// Adding caps to one offer has the same effect as withdrawing them from
// the other. Zero means this move can't bring the tables closer together.
inline int barterChange(int offer, int request, bool fromPlayer, bool fromPack)
{
    return std::max(0, fromPlayer == fromPack ? request - offer : offer - request);
}

inline const char* barterQuickLabel(int pane, int offer, int request, int availableCaps)
{
    // Left to right: player pack, player offer, merchant offer, merchant pack.
    const int change = barterChange(offer, request, pane < 2, pane == 0 || pane == 3);
    return change > 0 && change <= availableCaps ? "Exact" : "All";
}

constexpr int kPipBottomBezel = 446;

// Row-major inventory grids. Both indexes are measured in items, not rows.
// Keep the native scroller's offset, including a partially filled last row.
struct ScrollGrid {
    int totalItems;
    int columns;
    int visibleRows;
    int& scrollOffset;
    int& selectedIndex;

    void clamp()
    {
        if (totalItems <= 0) {
            selectedIndex = -1;
            scrollOffset = 0;
            return;
        }
        selectedIndex = std::clamp(selectedIndex, 0, totalItems - 1);
        const int lastRow = (totalItems - 1) / columns;
        const int row = selectedIndex / columns;
        const int first = std::max(0, row - visibleRows + 1);
        const int last = std::min(row, std::max(0, lastRow - visibleRows + 1));
        scrollOffset = std::clamp(scrollOffset / columns, first, last) * columns;
    }

    void moveVertical(int dy)
    {
        clamp();
        selectedIndex += dy * columns;
        clamp();
    }

    int moveHorizontal(int dx)
    {
        clamp();
        if (selectedIndex < 0) return (dx > 0) - (dx < 0);
        const int col = selectedIndex % columns + dx;
        if (col < 0) return -1;
        if (col >= columns || selectedIndex + dx >= totalItems) return 1;
        selectedIndex += dx;
        return 0;
    }

    void page(int dir)
    {
        clamp();
        const int step = dir * visibleRows * columns;
        selectedIndex += step;
        scrollOffset += step;
        clamp();
    }

    int visibleSlot() const { return selectedIndex - scrollOffset; }
};

// Modal pickers (Aimed Shot, Skilldex): column-major entries; up/down
// wrap inside the column, left/right swap columns at the same row.
inline int pickerMove(int slot, int count, int rows, int dx, int dy)
{
    if (count <= 0) return 0;
    if (rows <= 0 || rows > count) rows = count;
    const int columns = (count + rows - 1) / rows;
    int column = std::clamp(slot, 0, count - 1) / rows;
    int row = std::clamp(slot, 0, count - 1) % rows;
    if (dx && columns > 1) {
        column = ((column + dx) % columns + columns) % columns;
        row = std::min(row, std::min(rows, count - column * rows) - 1);
    }
    if (dy) {
        const int n = std::min(rows, count - column * rows);
        row = ((row + dy) % n + n) % n;
    }
    return column * rows + row;
}

// First D-pad press opts in, like the dialogue reader: down or left starts
// at the first entry, up at the bottom of the first column, right at the
// top of the second column.
inline int pickerStart(int count, int rows, int dx, int dy = 0)
{
    if (count <= 0) return 0;
    if (rows <= 0 || rows > count) rows = count;
    if (dx > 0 && count > rows) return rows;
    if (dy < 0 && !dx) return rows - 1;
    return 0;
}

// Quick panels: a Select tap on the map lists them, A or Y sends the key.
// Below them, one row for each kind of healing item you carry.
struct Panel {
    const char* name;
    int key;
};
constexpr Panel kPanels[] = {
    { "Skilldex", KEY_LOWERCASE_S },
    { "Pip-Boy", KEY_LOWERCASE_P },
    { "Character", KEY_LOWERCASE_C },
    { "Local Map", KEY_TAB },
};
constexpr int kPanelCount = sizeof(kPanels) / sizeof(kPanels[0]);
constexpr int kHealingKinds = 3; // stimpaks, super stimpaks, healing powder
// Everything that would act on the map underneath. L3 and R3 still zoom.
constexpr thumb::Keys kPanelCapture = thumb::directions | thumb::stick | thumb::A | thumb::B | thumb::X | thumb::Y
    | thumb::L1 | thumb::R1 | thumb::L2 | thumb::R2 | thumb::Start | thumb::Select;

// "the eyes" -> "Eyes" for the enlarged readout.
inline void displayName(char* out, size_t size, const char* name)
{
    if (out == nullptr || size == 0) return;
    out[0] = '\0';
    if (name == nullptr) return;
    if ((name[0] == 't' || name[0] == 'T') && name[1] == 'h' && name[2] == 'e' && name[3] == ' ') name += 4;
    std::snprintf(out, size, "%s", name);
    if (out[0] >= 'a' && out[0] <= 'z') out[0] = static_cast<char>(out[0] - 'a' + 'A');
}

// Smart-interact target name from objectGetName(): printable ASCII only,
// whitespace collapsed and trimmed. Missing names and CE's "Error"
// placeholder leave it empty, so the label shows just the verb.
inline void targetName(char* out, size_t size, const char* name)
{
    if (out == nullptr || size == 0) return;
    out[0] = '\0';
    if (name == nullptr) return;
    size_t n = 0;
    for (const char* p = name; *p != '\0' && n < size - 1; ++p) {
        unsigned char ch = static_cast<unsigned char>(*p);
        if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
        if (ch < 32 || ch > 126) continue;
        if (ch == ' ' && (n == 0 || out[n - 1] == ' ')) continue;
        out[n++] = static_cast<char>(ch);
    }
    while (n > 0 && out[n - 1] == ' ') n--;
    out[n] = '\0';
    if (std::strcmp(out, "Error") == 0) out[0] = '\0';
}

// Hold-to-repeat with a delay; reports when the hold has lasted long
// enough to switch to coarse steps.
struct Repeater {
    unsigned held = 0;
    Uint32 start = 0;
    Uint32 next = 0;
    static constexpr Uint32 kFirst = 330, kPeriod = 70, kCoarseAfter = 1400;

    bool fire(unsigned keys, Uint32 now)
    {
        if (keys != held) {
            held = keys;
            start = now;
            next = now + kFirst;
            return keys != 0;
        }
        if (!keys || static_cast<int>(now - next) < 0) return false;
        next = now + kPeriod;
        return true;
    }
    bool coarse(Uint32 now) const { return held && now - start >= kCoarseAfter; }
};

// One poll of the quick panels: the chosen slot, kFlipPickCancel or
// kFlipPickNone. Moving the pointer goes back to the map.
inline int panelsPick(int& slot, int count, Repeater& repeat, const thumb::Input& now, thumb::Keys pressed)
{
    using namespace thumb;
    if (!now.centered() || (pressed & (B | Start | Select))) return kFlipPickCancel;
    if (pressed & (A | Y)) return slot;
    const Keys vertical = now.keys & (Up | Down);
    if (repeat.fire(vertical == Up || vertical == Down ? vertical : 0, now.time)) {
        slot = pickerMove(slot, count, count, 0, vertical == Up ? -1 : 1);
    }
    return kFlipPickNone;
}

// ---------------------------------------------------------------------------
// World map.

// The next place in the town list. Single steps wrap around; pages stop at the
// ends. With nothing selected (-1), start at the end you'd come from.
inline int placeStep(int slot, int count, int by)
{
    if (count <= 0) return -1;
    if (slot < 0) return by > 0 ? 0 : count - 1;
    if (by == 1 || by == -1) return (slot + by + count) % count;
    return std::clamp(slot + by, 0, count - 1);
}

// Whether a map view of this size has room for both ends of a trip.
constexpr bool tripFits(SDL_Point from, SDL_Point to, SDL_Point view, int margin)
{
    return std::max(from.x, to.x) - std::min(from.x, to.x) <= view.x - 2 * margin
        && std::max(from.y, to.y) - std::min(from.y, to.y) <= view.y - 2 * margin;
}

// One frame of an eased scroll: fast at first, and never short of the end.
constexpr int glideStep(int from, int to)
{
    const int left = to - from;
    return from + (left > 0 ? (left + 4) / 5 : (left - 4) / 5);
}

// How many travel updates a trip takes, or -1 when something is in the way.
// This is wmPartyInitWalking() and wmPartyWalkingStep(): a straight line of
// pixels, where rough terrain skips up to three steps out of four. An update
// makes `steps` steps: one on foot, several in the car.
template <class Difficulty, class Blocked>
int tripUpdates(SDL_Point at, SDL_Point to, int steps, Difficulty difficulty, Blocked blocked)
{
    const int dx = std::abs(to.x - at.x), dy = std::abs(to.y - at.y);
    const int sx = to.x < at.x ? -1 : 1, sy = to.y < at.y ? -1 : 1;
    const int across = std::min(dx, dy);
    int left = std::max(dx, dy);
    int delta = 2 * across - left;
    const int straight = 2 * across, diagonal = 2 * (across - left);
    int taken = 0;
    for (int counter = 1; left > 0; counter = counter % 4 + 1) {
        taken++;
        const int rough = std::max(1, difficulty(at));
        if (rough > 4) return -1; // CE would never move again
        if (counter < rough) continue;
        if (delta >= 0) {
            at = { at.x + sx, at.y + sy };
            delta += diagonal;
        } else {
            at = dx < dy ? SDL_Point { at.x, at.y + sy } : SDL_Point { at.x + sx, at.y };
            delta += straight;
        }
        if (blocked(at)) return -1;
        left--;
    }
    return (taken + steps - 1) / steps;
}

inline void tripTime(char* out, size_t size, double hours)
{
    const int days = static_cast<int>(hours / 24 + .5);
    const int whole = std::max(1, static_cast<int>(hours + .5));
    if (hours < 24) std::snprintf(out, size, "about %d hour%s", whole, whole == 1 ? "" : "s");
    else std::snprintf(out, size, "about %d day%s", days, days == 1 ? "" : "s");
}

// Filter before any modal consumes part of a system shortcut. Repeaters
// also read held bits directly, so suppressing just press edges isn't enough.
struct SystemChords {
    thumb::Keys blocked = 0;

    thumb::Keys filter(thumb::Keys raw)
    {
        using namespace thumb;
        blocked &= raw;
        if (((raw & Start) && (raw & (L1 | R1 | Select)))
            || ((raw & (L2 | R2)) == (L2 | R2))) {
            blocked |= raw;
        }
        return raw & ~blocked;
    }
};

// The title screen is also the cursor calibration surface. Preserve
// diagonals, horizontal motion and all fine-mode nudges until opt-in.
inline bool menuOptIn(const thumb::Input& now, thumb::Keys pressed, bool fine)
{
    using namespace thumb;
    return !fine && now.centered() && (now.keys == Up || now.keys == Down) && (pressed & directions);
}

// Capture only bindings owned by this modal. Save/Load keeps its native
// arrow repeat, and A remains a mouse click on the character sheet.
inline thumb::Keys modalCapture(FlipKeyKind kind)
{
    using namespace thumb;
    switch (kind) {
    case FlipKeyKind::CharacterSheet: return B | Y | directions | L1 | R1;
    case FlipKeyKind::CharacterCreation: return B | X | Y | directions | L1 | R1;
    case FlipKeyKind::DialogReview: return B | Up | Down;
    case FlipKeyKind::PerkDialog: return A | B | Y | Up | Down | L2 | R2;
    case FlipKeyKind::RestInterrupt: return B;
    case FlipKeyKind::CharacterPicker: return A | B | X | Y | directions;
    case FlipKeyKind::None: return 0;
    default: return A | B | Y;
    }
}

inline int modalEvent(FlipKeyKind kind, thumb::Keys pressed, thumb::Keys held, Repeater& repeat, Uint32 time)
{
    using namespace thumb;
    const Keys capture = modalCapture(kind);
    const Keys down = pressed & capture;
    if (down & B) return kind == FlipKeyKind::ConfirmOk ? KEY_RETURN : KEY_ESCAPE;
    if ((down & Y) && kind == FlipKeyKind::Automap) return KEY_LOWERCASE_S;
    if (kind == FlipKeyKind::CharacterPicker) {
        if (down & A) return KEY_LOWERCASE_T; // take
        if (down & X) return KEY_LOWERCASE_M; // modify
        if (down & Y) return KEY_LOWERCASE_C; // create
    }
    if (down & X) return KEY_LOWERCASE_N; // the new character's name
    if (down & (A | Y)) return KEY_RETURN;
    if (down & (L1 | R1)) return KEY_TAB;
    const Keys move = held & capture & (directions | L2 | R2);
    if (!repeat.fire(move, time)) return -1;
    switch (move) {
    case Up: return KEY_ARROW_UP;
    case Down: return KEY_ARROW_DOWN;
    case Left: return KEY_ARROW_LEFT;
    case Right: return KEY_ARROW_RIGHT;
    case L2: return KEY_PAGE_UP;
    case R2: return KEY_PAGE_DOWN;
    default: return -1;
    }
}

// ---------------------------------------------------------------------------
// Default description for a new save: "<place> Day N", truncated to fit
// the engine's description field (size includes the terminator).
inline void saveName(char* out, size_t size, const char* place, int day)
{
    if (out == nullptr || size == 0) return;
    out[0] = '\0';
    char suffix[16];
    std::snprintf(suffix, sizeof(suffix), "Day %d", std::max(day, 1));
    const size_t suffixLength = std::strlen(suffix);
    if (suffixLength + 1 > size) return;
    char name[64] {};
    if (place != nullptr) {
        // Trim and drop characters the description field can't show well.
        size_t n = 0;
        for (const char* p = place; *p != '\0' && n < sizeof(name) - 1; ++p) {
            const unsigned char ch = static_cast<unsigned char>(*p);
            if (ch < 32 || ch > 126) continue;
            if (ch == ' ' && (n == 0 || name[n - 1] == ' ')) continue;
            name[n++] = static_cast<char>(ch);
        }
        while (n > 0 && name[n - 1] == ' ') n--;
        name[n] = '\0';
        // Room for the place, a space and the suffix.
        const size_t room = size - 1 - suffixLength;
        if (n + 1 > room) {
            n = room > 1 ? room - 1 : 0;
            while (n > 0 && name[n - 1] == ' ') n--;
            name[n] = '\0';
        }
    }
    if (name[0] != '\0') std::snprintf(out, size, "%s %s", name, suffix);
    else std::snprintf(out, size, "%s", suffix);
}

} // namespace fallout::assist
