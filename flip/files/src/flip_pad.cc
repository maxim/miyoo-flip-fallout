// The native pad supplies the same game events as a mouse and
// keyboard, except combat actions, which are only valid in the actual play loops.
#include "flip_pad.h"
#include "flip_assist_engine.h"
#include "flip_controls.h"
#include "flip_guide.h"
#include "flip_hud.h"
#include "flip_keyboard.h"
#include "flip_place.h"
#include "flip_view.h"

#include "animation.h"
#include "combat.h"
#include "critter.h"
#include "game.h"
#include "game_mouse.h"
#include "game_movie.h"
#include "input.h"
#include "interface.h"
#include "inventory.h"
#include "kb.h"
#include "map.h"
#include "mouse.h"
#include "movie.h"
#include "object.h"
#include "scheduler.h"
#include "stat.h"
#include "svga.h"
#include "tile.h"
#include "win32.h"
#include "window_manager.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <utility>

namespace fallout {
namespace {
using namespace thumb;
SDL_Joystick* pad = nullptr;
Controls controls;
assist::SystemChords systemChords;
Motion motion;
bool playing = false;
bool playPoll = false; // the next poll is the world's own
bool inPlay = false; // the last one was
bool previousWorld = false;
bool centerSticks = false;
// Pointer facts for the zoomed camera: moving it now (stick or D-pad
// cursor), used since the player last walked, and manual panning.
bool pointerSteering = false;
bool pointerActive = false;
bool panning = false;
Command pending = Command::None;

// Handheld assists. Object pointers below are only compared or re-validated
// against a fresh query before use; the overlay draws cached rectangles.
assist::Toast toast;
assist::Battery battery;
assist::ZoomBadge zoomBadge;
struct ViewTransform {
    bool full = true;
    SDL_Rect src { 0, 0, 640, 480 };
    SDL_Rect dst { 0, 0, 640, 480 };
    SDL_Rect indicators {}; // docked status strip, output pixels
} view;

// Walk-mode smart interact: A acts on the marked object, L1 cycles.
struct Smart {
    assist::Target list[assist::kSmartTargets] {};
    int count = 0;
    int index = 0;
    Object* chosen = nullptr; // picked with L1, kept until the player moves
    int chosenTile = -1;
    int tile = -1;
    Uint32 at = 0;
    bool walkActive = false; // see assist::smartActive; outlives menus
    Object* pending = nullptr;
    int pendingVerb = assist::kVerbNone;
    Uint32 pendingAt = 0;
};
Smart smart;

// Combat: L1 moves the crosshair without attacking.
struct Aim {
    Object* pending = nullptr;
    Object* last = nullptr;
    Uint32 pendingAt = 0;
};
Aim aim;
assist::Readout readout;
Uint32 readoutAt = 0;
constexpr Uint32 kPendingMs = 600;

struct PickerState {
    bool open = false;
    bool fresh = false;
    bool active = false;
    int slot = 0;
    int result = kFlipPickNone;
    FlipPicker spec {};
    assist::Repeater repeat;
};
PickerState picker;

// The one picker that isn't modal: the map keeps running underneath.
bool panelsOpen()
{
    return picker.open && picker.spec.kind == FlipPickerKind::QuickPanels;
}
int panelKey = -1; // chosen in this play poll

// The healing items listed below the panels. Using one leaves the list open
// for the next, like the inventory, and in a fight one visit is paid once.
struct HealingRows {
    assist::Healing item[assist::kHealingKinds];
    int count = 0;
    int chosen = -1; // in this play poll
    bool paid = false;
};
HealingRows healing;

void closePanels()
{
    if (panelsOpen()) flipPickerClose();
}

struct Nav {
    bool open = false;
    bool polling = false;
    bool fresh = false;
    bool pointer = false; // the stick has moved the pointer here
    bool springing = false; // still out when Y took everything: that's not pointing
    Keys blocked = 0;
    FlipNavState state {};
    FlipNavCmd pending = FlipNavCmd::None;
    assist::Repeater repeat;
};
Nav nav;

struct KeyScope {
    FlipKeyKind kind = FlipKeyKind::None;
    bool polling = false;
    bool visible = false;
    bool engaged = false;
    int event = -1;
    bool fresh = true;
    Keys blocked = 0;
    assist::Repeater repeat;
};
constexpr int kKeyDepth = 4;
KeyScope scopes[kKeyDepth];
int scopeDepth = 0;
int skippedScopes = 0;

bool keyScopeActive()
{
    return scopeDepth > 0 && !skippedScopes;
}

// The on-screen keyboard, open for as long as some text box is.
struct Typing {
    bool open = false;
    int pictures = 0; // enlarged game text above the board, see flipKeyboardView
    SDL_Rect src[2] {};
    SDL_Rect dst[2] {};
    keyboard::Keyboard board;
};
Typing typing;

void openKeyboard(keyboard::Field field)
{
    typing = {};
    typing.open = true;
    typing.board.field = field;
}

void closeKeyboard()
{
    if (!typing.open) return;
    typing = {};
    // Whatever was underneath must not act on a button or stick still held.
    nav.fresh = true;
    if (keyScopeActive()) scopes[scopeDepth - 1].fresh = true;
    centerSticks = true;
    motion = {};
    motion.last = SDL_GetTicks();
}

// The question box can go away between two polls.
bool typingShown()
{
    SDL_Rect answer, question;
    return typing.open
        && (typing.board.field != keyboard::Field::Question || gameDialogFlipAsking(answer, question));
}

bool counterOpen = false;
assist::Repeater counterRepeat;

// CE redraws only dirty rectangles. Refresh the map when the walking
// outlines appear, disappear or need new sight lines, not on every frame.
int highlightTile = -1;
void setWalkHighlights(int tile)
{
    if (highlightTile == tile) return;
    highlightTile = tile;
    tileWindowRefresh();
}

// Buttons and axes match the Flip's raw SDL joystick order, not its positional
// Xbox layout. Ignore the guide button (owned by spruce).
Input readPad()
{
    Keys keys = 0;
    for (int i = 0; i <= 10; ++i) {
        if (i != 8 && SDL_JoystickGetButton(pad, i)) keys |= 1u << i;
    }
    keys |= static_cast<Keys>(SDL_JoystickGetHat(pad, 0)) << 13;
    if (SDL_JoystickGetAxis(pad, 2) > triggerThreshold) keys |= L2;
    if (SDL_JoystickGetAxis(pad, 5) > triggerThreshold) keys |= R2;
    int rx = SDL_JoystickGetAxis(pad, 3), ry = SDL_JoystickGetAxis(pad, 4);
    int lx = SDL_JoystickGetAxis(pad, 0), ly = SDL_JoystickGetAxis(pad, 1);
    // Select shortcuts always use the physical RIGHT stick. Don't
    // reinterpret a held shortcut as pointer movement on release.
    if (controls.walk && !(keys & Select)) {
        std::swap(lx, rx);
        std::swap(ly, ry);
    }
    Input pointer { keys, lx, ly, SDL_GetTicks() };
    Input pan { keys, rx, ry, pointer.time };
    const bool stirred = !pointer.centered() || !pan.centered();
    if (pointer.centered() && pan.centered()) centerSticks = false;
    if (centerSticks && !(keys & Select)) rx = ry = 0;
    if (controls.walk && ((keys & Select) || centerSticks)) lx = ly = 0;
    if (rx < -panThreshold) keys |= StickLeft;
    if (rx > panThreshold) keys |= StickRight;
    if (ry < -panThreshold) keys |= StickUp;
    if (ry > panThreshold) keys |= StickDown;
    return { keys, lx, ly, pointer.time, stirred };
}

// Without the keys of a system chord. Those disappear while still held, which
// must not pass for the end of an R1 or Select tap.
Input readFiltered()
{
    Input now = readPad();
    now.keys = systemChords.filter(now.keys);
    if (systemChords.blocked) controls.cancelTaps();
    return now;
}

bool worldVisible()
{
    constexpr auto mapModes = GameMode::kCombat | GameMode::kPlayerTurn;
    // Aimed Shot and message boxes open over the map without a mode of their
    // own. They are menus for the pad and the view.
    return playing && (!picker.open || panelsOpen()) && scopeDepth == 0 && (GameMode::getCurrentGameMode() & ~mapModes) == GameMode::kNone
        && gameGetState() != GameState::DialogActive && !isoIsDisabled() && !_moviePlaying();
}

void sendKey(SDL_Scancode code, bool down)
{
    SDL_Event e {};
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.keysym.scancode = code;
    e.key.keysym.sym = SDL_GetKeyFromScancode(code);
    e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    SDL_PushEvent(&e);
}

void tap(SDL_Scancode code)
{
    sendKey(code, true);
    sendKey(code, false);
}

SDL_Scancode highlightKey()
{
    return controls.rpu ? SDL_SCANCODE_LSHIFT : SDL_SCANCODE_LCTRL;
}

void clickHook(Uint8 button, bool down)
{
    // Let CE run the regular sfall click hook. Actual pointer and button state
    // come from flipReadPointer: SDL_PushEvent does not change device state.
    SDL_Event event {};
    event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    event.button.button = button;
    event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
    SDL_PushEvent(&event);
}
// Handheld reply reader. Up, Down or a zoom step (stepDialogZoom) inside the
// talk loop's own reply list opts in; A answers with the game's number key for
// that reply; B or another step returns to the pointer. Nothing here edits options.
struct DialogReader {
    bool active = false;
    bool declined = false; // Up and Down move the pointer until the next reply list
    bool visible = false;
    bool answered = false;
    unsigned serial = 0;
    int slot = 0;
    Uint32 armed = 0;
    Uint32 repeatAt = 0;
    Keys blocked = 0;
    SDL_Rect crop {};
    FlipDialogChoices choices {};
};
DialogReader reader;
FlipDialogCmd dialogCmd = FlipDialogCmd::None;
constexpr Uint32 readerArmMs = 300, readerFirstRepeat = 380, readerRepeat = 150;

SDL_Rect readerCrop(const FlipDialogChoices& c)
{
    const int width = screenGetWidth(), height = screenGetHeight();
    int left = std::min(c.reply.x, c.options.x) - 4;
    int top = std::min(c.reply.y, c.options.y) - 4;
    int right = std::max(c.reply.x + c.reply.w, c.options.x + c.options.w) + 4;
    int bottom = std::max(c.reply.y + c.reply.h, c.options.y + c.options.h) + 4;
    int w = std::max(right - left, (bottom - top) * 4 / 3);
    w = std::min(w, width);
    int h = std::min(w * 3 / 4, height);
    int x = std::clamp((left + right - w) / 2, 0, width - w);
    int y = std::clamp((top + bottom - h) / 2, 0, height - h);
    return { x, y, w, h };
}

// Buttons held across a zoom change have to be pressed again to do anything.
// The selected reply stays, so zooming back in returns to it.
void setDialogZoom(DialogZoom level, const Input& now)
{
    controls.uiZoom = level == DialogZoom::Double;
    reader.active = reader.visible = level == DialogZoom::Reader;
    if (!reader.active) reader.declined = true;
    reader.blocked = now.keys & (directions | A | B);
    reader.repeatAt = now.time + readerFirstRepeat;
    controls.suppressed |= reader.blocked;
}

// Runs before Controls::update. Consumed keys are suppressed until released,
// so none of them can later click, nudge or answer by accident.
void dialogReader(const Input& now)
{
    if (!gameDialogFlipLive()) {
        reader = {};
        return;
    }
    FlipDialogChoices next;
    if (keyScopeActive() || picker.open || !gameDialogFlipChoices(next) || keyboardIsDisabled()) {
        reader.visible = false;
        return;
    }
    // The normal menu mapping would send b/n/i. Queue a single, guarded
    // action instead; only the talk loop may open another CE window.
    if (!(now.keys & (Select | Start)) && (now.keys & (L2 | R2)) != (L2 | R2)) {
        const Keys extras = now.keys & (L2 | R2 | X | (next.canAsk ? Y : 0));
        const Keys down = extras & ~controls.previous & ~controls.suppressed;
        controls.suppressed |= extras;
        if (down == L2 && next.canBarter) dialogCmd = FlipDialogCmd::Barter;
        if (down == R2 && next.canReview) dialogCmd = FlipDialogCmd::Review;
        if (down == X && next.canCombatControl) dialogCmd = FlipDialogCmd::CombatControl;
        if (down == Y && next.canAsk) dialogCmd = FlipDialogCmd::Ask;
        if (dialogCmd != FlipDialogCmd::None) {
            controls.suppressed |= now.keys & (A | B | directions);
            reader.visible = false;
            return;
        }
    }
    const bool replies = next.count > 0;
    if (!replies) {
        reader.visible = false;
    } else {
        if (next.serial != reader.serial) {
            reader.serial = next.serial;
            reader.declined = reader.answered = false;
            reader.slot = 0;
            reader.armed = now.time + readerArmMs;
        }
        reader.choices = next;
        reader.crop = readerCrop(next);
        reader.slot = std::clamp(reader.slot, 0, next.count - 1);
        // A child screen can leave zoom enabled and the D-pad repeating.
        if (reader.active && !reader.visible) setDialogZoom(DialogZoom::Reader, now);
    }
    reader.blocked &= now.keys;
    controls.suppressed |= reader.blocked;
    const Keys pressed = now.keys & ~controls.previous & ~controls.suppressed;
    const bool reading = replies && reader.active;
    // Select chords keep their original meaning, including replies 1-4.
    if (now.keys & Select) {
        reader.visible = reading && !controls.uiZoom;
        return;
    }

    const DialogZoom zoom = controls.uiZoom ? DialogZoom::Double : reading ? DialogZoom::Reader : DialogZoom::Full;
    // Zooming lets go of held buttons, and letting go of A on a reply answers it.
    const DialogZoom wanted = controls.clicks ? zoom : stepDialogZoom(zoom, pressed, replies);
    // Keep Controls::update from also toggling the ordinary menu zoom.
    controls.suppressed |= now.keys & (L3 | R3);
    if (wanted != zoom) {
        setDialogZoom(wanted, now);
        return;
    }
    if (!replies) return;

    if (!reader.active) {
        reader.visible = false;
        if (reader.declined || !(pressed & (Up | Down)) || (now.keys & ~(Up | Down))) return;
        reader.active = true;
        reader.slot = (pressed & Up) ? next.count - 1 : 0;
        reader.repeatAt = now.time + readerFirstRepeat;
        controls.uiZoom = false;
        controls.suppressed |= now.keys & directions;
        reader.visible = true;
        return;
    }
    controls.suppressed |= now.keys & (directions | A | B);
    const Keys vertical = now.keys & ~reader.blocked & (Up | Down);
    int step = 0;
    if (pressed & (Up | Down)) {
        step = (pressed & Up) ? -1 : 1;
        reader.repeatAt = now.time + readerFirstRepeat;
    } else if ((vertical == Up || vertical == Down) && int(now.time - reader.repeatAt) >= 0) {
        step = vertical == Up ? -1 : 1;
        reader.repeatAt = now.time + readerRepeat;
    }
    reader.slot = std::clamp(reader.slot + step, 0, next.count - 1);
    if (pressed & Left) tap(SDL_SCANCODE_UP);
    else if (pressed & Right) tap(SDL_SCANCODE_DOWN);
    // One answer per reply list, and never within the first moments of one.
    if (reader.visible && !controls.uiZoom && (pressed & A) && !reader.answered && int(now.time - reader.armed) >= 0) {
        reader.answered = true;
        tap(static_cast<SDL_Scancode>(SDL_SCANCODE_1 + next.option[reader.slot]));
    }
    reader.visible = !controls.uiZoom;
}

void drawReader(SDL_Renderer* renderer)
{
    SDL_Rect crop;
    if (!flipDialogView(crop) || crop.w <= 0 || crop.h <= 0) return;
    int width = 0, height = 0;
    SDL_RenderGetLogicalSize(renderer, &width, &height);
    if (width <= 0 || height <= 0) {
        width = screenGetWidth();
        height = screenGetHeight();
    }
    const SDL_Rect& r = reader.choices.rect[reader.slot];
    const int x0 = (r.x - crop.x) * width / crop.w - 3, y0 = (r.y - crop.y) * height / crop.h - 2;
    const int x1 = (r.x + r.w - crop.x) * width / crop.w + 3, y1 = (r.y + r.h - crop.y) * height / crop.h + 1;
    Uint8 cr, cg, cb, ca;
    SDL_GetRenderDrawColor(renderer, &cr, &cg, &cb, &ca);
    SDL_SetRenderDrawColor(renderer, 255, 214, 64, 255);
    const SDL_Rect edges[] = {
        { x0, y0, x1 - x0, 2 }, { x0, y1 - 2, x1 - x0, 2 },
        { x0, y0, 3, y1 - y0 }, { x1 - 2, y0, 2, y1 - y0 },
    };
    if (auto* hud = flip_guide_detail::collecting) {
        for (const auto& edge : edges)
            flip_guide_detail::fill(*hud, { 255, 214, 64, 255 }, edge.x, edge.y, edge.w, edge.h);
    } else {
        SDL_RenderFillRects(renderer, edges, 4);
    }
    SDL_SetRenderDrawColor(renderer, cr, cg, cb, ca);
    const auto& c = reader.choices;
    drawFlipReader(renderer, c.canBarter, c.canReview, c.canCombatControl, c.canAsk);
}

// Game rectangle to output pixels through the last presented frame.
SDL_Rect toOutput(const SDL_Rect& r)
{
    if (view.full || view.src.w <= 0 || view.src.h <= 0) return r;
    const int x0 = view.dst.x + (r.x - view.src.x) * view.dst.w / view.src.w;
    const int y0 = view.dst.y + (r.y - view.src.y) * view.dst.h / view.src.h;
    const int x1 = view.dst.x + (r.x + r.w - view.src.x) * view.dst.w / view.src.w;
    const int y1 = view.dst.y + (r.y + r.h - view.src.y) * view.dst.h / view.src.h;
    return { x0, y0, x1 - x0, y1 - y0 };
}

// The whole map area above the HUD, in game coordinates.
SDL_Rect mapArea()
{
    const int bar = flipInterfaceBarVisible() ? INTERFACE_BAR_HEIGHT : 0;
    return { 0, 0, screenGetWidth(), std::max(1, screenGetHeight() - bar) };
}

// The part of it the player can currently see.
SDL_Rect mapView()
{
    return view.full ? mapArea() : view.src;
}

Keys freshPresses(const Input& now)
{
    return now.keys & ~controls.previous & ~controls.suppressed;
}

// After D-pad walking (any zoom, pointer untouched since, movement hex): mark
// the best nearby object; A starts its safe default action, L1 picks the next.
// Anything else - pointer, pan, B, arrow cursor, combat - leaves A a click.
void smartInput(const Input& now, Screen screen)
{
    const bool steering = !(now.keys & Select) && (!now.centered() || (now.keys & stick));
    smart.walkActive = assist::smartActive(smart.walkActive, flipWalking(), steering, screen,
        controls.walk && gameMouseGetMode() == GAME_MOUSE_MODE_MOVE);
    const bool eligible = smart.walkActive && flipWalkContext();
    if (!eligible) {
        smart.count = 0;
        smart.chosen = nullptr;
        smart.tile = -1;
        return;
    }
    const Keys pressed = freshPresses(now);
    if (gDude->tile != smart.tile || now.time - smart.at >= 150 || (pressed & (A | L1))) {
        smart.count = assist::collectSmart(smart.list, assist::kSmartTargets, mapView());
        smart.tile = gDude->tile;
        smart.at = now.time;
    }
    smart.index = 0;
    if (smart.chosen != nullptr && gDude->tile == smart.chosenTile) {
        bool found = false;
        for (int i = 0; i < smart.count; i++) {
            if (smart.list[i].object == smart.chosen) {
                smart.index = i;
                found = true;
            }
        }
        if (!found) smart.chosen = nullptr;
    } else {
        smart.chosen = nullptr;
    }
    if (smart.count == 0 || (now.keys & Select)) return;
    if ((pressed & A) && now.keys == A) {
        const auto& target = smart.list[smart.index];
        smart.pending = target.object;
        smart.pendingVerb = target.verb;
        smart.pendingAt = now.time;
        controls.suppressed |= A;
    } else if ((pressed & L1) && now.keys == L1 && smart.count > 1) {
        smart.index = (smart.index + 1) % smart.count;
        smart.chosen = smart.list[smart.index].object;
        smart.chosenTile = gDude->tile;
        controls.suppressed |= L1;
    }
}

// Player's combat turn: keep the hit readout current and let L1 move the
// attack cursor to the next target. Only A or a click attacks.
void combatInput(const Input& now, Screen screen)
{
    if (screen != Screen::Turn) {
        readout.valid = false;
        return;
    }
    if (now.time - readoutAt >= 90) {
        const int was = readout.valid ? readout.chance : -1;
        const int cost = readout.ap;
        const char* problem = readout.problem;
        assist::hitReadout(readout);
        readoutAt = now.time;
        // Same opt-in trace as the walk/smart lines: one line per change of
        // the readout or of the player's remaining action points.
        static const bool trace = std::getenv("FLIP_WALK_TRACE") != nullptr;
        static int left = -1;
        const int ap = gDude != nullptr ? gDude->data.critter.combat.ap : -1;
        if (trace && readout.valid && (readout.chance != was || readout.ap != cost || readout.problem != problem || ap != left)) {
            std::fprintf(stderr, "R %u chance=%d problem=%s ap=%d walk=%d left=%d\n", now.time, readout.chance, readout.problem != nullptr ? readout.problem : "-", readout.ap, readout.walkAp, ap);
            left = ap;
        }
    }
    const Keys pressed = freshPresses(now);
    if ((now.keys & Select) || !(pressed & L1) || now.keys != L1) return;
    assist::Target list[12];
    // Include targets outside the zoomed crop: the view follows the cursor.
    const int count = assist::collectCombatTargets(list, 12, mapArea());
    if (count == 0) return; // nobody in view: L1 still recentres
    controls.suppressed |= L1;
    Object* current = readout.valid ? readout.target : nullptr;
    int next = 0;
    for (int i = 0; i < count; i++) {
        if (list[i].object == current) next = (i + 1) % count;
    }
    aim.pending = list[next].object;
    aim.pendingAt = now.time;
}

// Counts what's left of each kind, and what using one costs in a fight.
void showHealing(FlipPicker& spec)
{
    if (!healing.count) return;
    assist::Healing left[assist::kHealingKinds];
    const int kinds = assist::collectHealing(left, assist::kHealingKinds);
    const int cost = isInCombat() && !healing.paid ? inventoryGetInvenApCost() : 0;
    for (int i = 0; i < healing.count; i++) {
        int count = 0;
        for (int k = 0; k < kinds; k++) {
            if (left[k].pid == healing.item[i].pid) count = left[k].count;
        }
        auto& detail = spec.detail[assist::kPanelCount + i];
        if (cost) std::snprintf(detail, sizeof(detail), "%d AP  x%d", cost, count);
        else std::snprintf(detail, sizeof(detail), "x%d", count);
    }
    std::snprintf(spec.note, sizeof(spec.note), "HP %d/%d",
        critterGetHitPoints(gDude), critterGetStat(gDude, STAT_MAXIMUM_HIT_POINTS));
}

void openPanels()
{
    FlipPicker spec;
    spec.kind = FlipPickerKind::QuickPanels;
    spec.startActive = true;
    std::snprintf(spec.title, sizeof(spec.title), "PANELS");
    for (const auto& panel : assist::kPanels) {
        std::snprintf(spec.name[spec.count], sizeof(spec.name[0]), "%s", panel.name);
        spec.value[spec.count++] = panel.key;
    }
    healing = {};
    healing.count = assist::collectHealing(healing.item, assist::kHealingKinds);
    for (int i = 0; i < healing.count; i++) {
        std::snprintf(spec.name[spec.count++], sizeof(spec.name[0]), "%s", healing.item[i].name);
    }
    showHealing(spec);
    spec.rows = spec.count;
    flipPickerOpen(spec);
}

// The rows stay put while the list is open, also when one runs out: an A too
// many must not use up something else.
void useChosenHealing()
{
    const int row = std::exchange(healing.chosen, -1);
    if (row < 0 || !panelsOpen()) return;
    assist::takeHealing(healing.item[row].pid, healing.paid);
    showHealing(picker.spec);
    static const bool trace = std::getenv("FLIP_WALK_TRACE") != nullptr;
    if (trace) {
        const int slot = assist::kPanelCount + row;
        std::fprintf(stderr, "H %s, %s, %s, ap=%d\n", picker.spec.name[slot], picker.spec.detail[slot], picker.spec.note, gDude->data.critter.combat.ap);
    }
}

// Quick panels hold only as long as the play loop itself is reading input.
// Whatever interrupts it (dialogue, combat, a load) closes them.
void panelsInput(const Input& now, bool live)
{
    if (!live || keyboardIsDisabled()) {
        flipPickerClose();
        return;
    }
    if (picker.fresh) {
        picker.fresh = false;
        picker.repeat.held = now.keys & controls.previous & (Up | Down);
        picker.repeat.next = now.time + 0x7fffffff;
    }
    const Keys pressed = freshPresses(now);
    controls.suppressed |= now.keys & assist::kPanelCapture;
    const int pick = assist::panelsPick(picker.slot, picker.spec.count, picker.repeat, now, pressed);
    if (pick == kFlipPickNone) return;
    if (pick >= assist::kPanelCount) {
        healing.chosen = pick - assist::kPanelCount;
        return;
    }
    if (pick != kFlipPickCancel) panelKey = picker.spec.value[pick];
    flipPickerClose();
}

// Modal lists. The first D-pad press opts in (and
// outlines an entry); A or Y chooses it, B cancels the modal. Moving the
// pointer hands A back to ordinary clicks.
void pickerInput(const Input& now, Screen screen)
{
    if (!picker.open) return;
    if (panelsOpen()) {
        panelsInput(now, inPlay && (screen == Screen::World || screen == Screen::Turn)
                && interfaceBarEnabled() && !gameUiIsDisabled());
        return;
    }
    if ((now.keys & Select) || keyboardIsDisabled()) return;
    const bool mainMenu = picker.spec.kind == FlipPickerKind::MainMenu;
    const bool actions = picker.spec.kind == FlipPickerKind::ItemActions;
    if (picker.fresh) {
        // Keys held from before the modal opened never choose anything.
        picker.fresh = false;
        controls.suppressed |= now.keys & (directions | A | B | Y | X | Start);
        picker.active = picker.spec.startActive;
        picker.slot = 0;
        picker.repeat = {};
        picker.repeat.held = now.keys & (Up | Down);
        picker.repeat.next = now.time + 0x7fffffff;
    }
    const Keys pressed = freshPresses(now);
    if (!now.centered()) {
        picker.active = false;
        if (actions) {
            picker.result = kFlipPickCancel;
            flipNavDeactivate();
            return;
        }
    }
    if ((pressed & B) || (actions && (pressed & Start))) {
        if (picker.spec.cancelIsPointer) picker.active = false;
        else picker.result = kFlipPickCancel;
        controls.suppressed |= pressed & (B | Start);
        return;
    }
    if (!picker.spec.count) return;
    if (mainMenu && !picker.active && !assist::menuOptIn(now, pressed, controls.fine)) {
        picker.repeat = {};
        return;
    }
    controls.suppressed |= now.keys & directions;
    const int dx = (pressed & Right) ? 1 : (pressed & Left) ? -1 : 0;
    const Keys vertical = now.keys & (Up | Down);
    int dy = 0;
    if (picker.repeat.fire(vertical == Up || vertical == Down ? vertical : 0, now.time)) dy = vertical == Up ? -1 : 1;
    if (dx || dy) {
        if (!picker.active) {
            picker.active = true;
            picker.slot = assist::pickerStart(picker.spec.count, picker.spec.rows, dx, dy);
        } else {
            picker.slot = assist::pickerMove(picker.slot, picker.spec.count, picker.spec.rows, dx, dy);
        }
        controls.uiZoom = false;
    }
    if (picker.active && (pressed & (A | Y))) {
        picker.result = picker.slot;
        controls.suppressed |= pressed & (A | Y);
    }
}

// A repeater reads raw held keys, so the ordinary edge suppression alone
// isn't sufficient when returning from a child dialog.
constexpr Keys kModalKeys = directions | A | B | X | Y | L1 | R1 | L2 | R2;

void modalKeys(const Input& now, bool& fresh, Keys& blocked, assist::Repeater& repeat)
{
    if (fresh) {
        fresh = false;
        blocked = now.keys & kModalKeys;
        repeat = {};
    }
    if (controls.previous & Select) blocked |= now.keys & controls.previous & kModalKeys;
    blocked &= now.keys;
    controls.suppressed |= blocked;
}

// Back from something that opened over the menu. Buttons held from before don't
// count, but one pressed since does: B right after Y closes the loot.
void navResume()
{
    nav.blocked = controls.previous & kModalKeys;
    nav.repeat = {};
}

void navInput(const Input& now)
{
    if (!nav.open || (now.keys & Select)) return;
    // Also while dragging an item, or in a box that opened over the menu.
    if (now.centered()) nav.springing = false;
    else if (!nav.springing) nav.pointer = true;
    if (!nav.polling || picker.open || GameMode::isInGameMode(GameMode::kCounter)
        || keyScopeActive() || skippedScopes || keyboardIsDisabled()) return;
    if (_moviePlaying()) { // a dream on the road: any button skips it
        nav.fresh = true;
        return;
    }
    modalKeys(now, nav.fresh, nav.blocked, nav.repeat);
    const Keys pressed = freshPresses(now);
    // Take all is a button of its own: the pointer is done.
    if ((pressed & Y) && inventoryFlipCanTakeAll()) {
        nav.pointer = false;
        nav.springing = !now.centered();
    }
    if (!now.centered() && !nav.springing) {
        const bool leftMap = nav.state.active && nav.state.kind == FlipNavKind::WorldMap;
        flipNavDeactivate();
        if (leftMap) nav.pending = FlipNavCmd::Pointer;
        return;
    }

    FlipNavState& s = nav.state;
    if (!s.active) {
        // B backs out, without a D-pad press first. In the inventory screens
        // it's a right-click once the pointer has moved, or while A holds
        // something. On the road it stops the party whoever chose the trip.
        const bool rightClick = (nav.pointer || (now.keys & A)) && s.kind != FlipNavKind::PipBoy && s.kind != FlipNavKind::WorldMap;
        if ((pressed & B) && !rightClick) {
            controls.suppressed |= B;
            nav.pending = FlipNavCmd::Cancel;
            return;
        }
        if (now.keys & (A | B)) return; // A + D-pad drags with the pointer
        const bool tabs = s.kind == FlipNavKind::PipBoy && (pressed & (L1 | R1));
        const bool pages = s.kind == FlipNavKind::PipBoy && s.showPages && (pressed & (L2 | R2));
        if (!tabs && !pages && !(pressed & directions)) return;
        s.active = true;
        nav.pointer = false;
        controls.uiZoom = false;
        nav.pending = FlipNavCmd::Activate;
        if (tabs) nav.pending = (pressed & L1) ? FlipNavCmd::TabPrev : FlipNavCmd::TabNext;
        else if (pages) nav.pending = (pressed & L2) ? FlipNavCmd::PageUp : FlipNavCmd::PageDown;
        const Keys moves = directions | (pages ? L2 | R2 : 0);
        controls.suppressed |= now.keys & (moves | (tabs ? L1 | R1 : 0));
        nav.repeat.fire(now.keys & moves, now.time);
        return;
    }

    Keys capture = directions | A | B;
    if (s.xLabel[0]) capture |= X;
    if (s.yLabel[0]) capture |= Y;
    if (s.l1Label[0]) capture |= L1;
    const bool tabs = s.showTabs && s.kind != FlipNavKind::WorldMap; // L1 centers on the party there
    if (tabs) capture |= L1 | R1;
    if (s.showPages) capture |= L2 | R2;
    controls.suppressed |= now.keys & capture;

    if (nav.pending != FlipNavCmd::None || (now.keys & Start)) return;
    const Keys down = pressed & capture;
    if (down & B) nav.pending = FlipNavCmd::Cancel;
    else if ((down & A) && s.aLabel[0]) nav.pending = FlipNavCmd::Primary;
    else if (down & X) nav.pending = FlipNavCmd::Quick;
    else if (down & Y) nav.pending = FlipNavCmd::Secondary;
    else if (down & L1) nav.pending = tabs ? FlipNavCmd::TabPrev : FlipNavCmd::Examine;
    else if (down & R1) nav.pending = FlipNavCmd::TabNext;
    else {
        const Keys move = now.keys & ~nav.blocked & capture & (directions | L2 | R2);
        if (!nav.repeat.fire(move, now.time)) return;
        switch (move) {
        case Up: nav.pending = FlipNavCmd::Up; break;
        case Down: nav.pending = FlipNavCmd::Down; break;
        case Left: nav.pending = FlipNavCmd::Left; break;
        case Right: nav.pending = FlipNavCmd::Right; break;
        case L2: nav.pending = FlipNavCmd::PageUp; break;
        case R2: nav.pending = FlipNavCmd::PageDown; break;
        }
    }
}

// Native keyboard dialogs keep their own validation and modal exit keys.
void keyScopeInput(const Input& now)
{
    if (!keyScopeActive() || picker.open || GameMode::isInGameMode(GameMode::kCounter)
        || keyboardIsDisabled() || (now.keys & Select)) return;
    KeyScope& scope = scopes[scopeDepth - 1];
    if (!scope.polling) {
        scope.visible = false;
        scope.fresh = true;
        return;
    }
    modalKeys(now, scope.fresh, scope.blocked, scope.repeat);
    const FlipKeyKind kind = scope.kind;
    const bool sheet = kind == FlipKeyKind::CharacterSheet || kind == FlipKeyKind::CharacterCreation;
    const bool slots = kind == FlipKeyKind::SaveLoad;
    const bool characters = kind == FlipKeyKind::CharacterPicker;
    if ((sheet || slots || characters) && !now.centered()) {
        scope.engaged = scope.visible = false;
        scope.repeat = {};
        if (!characters) return;
    }
    // A held click on the sheet has to end there, so X (name) waits for it.
    const Keys pressed = freshPresses(now) & ~(controls.clicks ? X : 0);
    const bool clicking = characters && controls.clicks;
    if ((sheet && (pressed & (directions | L1 | R1)))
        || (characters && now.centered() && !clicking && (pressed & directions))) {
        scope.engaged = true;
        controls.uiZoom = false;
    }
    scope.visible = !(sheet || characters) || scope.engaged;
    Keys capture = assist::modalCapture(kind);
    // With the pointer out, A clicks. The other buttons still work, but not
    // during a click.
    if (characters && !scope.engaged) capture = B | X | Y;
    controls.suppressed |= now.keys & capture;
    if (scope.event == -1 && !(now.keys & Start) && !clicking) {
        scope.event = assist::modalEvent(kind, pressed & capture, now.keys & ~scope.blocked & capture, scope.repeat, now.time);
    }
}

// Quantity picker: D-pad steps the amount (hold Up/Down to switch to tens),
// A confirms and B cancels through the dialog's own keys.
void counterInput(const Input& now)
{
    const bool open = GameMode::isInGameMode(GameMode::kCounter);
    if (open != counterOpen) {
        counterOpen = open;
        counterRepeat = {};
        counterRepeat.held = now.keys & directions;
        counterRepeat.next = now.time + 0x7fffffff;
        if (open) controls.suppressed |= now.keys & (directions | A | B);
    }
    if (!open || keyboardIsDisabled() || (now.keys & Select)) return;
    const Keys pressed = freshPresses(now);
    controls.suppressed |= now.keys & directions;
    if (pressed & A) {
        tap(SDL_SCANCODE_RETURN);
        controls.suppressed |= A;
    } else if (pressed & B) {
        tap(SDL_SCANCODE_ESCAPE);
        controls.suppressed |= B;
    }
    const Keys dirs = now.keys & directions;
    const Keys one = (dirs == Up || dirs == Down || dirs == Left || dirs == Right) ? dirs : 0;
    if (counterRepeat.fire(one, now.time)) {
        const bool coarse = counterRepeat.coarse(now.time);
        if (one == Up) tap(coarse ? SDL_SCANCODE_RIGHT : SDL_SCANCODE_UP);
        else if (one == Down) tap(coarse ? SDL_SCANCODE_LEFT : SDL_SCANCODE_DOWN);
        else if (one == Right) tap(SDL_SCANCODE_RIGHT);
        else if (one == Left) tap(SDL_SCANCODE_LEFT);
    }
}

// Fallout 1's question box belongs to a mod script, so look for it on screen.
void trackQuestion()
{
    if (typing.open && typing.board.field != keyboard::Field::Question) return;
    SDL_Rect answer, question;
    if (!gameDialogFlipPolling() || !gameDialogFlipAsking(answer, question)) {
        closeKeyboard();
        return;
    }
    if (!typing.open) {
        openKeyboard(keyboard::Field::Question);
        reader.visible = false;
    }
    constexpr SDL_Rect area = keyboard::kTextArea;
    constexpr int answerH = 102, gap = 4;
    typing.pictures = 2;
    typing.src[0] = answer;
    typing.dst[0] = keyboard::enlarged(answer, { area.x, area.y, area.w, answerH });
    typing.src[1] = question;
    typing.dst[1] = keyboard::enlarged(question, { area.x, area.y + answerH + gap, area.w, area.h - answerH - gap });
}

// While a text box is open, the keyboard takes every button and both sticks.
bool typingInput(const Input& now)
{
    trackQuestion();
    if (!typing.open) return false;
    const Keys pressed = freshPresses(now);
    controls.suppressed |= now.keys;
    if (keyboardIsDisabled()) return true;

    // The question script reads physical keys, the engine's own boxes characters.
    const auto send = [](SDL_Scancode key, int character) {
        if (typing.board.field == keyboard::Field::Question) tap(key);
        else enqueueInputEvent(character);
    };
    const auto event = typing.board.update(now, pressed);
    switch (event.action) {
    case keyboard::Action::None:
        break;
    case keyboard::Action::Type:
        send(keyboard::scancode(event.letter), event.letter);
        break;
    case keyboard::Action::Delete:
        send(SDL_SCANCODE_BACKSPACE, KEY_BACKSPACE);
        break;
    case keyboard::Action::Done:
        send(SDL_SCANCODE_RETURN, KEY_RETURN);
        break;
    case keyboard::Action::Cancel:
        send(SDL_SCANCODE_ESCAPE, KEY_ESCAPE);
        break;
    }
    return true;
}

// Deferred to the play loops, outside input processing.
void runAssists(bool playerTurn, int key)
{
    const Uint32 now = SDL_GetTicks();
    if (smart.pending != nullptr) {
        Object* object = smart.pending;
        const int verb = smart.pendingVerb;
        const bool fresh = now - smart.pendingAt < kPendingMs;
        smart.pending = nullptr;
        if (fresh && !playerTurn && key == -1 && worldVisible() && flipWalkContext()
            && assist::performSmart(object, verb, mapView())) {
            smart.at = 0;
            static const bool trace = std::getenv("FLIP_WALK_TRACE") != nullptr;
            if (trace) std::fprintf(stderr, "S %u smart verb=%d tile=%d\n", now, verb, gDude->tile);
        }
    }
    if (aim.pending != nullptr) {
        Object* object = aim.pending;
        const bool fresh = now - aim.pendingAt < kPendingMs;
        aim.pending = nullptr;
        if (fresh && playerTurn && key == -1 && worldVisible() && isInCombat()) {
            assist::Target list[12];
            const int count = assist::collectCombatTargets(list, 12, mapArea());
            for (int i = 0; i < count; i++) {
                if (list[i].object == object && assist::aimAt(object)) {
                    aim.last = object;
                    pointerActive = true;
                    readoutAt = 0;
                    break;
                }
            }
        }
    }
}

void drawAssists(SDL_Renderer* renderer, int width, int height, int rightLimit)
{
    const int floor = height - (flipInterfaceBarVisible() ? INTERFACE_BAR_HEIGHT : 0);
    if (picker.open) {
        const bool active = picker.active && picker.slot >= 0 && picker.slot < picker.spec.count;
        if (panelsOpen()) {
            // CE also draws without polling the pad: never over a menu.
            if (flipWorldVisible()) flip_hud::drawPanels(renderer, picker.spec, active, picker.slot, width, floor, view.indicators, battery);
            return;
        }
        if (picker.spec.kind == FlipPickerKind::ItemActions) {
            FlipPicker popup = picker.spec;
            popup.window = toOutput(popup.window);
            flip_hud::drawItemActionsPopup(renderer, popup, active, picker.slot, width, height);
            return;
        }
        if (!active && picker.spec.kind == FlipPickerKind::MainMenu) return;
        const SDL_Rect entry = active ? toOutput(picker.spec.rect[picker.slot]) : SDL_Rect {};
        flip_hud::drawPicker(renderer, picker.spec.kind, active, entry,
            active ? picker.spec.name[picker.slot] : "", active ? picker.spec.value[picker.slot] : -1, width, height);
        return;
    }
    if (GameMode::isInGameMode(GameMode::kCounter)) {
        flip_hud::drawStrip(renderer, flip_hud::Strip::Counter, width, height);
        return;
    }
    if (keyScopeActive()) {
        const auto& scope = scopes[scopeDepth - 1];
        if (!scope.visible) return;
        SDL_Rect button[kCharacterButtons];
        if (scope.kind == FlipKeyKind::CharacterPicker && characterSelectorFlipButtons(button)) {
            for (SDL_Rect& rect : button) rect = toOutput(rect);
            flip_hud::drawCharacterPicker(renderer, button, width, height);
        } else {
            flip_hud::drawKeyStrip(renderer, scope.kind, width, height);
        }
        return;
    }
    if (nav.open) {
        if (!nav.polling || skippedScopes) return;
        if (nav.state.active) {
            FlipNavState state = nav.state;
            state.focusRect = toOutput(state.focusRect);
            state.paneRect = toOutput(state.paneRect);
            if (state.kind == FlipNavKind::WorldMap) flip_hud::drawWorldMap(renderer, state, width, height);
            else flip_hud::drawNav(renderer, state, width, height, rightLimit);
            return;
        }
    }
    if (inventoryFlipCanTakeAll()) {
        flip_hud::drawStrip(renderer, nav.pointer ? flip_hud::Strip::LootPointer : flip_hud::Strip::Loot, width, height);
        return;
    }
    // CE also draws without polling the pad (combat start, enemy turns, map
    // loads). The cached target is stale there, so check the context itself.
    if (smart.count > 0 && smart.walkActive && smart.index < smart.count && flipWalkContext()) {
        const auto& target = smart.list[smart.index];
        flip_hud::drawTarget(renderer, toOutput(target.rect), target.verb, target.name, smart.index, smart.count, width, floor, view.indicators);
    }
    // Your turn: how to act on it, docked like the smart prompt. The hit
    // readout keeps above it.
    int readoutFloor = floor;
    if (flipWorldVisible() && isInCombat() && GameMode::isInGameMode(GameMode::kPlayerTurn)) {
        readoutFloor = flip_hud::drawCombatStrip(renderer, width, floor, view.indicators).y;
    }
    if (readout.valid && isInCombat() && gameMouseGetMode() == GAME_MOUSE_MODE_CROSSHAIR) {
        int x = 0, y = 0;
        mouseGetPosition(&x, &y);
        const SDL_Rect at = toOutput({ x, y, 1, 1 });
        flip_hud::drawReadout(renderer, { at.x, at.y }, readout.name, readout.chance, readout.problem, readout.ap, readout.walkAp, width, readoutFloor);
    }
}

// Keep spare map pixels behind the continuously tracking viewport.
// Only this underlying buffer advances in whole CE scroll increments.
void followWalk()
{
    if (!flipWalking() || !flipWalkContext() || (controls.previous & stick)) return;
    SDL_Point focus;
    if (!flipWalkFocus(focus)) return;
    const auto [x, y] = focus;
    const int width = screenGetWidth();
    const int height = std::min(screenGetVisibleHeight(), screenGetHeight() - INTERFACE_BAR_HEIGHT);
    const auto [marginX, marginY] = flip_view::walkMargin(controls.worldZoomStep > 0, width, height);
    int dx = (x > width - marginX) - (x < marginX);
    int dy = (y > height - marginY) - (y < marginY);
    if (!dx && !dy) return;
    // mapScroll has its own rate limit and respects EDG boundaries.
    // If a diagonal is refused, next try each component separately.
    static int retry = 0;
    if (dx && dy) {
        if (retry == 1) dy = 0;
        else if (retry == 2) dx = 0;
    }
    int result = mapScroll(dx, dy);
    // Edge zones can adjust the requested step. Compensate by the actual
    // displacement, before smoothing, so the displayed scenery never jumps.
    SDL_Point after;
    if (result == 0 && flipWalkFocus(after)) flipViewScrolled(x - after.x, y - after.y);
    if (result == -2) return;
    retry = result == -1 ? (retry + 1) % 3 : 0;
    static const bool trace = std::getenv("FLIP_WALK_TRACE") != nullptr;
    if (trace && result == 0) {
        std::fprintf(stderr, "C %u origin=%d,%d scroll=%d,%d center=%d\n", SDL_GetTicks(), x, y, dx, dy, gCenterTile);
    }
}

Screen screenFor(bool map)
{
    if (!map) return Screen::Menu;
    if (!isInCombat()) return Screen::World;
    return GameMode::isInGameMode(GameMode::kPlayerTurn) ? Screen::Turn : Screen::OtherTurn;
}

// Tell CE which clicks and highlight key this update pressed or let go.
void sendHeld(Keys previousClicks, bool previousHighlight)
{
    if (controls.highlight != previousHighlight) sendKey(highlightKey(), controls.highlight);
    if ((previousClicks ^ controls.clicks) & A) clickHook(SDL_BUTTON_LEFT, controls.clicks & A);
    if ((previousClicks ^ controls.clicks) & B) clickHook(SDL_BUTTON_RIGHT, controls.clicks & B);
}

// Log changes only, so a held button does not fill the log.
void traceKeys(const Input& now, Keys before, Screen screen)
{
    static const bool trace = std::getenv("FLIP_WALK_TRACE") != nullptr;
    if (!trace || !playing || now.keys == before || !gDude) return;
    std::fprintf(stderr, "P %u keys=%x mode=%d direct=%d motion=%d,%d steer=%d layout=%d tile=%d screen=%d zoom=%d combat=%d ap=%d hp=%d\n",
        now.time, now.keys, int(gameMouseGetMode()), flipWalkContext(), controls.walking.x, controls.walking.y,
        pointerSteering, controls.walk, gDude->tile, int(screen), controls.worldZoomStep, isInCombat(), gDude->data.critter.combat.ap, critterGetHitPoints(gDude));
}

// Bring a pointer that walking left outside the zoomed view back to where
// the player is looking.
void revealPointer()
{
    SDL_Point at { view.src.x + view.src.w / 2, view.src.y + view.src.h / 2 };
    SDL_Point dude;
    if (flipWalkFocus(dude) && SDL_PointInRect(&dude, &view.src)) at = dude;
    _mouse_set_position(at.x, at.y);
}
} // namespace

bool flipOpenPad()
{
    const char* profile = std::getenv("FLIP_THUMB_PAD");
    if (!profile || !*profile) return true;
    controls.rpu = std::strcmp(profile, "rpu") == 0;
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "Flip: joystick subsystem: %s\n", SDL_GetError());
        return false;
    }
    const int devices = SDL_NumJoysticks();
    for (int i = 0; i < devices; ++i) {
        const char* name = SDL_JoystickNameForIndex(i);
        // Some versions of SDL replace the virtual pad's name with its USB identity.
        bool known = name && std::strcmp(name, "MIYOO Player1") == 0;
        if (!known && !(devices == 1 && SDL_JoystickGetDeviceVendor(i) == 0x045e
                && SDL_JoystickGetDeviceProduct(i) == 0x028e)) continue;
        pad = SDL_JoystickOpen(i);
        if (!pad) continue;
        if (SDL_JoystickNumAxes(pad) >= 6 && SDL_JoystickNumButtons(pad) >= 11 && SDL_JoystickNumHats(pad) >= 1) {
            std::fprintf(stderr, "Flip: native thumb controls (%s)\n", profile);
            SDL_JoystickUpdate();
            flipResetInput();
            return true;
        }
        flipClosePad();
    }
    std::fprintf(stderr, "Flip: built-in pad unavailable\n");
    return false;
}

void flipClosePad()
{
    if (pad) SDL_JoystickClose(pad);
    pad = nullptr;
}

void flipResetInput()
{
    if (!pad) return;
    if (controls.highlight) sendKey(highlightKey(), false);
    centerSticks = true;
    pointerSteering = panning = false;
    controls.reset(readPad());
    reader = {};
    dialogCmd = FlipDialogCmd::None;
    smart.pending = nullptr;
    aim.pending = nullptr;
    readout.valid = false; // your turn starts here, and enemies have moved
    flipNavDeactivate();
    nav.fresh = true;
    if (keyScopeActive()) scopes[scopeDepth - 1].fresh = true;
    typing.board.fresh = true;
    closePanels();
    picker.fresh = picker.open;
    picker.active = false;
    setWalkHighlights(-1);
    motion = {};
    motion.last = SDL_GetTicks();
    pending = Command::None;
}

void flipInWorld(bool inGame)
{
    playing = inGame;
    flipBlockWalk();
    closePanels();
    smart = {};
    // The world zoom level is the player's: it outlives loads and new games.
    controls.uiZoom = false;
}

void flipPoll()
{
    if (!pad) return;
    // Scripts run between two polls of the world, and may open a box that polls
    // too. That one's a menu.
    inPlay = std::exchange(playPoll, false);
    flipPlaceWatch(inPlay && !gameMovieIsPlaying());
    SDL_PumpEvents();
    if (!gProgramIsActive || !SDL_JoystickGetAttached(pad)) {
        flipResetInput();
        return;
    }
    const Input now = readFiltered();
    const bool map = worldVisible();
    if (map != previousWorld) {
        controls.uiZoom = false;
        previousWorld = map;
    }
    const Screen screen = screenFor(map);
    const Keys previousClicks = controls.clicks;
    const bool oldHighlight = controls.highlight;
    bool slots = GameMode::isInGameMode(GameMode::kSaveGame | GameMode::kLoadGame);
    const Keys before = controls.previous;
    const bool oldLayout = controls.walk;
    // Select shows the charge, and after a sleep the last reading is old.
    if (now.keys & ~before & Select) battery.polled = false;
    assist::pollBattery(battery, now.time);
    if (!typingInput(now)) {
        dialogReader(now);
        pickerInput(now, screen);
        counterInput(now);
        keyScopeInput(now);
        navInput(now);
        smartInput(now, screen);
        combatInput(now, screen);
    }
    Command action = controls.update(now, screen, !keyboardIsDisabled(), tap, slots);
    if (oldLayout != controls.walk || (controls.walk && (now.keys & Select))) {
        centerSticks = true;
        motion = {};
        motion.last = now.time;
    }
    const bool direct = flipWalkContext();
    controls.routeHat(now, before, direct);
    if (!inPlay && direct) flipBlockWalk();
    if (controls.zoomed) zoomBadge.show(now.time);
    if (controls.recenter && map) flipViewRecenter();
    const bool steer = map && !(now.keys & Select) && (!now.centered() || (controls.dpadEnabled && (now.keys & directions)));
    if (map && flipPointerOutsideView()) {
        // The first press on a hidden target only reveals the pointer. Never
        // send a phantom click hook, even if the user keeps holding A or B.
        const Keys hidden = controls.clicks & ~previousClicks;
        controls.suppressed |= hidden;
        controls.clicks &= ~hidden;
        if (hidden || (steer && !pointerSteering)) {
            revealPointer();
            pointerActive = true;
        }
    }
    pointerSteering = steer;
    panning = map && !(now.keys & Select) && (now.keys & ~controls.suppressed & stick);
    // Clicks in a menu say nothing about the map's pointer.
    if (steer || (map && controls.clicks)) pointerActive = true;
    else if (flipWalking() || controls.recenter) pointerActive = false;
    // A or L1 taken by smart interact keep it going; other clicks don't.
    if (panning || pointerActive) smart.walkActive = false;
    traceKeys(now, before, screen);
    if (inPlay && interfaceBarEnabled() && !gameUiIsDisabled()) pending = action;
    sendHeld(previousClicks, oldHighlight);
}

// CE waits for another critter's animations without reading any input. Keep
// L3 and R3 alive there. An update that accepts nothing can only change the
// zoom or let go of a held click or highlight. It never presses anything, and
// CE's own event processing waits until it asks for input again.
void flipPollView()
{
    if (!pad || !gProgramIsActive) return;
    flipPlaceWatch(true);
    SDL_JoystickUpdate();
    if (!SDL_JoystickGetAttached(pad)) return; // flipPoll resets the input
    const Input now = readFiltered();
    closePanels();
    const Screen screen = screenFor(worldVisible());
    const Keys previousClicks = controls.clicks, before = controls.previous;
    const bool previousHighlight = controls.highlight;
    constexpr bool accepting = false;
    controls.update(now, screen, accepting, tap);
    if (controls.zoomed) zoomBadge.show(now.time);
    // A fight can begin and end without a single turn of the player's.
    if (isInCombat()) smart.walkActive = false;
    traceKeys(now, before, screen);
    sendHeld(previousClicks, previousHighlight);
}

// Turn-ending, combat entry and panels are never queued. A dialog, load, enemy
// attack, or refused combat exit cannot carry a request into the next turn.
int flipPlayInput(bool playerTurn)
{
    if (!pad) return inputGetInput();
    int key = -1;
    for (;;) {
        pending = Command::None;
        panelKey = healing.chosen = -1;
        playPoll = true;
        key = inputGetInput();
        // A box that a script had open closes for a shutdown. The Escape that
        // did it isn't for the world.
        if (flipPlaceEscape()) key = -1;
        useChosenHealing();
        // The inventory lets you go on healing after it took your last action
        // points. The turn only ends once the list is closed.
        if (!playerTurn || key != -1 || !panelsOpen() || !healing.paid
            || gDude->data.critter.combat.ap > 0 || _combat_free_move > 0
            || _game_user_wants_to_quit != GAME_QUIT_REQUEST_NONE) break;
        flipPlaceKeep();
        scheduler.finishUpdate();
    }
    runAssists(playerTurn, key);
    if (!playerTurn && controls.walk) followWalk();
    if (!worldVisible() || playerTurn != isInCombat()) {
        setWalkHighlights(-1);
        return key;
    }
    // A chosen panel wins over a map arrow from the pan stick.
    if (panelKey != -1) key = panelKey;
    if (key != -1) {
        setWalkHighlights(-1);
        return key;
    }
    const bool moving = !playerTurn && pending == Command::None
        && (controls.walking.x || controls.walking.y) && flipWalkContext();
    if (moving && !flipWalking()) flipBeginWalk();
    // Only an accepted D-pad stride lights the map. A blocked direction,
    // pointer movement, or a held hat in another screen never qualifies.
    setWalkHighlights(moving && flipWalking() ? gDude->tile : -1);
    if (pending == Command::OpenSkilldex) return KEY_LOWERCASE_S;
    if (pending == Command::QuickPanels) openPanels();
    if (playerTurn) {
        if (pending == Command::LeaveCombat) return KEY_RETURN;
        if (pending == Command::EndTurn) return KEY_SPACE;
    } else if (pending == Command::EnterCombat) {
        return KEY_LOWERCASE_A;
    }
    return key;
}

void flipReadPointer(MouseData& mouse)
{
    if (!pad || !gProgramIsActive || typing.open) return;
    const auto now = readPad();
    if (mouseDeviceUsesRelativeMode()) {
        auto delta = motion.move(now, controls.fine);
        auto nudge = controls.nudge(now);
        mouse.x += delta.x + nudge.x;
        mouse.y += delta.y + nudge.y;
        // Leaving the unscaled HUD for a zoomed map: enter the view right
        // above the same spot of the screen instead of dragging it over.
        const SDL_Rect area = mapArea();
        int x = 0, y = 0;
        mouseGetPosition(&x, &y);
        if (worldVisible() && !view.full && y >= area.h && y + mouse.y < area.h) {
            _mouse_set_position(view.src.x + x * view.src.w / area.w, view.src.y + view.src.h);
        }
    }
    // Some CE drag/action loops poll the mouse alone until button-up.
    mouse.buttons[0] |= (controls.clicks & now.keys & A) != 0;
    mouse.buttons[1] |= (controls.clicks & now.keys & B) != 0;
}

bool flipWalkEnabled()
{
    return pad && controls.walk;
}

bool flipWalkContext()
{
    return flipWalkEnabled() && gProgramIsActive && worldVisible()
        && !isInCombat() && GameMode::getCurrentGameMode() == GameMode::kNone
        && (gameGetState() == GameState::Normal || gameGetState() == GameState::DialogFinished)
        && _game_user_wants_to_quit == GAME_QUIT_REQUEST_NONE
        && !gameUiIsDisabled() && interfaceBarEnabled() && !keyboardIsDisabled()
        && gameMouseAllowsWalk() && gDude && tileIsValid(gDude->tile)
        && gDude->elevation == gElevation && !critterIsProne(gDude)
        && !(gDude->data.critter.combat.results & DAM_DEAD);
}

bool flipWalkHighlights()
{
    return highlightTile >= 0 && flipWalkContext();
}

SDL_Point flipWalkDirection()
{
    return controls.walking;
}

bool flipRunHeld()
{
    return pad && controls.run && flipWalkContext();
}

void flipBlockWalk()
{
    controls.walking = {};
    controls.run = false;
    setWalkHighlights(-1);
    if (controls.previous & directions) controls.releaseHat = true;
}

void flipLeaveMap()
{
    flipBlockWalk();
    closePanels();
    if (nav.state.kind == FlipNavKind::WorldMap) flipNavClose(); // its loop is still running
    smart = {};
}

bool flipPointerActive()
{
    return pad && pointerActive;
}

bool flipPanning()
{
    return pad && panning;
}

bool flipHeld(SDL_Scancode key)
{
    return pad && controls.highlight && key == highlightKey();
}

bool flipInterfaceBarVisible()
{
    const auto* bar = windowGetWindow(gInterfaceBarWindow);
    return bar && !(bar->flags & WINDOW_HIDDEN) && screenGetHeight() >= 2 * INTERFACE_BAR_HEIGHT;
}

bool flipWorldShown()
{
    return pad && gProgramIsActive && worldVisible();
}

float flipWorldZoom()
{
    return worldZoomScale[controls.worldZoomStep];
}

bool flipWorldVisible()
{
    return pad && gProgramIsActive && worldVisible() && !gameUiIsDisabled()
        && _game_user_wants_to_quit == GAME_QUIT_REQUEST_NONE;
}

FlipDialogCmd flipDialogTake()
{
    const auto cmd = dialogCmd;
    dialogCmd = FlipDialogCmd::None;
    return cmd;
}

int flipDialogSelection()
{
    if (!pad || !reader.active || !reader.visible || reader.slot >= reader.choices.count) return -1;
    return reader.choices.option[reader.slot];
}

bool flipDialogView(SDL_Rect& crop)
{
    if (!pad || !gProgramIsActive || _moviePlaying() || !reader.active || !reader.visible
        || controls.uiZoom || !gameDialogFlipLive()) return false;
    crop = reader.crop;
    return crop.w > 0 && crop.h > 0;
}

bool flipMagnified()
{
    if (!pad) return SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_F11] != 0;
    if (_moviePlaying()) return false;
    return controls.uiZoom && !worldVisible();
}

void flipOverlay(SDL_Renderer* renderer)
{
    if (!pad || !gProgramIsActive || _moviePlaying() || renderer == nullptr) return;
    if (typingShown()) {
        int width = 0, height = 0;
        flip_guide_detail::logicalSize(renderer, &width, &height);
        flip_hud::drawKeyboard(renderer, typing.board, width, height);
        return;
    }
    if (controls.guide) {
        drawFlipGuide(renderer, controls.rpu, controls.worldZoomStep, flipMagnified(), battery);
        return;
    }
    int width = 0, height = 0;
    flip_guide_detail::logicalSize(renderer, &width, &height);
    int right = width;
    if (battery.low()) right = flip_hud::drawBattery(renderer, battery.percent, width) - 6;
    drawReader(renderer);
    drawAssists(renderer, width, height, right);
    int badgeTop = 6;
    // The toast mirrors the HUD monitor only over the plain map.
    if (!picker.open && !reader.visible && flipWorldVisible()) {
        const SDL_Rect box = flip_hud::drawToast(renderer, toast, SDL_GetTicks(), 8, right - 2, 6);
        if (box.h) badgeTop = box.y + box.h + 6;
    }
    if (flipWorldShown()) {
        flip_hud::drawZoomBadge(renderer, zoomBadge, controls.worldZoomStep, SDL_GetTicks(), width, badgeTop);
    }
}

bool flipPadActive()
{
    return pad != nullptr && SDL_JoystickGetAttached(pad);
}

void flipToastAdd(const char* message)
{
    if (pad != nullptr) toast.add(message, SDL_GetTicks());
}

void flipSetView(bool fullFrame, const SDL_Rect& src, const SDL_Rect& dst)
{
    view.full = fullFrame;
    view.src = src;
    view.dst = dst;
}

void flipSetIndicators(const SDL_Rect& dock)
{
    view.indicators = dock;
}

void flipNavOpen(FlipNavKind kind)
{
    nav = {};
    if (!pad) return;
    nav.open = nav.fresh = true;
    nav.state.kind = kind;
}

void flipNavSetState(const FlipNavState& state)
{
    if (!nav.open) return;
    // Log the world map strip only when its text changes.
    static const bool trace = std::getenv("FLIP_WALK_TRACE") != nullptr;
    if (trace && state.kind == FlipNavKind::WorldMap) {
        char line[160];
        static char last[160];
        if (nav.state.title[0] == '\0') last[0] = '\0'; // just opened
        std::snprintf(line, sizeof(line), "active=%d a=%s y=%s b=%s title=%s | %s", state.active, state.aLabel, state.yLabel, state.bLabel, state.title, state.subText);
        if (std::strcmp(line, last) != 0) std::fprintf(stderr, "M %s\n", line);
        std::strcpy(last, line);
    }
    nav.state = state;
}

void flipNavSetPolling(bool polling)
{
    if (!nav.open || nav.polling == polling) return;
    nav.polling = polling;
    nav.pending = FlipNavCmd::None;
    navResume();
}

FlipNavPollGuard::FlipNavPollGuard(bool polling)
    : previous(nav.polling)
{
    flipNavSetPolling(polling);
}

FlipNavPollGuard::~FlipNavPollGuard()
{
    flipNavSetPolling(previous);
}

FlipNavCmd flipNavTake()
{
    const FlipNavCmd cmd = nav.pending;
    nav.pending = FlipNavCmd::None;
    return cmd;
}

bool flipNavActive()
{
    return nav.open && nav.state.active;
}

void flipNavDeactivate()
{
    nav.state.active = false;
    nav.state.focusRect = {};
    nav.state.paneRect = {};
    nav.pending = FlipNavCmd::None;
    nav.repeat = {};
}

void flipNavClose()
{
    nav = {};
}

FlipKeyScope::FlipKeyScope(FlipKeyKind kind)
    : kind(kind)
{
    if (!pad || kind == FlipKeyKind::None) return;
    if (scopeDepth == kKeyDepth) {
        skippedScopes++;
        return;
    }
    scopes[scopeDepth++] = KeyScope { kind };
    // The character picker starts on its buttons, the character sheet on the pointer.
    scopes[scopeDepth - 1].engaged = kind == FlipKeyKind::CharacterPicker;
}

int FlipKeyScope::poll()
{
    if (!keyScopeActive() || kind == FlipKeyKind::None) return inputGetInput();
    auto& scope = scopes[scopeDepth - 1];
    scope.polling = true;
    scope.event = -1;
    const int key = inputGetInput();
    scope.polling = false;
    return key < 0 && scope.event != -1 ? scope.event : key;
}

FlipKeyScope::~FlipKeyScope()
{
    if (!pad || kind == FlipKeyKind::None) return;
    if (skippedScopes) {
        skippedScopes--;
    } else if (scopeDepth && scopes[scopeDepth - 1].kind == kind) {
        scopeDepth--;
    } else {
        return;
    }
    if (keyScopeActive()) {
        // Whatever was underneath shows its hints once it reads the pad again.
        scopes[scopeDepth - 1].fresh = true;
        scopes[scopeDepth - 1].visible = false;
    }
    navResume();
}

FlipTextEntry::FlipTextEntry(int windowId, SDL_Rect box, bool fileName)
{
    Rect window;
    if (!pad || typing.open || windowGetRect(windowId, &window) == -1) return;
    open = true;
    openKeyboard(fileName ? keyboard::Field::FileName : keyboard::Field::Name);
    typing.pictures = 1;
    typing.src[0] = { window.left + box.x, window.top + box.y, box.w, box.h };
    typing.dst[0] = keyboard::enlarged(box, keyboard::kTextArea);
}

FlipTextEntry::~FlipTextEntry()
{
    if (open) closeKeyboard();
}

void FlipTextEntry::show(const char* text, size_t length)
{
    if (open) typing.board.wordStart = length == 0 || text[length - 1] == ' ';
}

int flipKeyboardView(SDL_Rect (&src)[2], SDL_Rect (&dst)[2])
{
    if (!pad || !typingShown() || !gProgramIsActive || _moviePlaying()) return 0;
    std::copy(std::begin(typing.src), std::end(typing.src), src);
    std::copy(std::begin(typing.dst), std::end(typing.dst), dst);
    return typing.pictures;
}

FlipButtonPicker::~FlipButtonPicker()
{
    if (open) flipPickerClose();
}

void FlipButtonPicker::addButton(int windowId, int buttonId)
{
    if (!pad || buttonId < 0) return;
    Window* win = windowGetWindow(windowId);
    if (!win) return;
    for (auto* button = win->buttonListHead; button; button = button->next) {
        if (button->id != buttonId) continue;
        if (button->flags & BUTTON_FLAG_DISABLED) return;
        const Rect& r = button->rect;
        const int event = button->leftMouseUpEventCode >= 0
            ? button->leftMouseUpEventCode : button->leftMouseDownEventCode;
        add({ win->rect.left + r.left, win->rect.top + r.top,
                r.right - r.left + 1, r.bottom - r.top + 1 }, event);
        return;
    }
}

void FlipButtonPicker::add(SDL_Rect rect, int event)
{
    if (spec.count == kFlipPickerCapacity || event < 0) return;
    spec.rect[spec.count] = rect;
    spec.value[spec.count++] = event;
    spec.rows = spec.count;
}

int FlipButtonPicker::poll()
{
    if (!pad) return inputGetInput();
    if (!open) {
        flipPickerOpen(spec);
        open = true;
    }
    int key = inputGetInput();
    const int pick = flipPickerTake();
    if (pick == kFlipPickCancel) key = KEY_ESCAPE;
    if (pick >= 0 && pick < spec.count) key = spec.value[pick];
    if (key >= 0) {
        flipPickerClose();
        open = false;
    }
    return key;
}

void flipPickerOpen(const FlipPicker& spec)
{
    picker = {};
    if (pad == nullptr) return;
    picker.open = true;
    picker.fresh = true;
    picker.active = spec.startActive;
    picker.spec = spec;
    picker.spec.count = std::clamp(spec.count, 0, kFlipPickerCapacity);
}

int flipPickerTake()
{
    const int result = picker.result;
    picker.result = kFlipPickNone;
    return result;
}

void flipPickerClose()
{
    picker = {};
}

bool flipPickerView(SDL_Rect& crop)
{
    if (!pad || !picker.open || !picker.spec.magnify || controls.uiZoom || !gProgramIsActive || _moviePlaying()) return false;
    // Enlarge the modal while keeping both label columns (and their hit
    // chances) inside a 4:3 crop: about 1.4x for the Aimed Shot window.
    const SDL_Rect& w = picker.spec.window;
    const int width = screenGetWidth(), height = screenGetHeight();
    int cw = std::min(width, w.w - 44);
    if (cw < 160) return false;
    const int ch = std::min(height, cw * 3 / 4);
    cw = ch * 4 / 3;
    crop = { std::clamp(w.x + (w.w - cw) / 2, 0, width - cw), std::clamp(w.y + (w.h - ch) / 2, 0, height - ch), cw, ch };
    return true;
}

} // namespace fallout
