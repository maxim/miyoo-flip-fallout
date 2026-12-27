#include "flip_place.h"

#include "animation.h"
#include "color.h"
#include "critter.h"
#include "game.h"
#include "game_mouse.h"
#include "input.h"
#include "loadsave.h"
#include "map.h"
#include "object.h"
#include "palette.h"
#include "platform_compat.h"
#include "scripts.h"
#include "settings.h"
#include "worldmap.h"

#include <SDL.h>
#include <signal.h>
#include <sys/stat.h>
#include <time.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace fallout {
namespace {
using place::Signals;
using place::Step;

// spruceOS makes these directories, and removes them once it's done:
// sleep_helper.sh about 2 s after waking, save_poweroff.sh if it gives up.
constexpr char kSleeping[] = "/tmp/sleep_helper_started";
constexpr char kShuttingDown[] = "/tmp/save_poweroff.lock";
constexpr char kShutdownOwner[] = "/tmp/save_poweroff.lock/pid";

constexpr char kOnMap[] = "map";
constexpr char kOnWorldMap[] = "world map";

place::Keeper keeper;
Signals signals;
Uint32 signalsAt = 0;
long long suspended = 0; // as of the last read, in ms
long long suspendedBefore = 0; // when the current sleep began
bool inGame = false;
bool inMenu = false;
bool onWorldMap = false; // left it to save
Uint32 retryAt = 0; // after a save that failed

// Says that a place is waiting. Written last, so an unfinished save never counts.
void notePath(char (&path)[COMPAT_MAX_PATH])
{
    snprintf(path, sizeof(path), "%s\\SAVEGAME\\place.txt", settings.system.master_patches_path.c_str());
}

bool writeNote()
{
    char path[COMPAT_MAX_PATH];
    notePath(path);
    FILE* note = compat_fopen(path, "wt");
    if (note == nullptr) return false;
    bool written = fputs(onWorldMap ? kOnWorldMap : kOnMap, note) >= 0;
    // Saves don't include where the party was heading. Earlier builds stop
    // reading at the NUL.
    if (const auto goal = wmTripGoal()) written = written && fprintf(note, "%c%d %d", '\0', goal->x, goal->y) > 0;
    return fclose(note) == 0 && written;
}

bool removeNote()
{
    char path[COMPAT_MAX_PATH];
    notePath(path);
    return compat_remove(path) == 0;
}

long long sleepId()
{
    struct stat info;
    if (stat(kSleeping, &info) != 0) return 0;
#ifdef __linux__
    return info.st_ctim.tv_sec * 1000000000LL + info.st_ctim.tv_nsec;
#else
    return info.st_ctime;
#endif
}

// How long the device has been suspended since it started, in ms.
long long suspendedMs()
{
#ifdef __linux__
    timespec boot, running;
    clock_gettime(CLOCK_BOOTTIME, &boot);
    clock_gettime(CLOCK_MONOTONIC, &running);
    return (boot.tv_sec - running.tv_sec) * 1000LL + (boot.tv_nsec - running.tv_nsec) / 1000000;
#else
    return 0;
#endif
}

// A script that died leaves its lock behind, but no power-off is coming.
bool shuttingDown()
{
    struct stat info;
    if (stat(kShuttingDown, &info) != 0) return false;

    int pid = 0;
    if (FILE* owner = fopen(kShutdownOwner, "r")) {
        if (fscanf(owner, "%d", &pid) != 1) pid = 0;
        fclose(owner);
    }
    return pid <= 0 || kill(pid, 0) == 0 || errno != ESRCH;
}

void readSignals()
{
    constexpr Uint32 kReadMs = 100;
    const Uint32 now = SDL_GetTicks();
    if (now - signalsAt < kReadMs) return;
    signalsAt = now;

    // The device may be suspended before the game gets to see that the lid
    // closed, so a sleep counts from the read before.
    const long long sleep = sleepId();
    if (sleep != signals.sleep) suspendedBefore = suspended;
    suspended = suspendedMs();

    constexpr long long kClockNoiseMs = 50;
    signals = { sleep, sleep && suspended - suspendedBefore > kClockNoiseMs, shuttingDown() };
}

bool dudeCanGoOn()
{
    return (gDude->data.critter.combat.results & (DAM_DEAD | DAM_KNOCKED_OUT)) == 0;
}

bool canSave()
{
    // Saving stops animations: the lid alone mustn't call off what the player
    // is walking up to.
    if (!signals.shutdown && animationIsBusy(gDude)) return false;

    return inGame && !gameUiIsDisabled() && dudeCanGoOn()
        && !mapTransitionPending() && !scriptsHaveRequests()
        && _game_user_wants_to_quit == GAME_QUIT_REQUEST_NONE
        && SDL_TICKS_PASSED(SDL_GetTicks(), retryAt);
}

bool mapLoaded()
{
    return gMapHeader.name[0] != '\0';
}

// The world map unloads the area the party left, but a save needs one: stop on
// the road.
bool haveMap()
{
    return mapLoaded() || wmLoadLocalMap() == 0;
}

void save()
{
    const Uint32 start = SDL_GetTicks();
    removeNote();
    const bool saved = haveMap() && lsgSavePlace() && writeNote();
    if (!saved) {
        keeper.kept = 0;
        retryAt = SDL_GetTicks() + 500;
    }
    printf("Flip: %s in %u ms\n", saved ? "kept your place" : "couldn't keep your place", SDL_GetTicks() - start);
    fflush(stdout);
}

void reopenWorldMap()
{
    MapTransition transition {};
    transition.map = MAP_TRANSITION;
    mapSetTransition(&transition);
}

// Do nothing more that the saved place wouldn't have, until the power goes or
// spruce calls it off.
void waitForPowerOff()
{
    while (shuttingDown()) SDL_Delay(50);
    signals.shutdown = false;
}

Step nextStep(bool ready)
{
    readSignals();
    const Step step = keeper.next(signals, ready);
    if (step == Step::Forget) removeNote();
    return step;
}

} // namespace

void flipPlaceWatch(bool inPlay)
{
    inMenu = !inPlay;
    if (!inGame || nextStep(false) != Step::LeaveMenus) return;

    // Every menu, conversation and map closes when the player quits. Some
    // message boxes put the old request back, so ask every time.
    if (inMenu && !_isLoadingGame() && _game_user_wants_to_quit == GAME_QUIT_REQUEST_NONE) {
        _game_user_wants_to_quit = GAME_QUIT_REQUEST_PLACE;
    }
}

void flipPlaceKeep()
{
    if (!inGame) return;
    if (nextStep(canSave()) == Step::Save) save();
    if (keeper.kept == place::Keeper::kPowerOff) waitForPowerOff();
    if (!signals.shutdown && std::exchange(onWorldMap, false)) reopenWorldMap();
}

bool flipPlaceReached()
{
    if (_game_user_wants_to_quit != GAME_QUIT_REQUEST_PLACE) return false;
    _game_user_wants_to_quit = GAME_QUIT_REQUEST_NONE;
    inputEventQueueReset(); // meant for the menu that closed
    if (!mapLoaded()) onWorldMap = true;
    return true;
}

bool flipPlaceEscape()
{
    return inMenu && _game_user_wants_to_quit == GAME_QUIT_REQUEST_PLACE;
}

bool flipPlaceHurry()
{
    return inGame && signals.shutdown && keeper.kept != place::Keeper::kPowerOff;
}

void flipPlaceInGame(bool playing)
{
    inGame = playing;
    onWorldMap = false;
    if (std::exchange(keeper, {}).kept) removeNote();
}

bool flipPlaceWaiting()
{
    char path[COMPAT_MAX_PATH];
    notePath(path);
    return compat_access(path, 0) == 0;
}

bool flipPlaceRestore()
{
    char path[COMPAT_MAX_PATH];
    char where[48] = ""; // "map" or "world map", then maybe the trip's goal
    notePath(path);
    if (FILE* note = compat_fopen(path, "rt")) {
        where[fread(where, 1, sizeof(where) - 2, note)] = '\0';
        fclose(note);
    }
    SDL_Point goal;
    const bool heading = sscanf(where + strlen(where) + 1, "%d %d", &goal.x, &goal.y) == 2;
    // Only one try: a place that crashes the game mustn't keep it from starting.
    const bool onRoad = strcmp(where, kOnWorldMap) == 0;
    const bool known = onRoad || strcmp(where, kOnMap) == 0;
    if (!removeNote() || !known || !lsgLoadPlace()) {
        printf("Flip: couldn't go back to your place\n");
        fflush(stdout);
        return false;
    }
    if (heading) wmTripRemember(goal);
    if (onRoad) reopenWorldMap();
    printf("Flip: back to your place\n");
    fflush(stdout);
    return true;
}

} // namespace fallout
