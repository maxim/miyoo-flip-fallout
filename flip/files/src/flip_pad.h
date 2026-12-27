#pragma once

#include "dinput.h"

namespace fallout {

// Exit status when the requested built-in pad is unavailable.
constexpr int kFlipPadUnavailable = 78;
bool flipOpenPad();
void flipClosePad();
void flipResetInput();
void flipPoll();
// Zoom only, for CE's loops that wait on animations without reading input.
void flipPollView();
void flipReadPointer(MouseData& mouse);
bool flipHeld(SDL_Scancode key);
void flipInWorld(bool playing);
int flipPlayInput(bool playerTurn);
bool flipMagnified();
bool flipWorldVisible();
// The map is on screen, also while CE disables its interface (enemy turns),
// and the zoom the player chose for it.
bool flipWorldShown();
float flipWorldZoom();
// The HUD bar is on screen, which it is even while CE disables its buttons
// (enemy turns, attack animations). interfaceBarEnabled() is about those.
bool flipInterfaceBarVisible();
bool flipWalkEnabled();
bool flipWalkContext();
bool flipWalking();
bool flipWalkHighlights();
bool flipWalkFocus(SDL_Point& focus);
bool flipPointerActive();
bool flipPanning();
void flipViewScrolled(int dx, int dy);
void flipViewRecenter();
bool flipPointerOutsideView();

// Called only by CE's animation system.
SDL_Point flipWalkDirection();
bool flipRunHeld();
// Frame time of a direct run for the follow camera, or 0 while walking.
int flipRunFrameMs();
void flipBlockWalk();
// The map is about to be replaced: also forget what was near the player.
void flipLeaveMap();
void flipOverlay(SDL_Renderer* renderer);

// Handheld reply reader. Screen rectangles of the visible, numbered replies.
struct FlipDialogChoices {
    SDL_Rect reply {};
    SDL_Rect options {};
    int count = 0;
    int option[9] {};
    SDL_Rect rect[9] {};
    unsigned serial = 0;
    bool canBarter = false;
    bool canCombatControl = false;
    bool canReview = false;
    bool canAsk = false;
};
// Defined in game_dialog.cc. Choices are offered only to its own talk loop.
bool gameDialogFlipChoices(FlipDialogChoices& choices);
bool gameDialogFlipLive();
enum class FlipDialogCmd { None, Barter, Review, CombatControl, Ask };
FlipDialogCmd flipDialogTake();
// Option index the reader selects, or -1 when the reader is off.
int flipDialogSelection();
bool flipDialogView(SDL_Rect& crop);
// The talk loop itself is polling, not a dialog on top of it.
bool gameDialogFlipPolling();
// Fallout 1's "Tell me about" box is open in this conversation. Screen
// rectangles of the person's answer and of the question being typed.
bool gameDialogFlipAsking(SDL_Rect& answer, SDL_Rect& question);

// True while the built-in pad drives the game.
bool flipPadActive();

// Handheld picker for small modal lists (Aimed Shot, Skilldex). The modal
// describes its entries in screen coordinates; the pad answers with an
// entry, a cancel, or nothing. Mouse input stays untouched.
constexpr int kFlipPickerCapacity = 12;
constexpr int kFlipPickNone = -1;
constexpr int kFlipPickCancel = -2;
enum class FlipPickerKind {
    Skilldex, AimedShot, ItemActions, Options, Elevator, MainMenu, TownMap, CombatControl, CustomTactic,
    QuickPanels, // over the live map, owned by the pad itself: see flipPlayInput
};
struct FlipPicker {
    FlipPickerKind kind = FlipPickerKind::Skilldex;
    int count = 0;
    int rows = 0; // entries per column, column-major
    SDL_Rect window {}; // the modal window
    SDL_Rect rect[kFlipPickerCapacity] {};
    char name[kFlipPickerCapacity][32] {};
    int value[kFlipPickerCapacity] {}; // hit percent (-1 if none), or CE event for button pickers
    char detail[kFlipPickerCapacity][16] {}; // beside the name: how many are left
    char note[24] {}; // beside the title
    bool magnify = false; // present the window enlarged
    bool startActive = false;
    bool cancelIsPointer = false;
    char title[40] {};
};
void flipPickerOpen(const FlipPicker& picker);
int flipPickerTake();
void flipPickerClose();
bool flipPickerView(SDL_Rect& crop);

// Snapshot actual CE buttons in navigation order, including sparse lists.
// Close before dispatching an event (the handler may run another picker).
class FlipButtonPicker {
public:
    explicit FlipButtonPicker(FlipPickerKind kind, bool startActive = false)
    {
        spec.kind = kind;
        spec.startActive = startActive;
        spec.cancelIsPointer = kind == FlipPickerKind::MainMenu;
    }
    ~FlipButtonPicker();
    FlipButtonPicker(const FlipButtonPicker&) = delete;
    FlipButtonPicker& operator=(const FlipButtonPicker&) = delete;
    void addButton(int windowId, int buttonId);
    void add(SDL_Rect rect, int event);
    int poll();

private:
    FlipPicker spec;
    bool open = false;
};

// The engine owns the lists, their scroll offsets and item lifetimes.
// The pad and the overlay only see this snapshot and return one command.
enum class FlipNavKind { None, Inventory, UseItemOn, Loot, Steal, Barter, PipBoy, WorldMap };
enum class FlipNavCmd {
    None, Activate, Up, Down, Left, Right, PageUp, PageDown,
    Primary, Quick, Secondary, Examine, Cancel, TabPrev, TabNext,
    Pointer, // WorldMap: the stick took over
};

struct FlipNavState {
    FlipNavKind kind = FlipNavKind::None;
    bool active = false;
    SDL_Rect focusRect {};
    SDL_Rect paneRect {};
    char title[48] {};
    char itemText[96] {};
    char subText[96] {};
    char aLabel[20] {};
    char xLabel[20] {};
    char yLabel[20] {};
    char l1Label[20] {};
    char bLabel[16] {};
    char lrLabel[16] {};
    bool showTabs = false;
    bool showPages = false;
    bool warnTone = false;
};

void flipNavOpen(FlipNavKind kind);
void flipNavSetState(const FlipNavState& state);
void flipNavSetPolling(bool polling);
FlipNavCmd flipNavTake();
bool flipNavActive();
void flipNavDeactivate();
void flipNavClose();

struct FlipNavPollGuard {
    explicit FlipNavPollGuard(bool polling);
    ~FlipNavPollGuard();
    FlipNavPollGuard(const FlipNavPollGuard&) = delete;
    FlipNavPollGuard& operator=(const FlipNavPollGuard&) = delete;

private:
    bool previous;
};

enum class FlipKeyKind { None, ConfirmYesNo, ConfirmOk, DialogReview, CharacterSheet, CharacterCreation, PerkDialog, Automap, SaveLoad, RestInterrupt, CharacterPicker };

// Only poll() routes pad input. Unrelated nested input loops (name entry,
// options, etc.) never inherit the parent's bindings or repeat state.
class FlipKeyScope {
public:
    explicit FlipKeyScope(FlipKeyKind kind);
    ~FlipKeyScope();
    FlipKeyScope(const FlipKeyScope&) = delete;
    FlipKeyScope& operator=(const FlipKeyScope&) = delete;
    int poll();

private:
    FlipKeyKind kind;
};

// A text box of the engine's. The on-screen keyboard is open while this
// exists and feeds the loop that reads the box through inputGetInput().
class FlipTextEntry {
public:
    // `box` is the part of the window to show enlarged.
    FlipTextEntry(int windowId, SDL_Rect box, bool fileName = false);
    ~FlipTextEntry();
    FlipTextEntry(const FlipTextEntry&) = delete;
    FlipTextEntry& operator=(const FlipTextEntry&) = delete;
    // The text so far, before each poll: words start with a capital.
    void show(const char* text, size_t length);

private:
    bool open = false;
};

// svga.cc: what to show enlarged above the keyboard. Returns the number of
// pictures, or 0 while the keyboard is closed.
// The pointer has no use then, and could cover the text.
int flipKeyboardView(SDL_Rect (&src)[2], SDL_Rect (&dst)[2]);

// HUD message mirror (display_monitor.cc).
void flipToastAdd(const char* message);

// svga.cc: the transform of the last presented frame.
void flipSetView(bool fullFrame, const SDL_Rect& src, const SDL_Rect& dst);
// svga.cc: the status strip in output pixels at any zoom, empty when none shows.
void flipSetIndicators(const SDL_Rect& dock);

// object.cc: objects within `radius` hexes on one elevation, and whether
// the player can see `object` (CE's sight blockers, like walk highlights).
struct Object;
int flipObjectsNear(int tile, int elevation, int radius, Object** out, int capacity);
bool flipObjectInSight(Object* object);

// character_selector.cc: screen rectangles of the picker's red buttons (take,
// modify, create, back) and of its pair of arrows, while it's open.
enum FlipCharacterButton { kCharacterTake, kCharacterModify, kCharacterCreate, kCharacterBack, kCharacterArrows, kCharacterButtons };
bool characterSelectorFlipButtons(SDL_Rect (&button)[kCharacterButtons]);

// inventory.cc: the loot screen is open on its own (no quantity dialog,
// not stealing), so Y may take everything.
bool inventoryFlipCanTakeAll();

// loadsave.cc: editable default description for a new save.
void flipDefaultSaveName(char* out, size_t size);

} // namespace fallout
