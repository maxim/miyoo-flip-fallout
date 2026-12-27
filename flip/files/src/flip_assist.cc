// Engine queries behind the handheld assists. Everything
// here reads game state or starts the same actions as a mouse click; no
// combat action, save data or object state is changed by the queries.
#include "flip_assist_engine.h"

#include "actions.h"
#include "animation.h"
#include "art.h"
#include "combat.h"
#include "critter.h"
#include "display_monitor.h"
#include "game.h"
#include "game_mouse.h"
#include "interface.h"
#include "inventory.h"
#include "item.h"
#include "map.h"
#include "mouse.h"
#include "object.h"
#include "party_member.h"
#include "proto.h"
#include "proto_instance.h"
#include "scripts.h"
#include "sfall_script_hooks.h"
#include "stat.h"
#include "tile.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#if defined(__linux__)
#include <dirent.h>
#endif

namespace fallout {
namespace assist {

namespace {

SDL_Rect screenRect(Object* object)
{
    Rect r;
    objectGetRect(object, &r);
    return { r.left, r.top, r.right - r.left + 1, r.bottom - r.top + 1 };
}

bool sceneryProto(Object* object, Proto** proto)
{
    return protoGetProto(object, proto) != -1 && *proto != nullptr;
}

// The safe default action for one object, or kVerbNone. Mirrors the hand
// cursor (game_mouse.cc), minus anything hostile or merely examinable.
int verbFor(Object* object)
{
    if (object == nullptr || object == gDude || (object->flags & OBJECT_HIDDEN) != OBJECT_NONE) return kVerbNone;
    const ProtoId pid(object);
    const auto type = FrmId(object).objectType();
    if (!pid.valid() || pid.objectType() != type || artIsObjectTypeHidden(type)) return kVerbNone;
    Proto* proto = nullptr;
    switch (type) {
    case OBJ_TYPE_ITEM:
        if (!sceneryProto(object, &proto)) return kVerbNone;
        // Containers that suppress highlighting (the Vault 13 skeleton)
        // still open, like CE's loot shortcut.
        // Empty ones have nothing to offer.
        if (proto->item.type == ITEM_TYPE_CONTAINER) return object->data.inventory.length > 0 ? kVerbOpen : kVerbNone;
        return (object->flags & OBJECT_NO_HIGHLIGHT) == OBJECT_NONE ? kVerbTake : kVerbNone;
    case OBJ_TYPE_CRITTER:
        if ((object->flags & OBJECT_NO_HIGHLIGHT) != OBJECT_NONE) return kVerbNone;
        if (critterIsDead(object)) {
            return critterFlagCheck(pid, CRITTER_NO_STEAL) || object->data.inventory.length == 0 ? kVerbNone : kVerbLoot;
        }
        // Living critters: talk only. Never steal, attack or push. Animals
        // carry the talk flag too (a cave rat would get "Talk"), so offer
        // it to people, party members and anyone not fighting the player.
        if (!_obj_action_can_talk_to(object) || object->data.critter.combat.whoHitMe == gDude) return kVerbNone;
        if (objectIsPartyMember(object)) return kVerbTalk;
        switch (critterGetKillType(object)) {
        case KILL_TYPE_MAN:
        case KILL_TYPE_WOMAN:
        case KILL_TYPE_CHILD:
        case KILL_TYPE_SUPER_MUTANT:
        case KILL_TYPE_GHOUL:
        case KILL_TYPE_ROBOT:
        case KILL_TYPE_DEATH_CLAW:
            return kVerbTalk;
        default:
            return kVerbNone;
        }
    case OBJ_TYPE_SCENERY:
        if (!_obj_action_can_use(object) || !sceneryProto(object, &proto)) return kVerbNone;
        switch (proto->scenery.type) {
        case SCENERY_TYPE_DOOR:
            // An open door is passable; closing it is rarely what you want.
            return objectIsOpen(object) ? kVerbNone : kVerbOpen;
        case SCENERY_TYPE_STAIRS:
        case SCENERY_TYPE_ELEVATOR:
        case SCENERY_TYPE_LADDER_UP:
        case SCENERY_TYPE_LADDER_DOWN:
            return kVerbUse;
        default:
            // Generic usable scenery does something only with a script.
            return object->sid != -1 ? kVerbUse : kVerbNone;
        }
    default:
        return kVerbNone;
    }
}

bool generic(Object* object)
{
    Proto* proto = nullptr;
    return FrmId(object).objectType() == OBJ_TYPE_SCENERY && sceneryProto(object, &proto)
        && proto->scenery.type == SCENERY_TYPE_GENERIC;
}

void insert(Target* out, int& count, int capacity, const Target& t)
{
    int at = count;
    while (at > 0 && out[at - 1].score > t.score) at--;
    if (at >= capacity) return;
    if (count < capacity) count++;
    for (int i = count - 1; i > at; i--) out[i] = out[i - 1];
    out[at] = t;
}

bool centreInside(const SDL_Rect& r, const SDL_Rect& view)
{
    const SDL_Point centre { r.x + r.w / 2, r.y + r.h / 2 };
    return SDL_PointInRect(&centre, &view);
}

} // namespace

int collectSmart(Target* out, int capacity, const SDL_Rect& view)
{
    if (gDude == nullptr || !tileIsValid(gDude->tile)) return 0;
    Object* near[256];
    const int found = flipObjectsNear(gDude->tile, gDude->elevation, kSmartRadius, near, 256);
    int count = 0;
    for (int i = 0; i < found; i++) {
        Object* object = near[i];
        const int verb = verbFor(object);
        if (verb == kVerbNone) continue;
        const SDL_Rect rect = screenRect(object);
        if (rect.w <= 1 || rect.h <= 1 || !centreInside(rect, view)) continue;
        if (!flipObjectInSight(object)) continue;
        const int distance = objectGetDistanceBetween(gDude, object);
        if (distance > kSmartRadius) continue;
        const int facing = object->tile == gDude->tile ? 0
                                                       : facingDifference(gDude->rotation, tileGetRotationTo(gDude->tile, object->tile));
        Target t { object, verb, smartScore(distance, facing, generic(object)), rect };
        targetName(t.name, sizeof(t.name), objectGetName(object));
        insert(out, count, capacity, t);
    }
    return count;
}

bool performSmart(Object* object, int verb, const SDL_Rect& view)
{
    // Re-validate: the object must still be a current candidate with the
    // same action (it may have been picked up, opened or killed).
    Target list[kSmartTargets];
    const int count = collectSmart(list, kSmartTargets, view);
    bool present = false;
    for (int i = 0; i < count; i++) present |= list[i].object == object && list[i].verb == verb;
    if (!present) return false;
    switch (verb) {
    case kVerbTalk:
        return actionTalk(gDude, object) != -1;
    case kVerbLoot:
        return actionLootCritter(gDude, object) != -1;
    case kVerbTake:
        return actionPickUp(gDude, object) != -1;
    case kVerbOpen:
        if (FrmId(object).objectType() == OBJ_TYPE_ITEM) return actionPickUp(gDude, object) != -1;
        return _action_use_an_object(gDude, object) != -1;
    case kVerbUse:
        return _action_use_an_object(gDude, object) != -1;
    default:
        return false;
    }
}

int collectCombatTargets(Target* out, int capacity, const SDL_Rect& view)
{
    if (gDude == nullptr || !tileIsValid(gDude->tile)) return 0;
    Object* near[512];
    const int found = flipObjectsNear(gDude->tile, gDude->elevation, 16, near, 512);
    int count = 0;
    for (int i = 0; i < found; i++) {
        Object* object = near[i];
        if (object == gDude || FrmId(object).objectType() != OBJ_TYPE_CRITTER
            || (object->flags & OBJECT_HIDDEN) != OBJECT_NONE || critterIsDead(object)
            || objectIsPartyMember(object)
            || object->data.critter.combat.team == gDude->data.critter.combat.team) continue;
        const SDL_Rect rect = screenRect(object);
        if (rect.w <= 1 || rect.h <= 1 || !centreInside(rect, view)) continue;
        insert(out, count, capacity, { object, kVerbNone, objectGetDistanceBetween(gDude, object), rect });
    }
    return count;
}

int collectHealing(Healing* out, int capacity)
{
    if (gDude == nullptr) return 0;
    int count = 0;
    const Inventory& pack = gDude->data.inventory;
    for (int i = 0; i < pack.length; i++) {
        Object* item = pack.items[i].item;
        if (itemGetType(item) != ITEM_TYPE_DRUG || !itemIsHealing(item)) continue;
        int kind = 0;
        while (kind < count && out[kind].pid != item->pid) kind++;
        if (kind == capacity) continue;
        if (kind == count) {
            count++;
            out[kind] = { item->pid };
            targetName(out[kind].name, sizeof(out[kind].name), objectGetName(item));
        }
        out[kind].count += pack.items[i].quantity;
    }
    // Up from the first panel then lands on the mildest one.
    std::stable_partition(out, out + count, [](const Healing& kind) {
        return ProtoId(kind.pid) != ItemProtoTypeId::Stimpak;
    });
    return count;
}

void takeHealing(int pid, bool& paid)
{
    if (critterGetHitPoints(gDude) >= critterGetStat(gDude, STAT_MAXIMUM_HIT_POINTS)) {
        displayMonitorAddMessage("You're already at full health.");
        return;
    }
    // As on opening the inventory. A walk over to use this very item on somebody
    // would otherwise go on without it.
    int cleared;
    do cleared = reg_anim_clear(gDude);
    while (cleared == 0);
    if (cleared == -2) {
        displayMonitorAddMessage("You can't do that right now.");
        return;
    }
    // Leave one that's ready in a hand for last.
    Object* chosen = nullptr;
    const Inventory& pack = gDude->data.inventory;
    for (int i = 0; i < pack.length; i++) {
        Object* item = pack.items[i].item;
        if (item->pid != pid) continue;
        if (chosen == nullptr || (chosen->flags & OBJECT_EQUIPPED) != OBJECT_NONE) chosen = item;
    }
    if (chosen == nullptr) return;

    const int cost = isInCombat() && !paid ? inventoryGetInvenApCost() : 0;
    int& ap = gDude->data.critter.combat.ap;
    if (cost > ap) {
        char text[64];
        std::snprintf(text, sizeof(text), "You need %d action points to use that.", cost);
        displayMonitorAddMessage(text);
        return;
    }
    // From here on, the same steps as Use in the inventory.
    InterfaceItemAction left, right;
    interfaceGetItemActions(&left, &right);
    // Rolling the counter would hold up the panel, which shows HP itself.
    interfaceSetHitPointsRoll(false);
    if (drugItemTakeDrug(gDude, chosen) == USE_ITEM_RESULT_REMOVE) {
        itemRemoveWithReason(gDude, chosen, 1, RemoveInventoryObjectHookReason::ConsumeDrug);
        _obj_connect(chosen, gDude->tile, gDude->elevation, nullptr);
        objectDestroy(chosen);
    }
    interfaceUpdateItems(false, left, right);
    interfaceRenderHitPoints(true);
    interfaceSetHitPointsRoll(true);
    if (!isInCombat()) return;
    paid = true;
    ap -= cost;
    interfaceRenderActionPoints(ap, _combat_free_move);
}

bool aimAt(Object* object)
{
    const SDL_Rect r = screenRect(object);
    // The torso, or the nearest point that belongs to this critter's art.
    const int cx = r.x + r.w / 2;
    const int ys[] = { r.y + r.h * 45 / 100, r.y + r.h * 35 / 100, r.y + r.h * 55 / 100, r.y + r.h * 25 / 100, r.y + r.h * 65 / 100 };
    const int xs[] = { cx, cx - 3, cx + 3 };
    for (int y : ys) {
        for (int x : xs) {
            if (_obj_intersects_with(object, x, y) == 0) continue;
            if (gameMouseGetMode() != GAME_MOUSE_MODE_CROSSHAIR) gameMouseSetMode(GAME_MOUSE_MODE_CROSSHAIR);
            _mouse_set_position(x, y);
            return true;
        }
    }
    return false;
}

bool hitReadout(Readout& readout)
{
    const Readout last = readout;
    readout = {};
    if (!isInCombat() || gameMouseGetMode() != GAME_MOUSE_MODE_CROSSHAIR) return false;
    Object* target = gameMouseGetObjectUnderCursor(OBJ_TYPE_CRITTER, false, gElevation);
    if (target == nullptr || target == gDude || critterIsDead(target)) return false;
    HitMode hitMode;
    bool aiming;
    if (interfaceGetCurrentHitMode(&hitMode, &aiming) == -1) return false;
    readout.target = target;
    readout.ap = weaponGetActionPointCost(gDude, hitMode, aiming);
    const char* name = objectGetName(target);
    std::snprintf(readout.name, sizeof(readout.name), "%s", name != nullptr ? name : "");
    const auto shot = _combat_check_bad_shot(gDude, target, hitMode, aiming);
    // Too far for a melee attack: CE can walk up to the target and attack.
    // Looking for the way tries a path to every hex in reach, too slow to
    // repeat on each poll, so keep the answer until something changes. The
    // rest that matters, such as who's in the way, only changes during
    // attacks and other turns: wait for those to end, and then look again.
    if (shot == COMBAT_BAD_SHOT_OUT_OF_RANGE || shot == COMBAT_BAD_SHOT_NOT_ENOUGH_AP) {
        if (gameUiIsDisabled()) return false;
        readout.reach = { target, critterGetWeaponForHitMode(gDude, hitMode), target->tile, gDude->tile,
            gDude->data.critter.combat.ap, _combat_free_move, hitMode, aiming };
        if (last.valid && last.reach == readout.reach) {
            readout = last;
            return true;
        }
        MeleeApproach approach;
        const bool canAttack = _combat_to_hit(target, &readout.chance, &approach);
        if (approach.tile != -1) {
            readout.walkAp = approach.movementAp;
            readout.problem = canAttack ? nullptr : "NEED AP";
            readout.valid = true;
            return true;
        }
    }
    switch (shot) {
    case COMBAT_BAD_SHOT_OK:
        if (!_combat_to_hit(target, &readout.chance)) readout.problem = "NO SHOT";
        break;
    case COMBAT_BAD_SHOT_NO_AMMO:
        readout.problem = "NO AMMO";
        break;
    case COMBAT_BAD_SHOT_OUT_OF_RANGE:
        readout.problem = "OUT OF RANGE";
        break;
    case COMBAT_BAD_SHOT_NOT_ENOUGH_AP:
        readout.problem = "NEED AP";
        break;
    case COMBAT_BAD_SHOT_AIM_BLOCKED:
        readout.problem = "BLOCKED";
        break;
    default:
        readout.problem = "NO SHOT";
        break;
    }
    readout.valid = true;
    return true;
}

namespace {

#if defined(__linux__)
bool readLine(const char* path, char* out, size_t size)
{
    FILE* stream = std::fopen(path, "r");
    if (stream == nullptr) return false;
    const bool ok = std::fgets(out, static_cast<int>(size), stream) != nullptr;
    std::fclose(stream);
    if (ok) out[std::strcspn(out, "\r\n")] = '\0';
    return ok;
}
#endif

} // namespace

void pollBattery(Battery& battery, Uint32 now)
{
    if (!battery.due(now)) return;
    battery.schedule(now);
    battery.percent = -1;
    battery.charging = false;
#if defined(__linux__)
    // A handful of small sysfs reads every 30 seconds. No power-supply
    // class (desktop, container) simply means no badge.
    static const char kRoot[] = "/sys/class/power_supply";
    DIR* dir = opendir(kRoot);
    if (dir == nullptr) return;
    while (dirent* entry = readdir(dir)) {
        if (entry->d_name[0] == '.') continue;
        char path[320], value[64];
        std::snprintf(path, sizeof(path), "%s/%s/type", kRoot, entry->d_name);
        if (!readLine(path, value, sizeof(value)) || std::strcmp(value, "Battery") != 0) continue;
        std::snprintf(path, sizeof(path), "%s/%s/capacity", kRoot, entry->d_name);
        if (!readLine(path, value, sizeof(value))) continue;
        const int percent = batteryPercent(value);
        if (percent < 0) continue;
        std::snprintf(path, sizeof(path), "%s/%s/status", kRoot, entry->d_name);
        const bool charging = readLine(path, value, sizeof(value)) && batteryCharging(value);
        if (battery.percent < 0 || percent < battery.percent) {
            battery.percent = percent;
            battery.charging = charging;
        }
    }
    closedir(dir);
#endif
}

} // namespace assist

void flipDefaultSaveName(char* out, size_t size)
{
    auto usable = [](const char* s) { return s != nullptr && s[0] != '\0' && std::strcmp(s, "Error") != 0; };
    const char* city = mapGetCityName(gMapHeader.index);
    const char* map = mapGetName(gMapHeader.index, gElevation);
    // "Arroyo Village", "Arroyo Temple of Trials"; the city alone if the map
    // name is missing or already contains it.
    char place[64] = "";
    if (usable(city) && usable(map) && std::strstr(map, city) == nullptr) std::snprintf(place, sizeof(place), "%s %s", city, map);
    else if (usable(map)) std::snprintf(place, sizeof(place), "%s", map);
    else if (usable(city)) std::snprintf(place, sizeof(place), "%s", city);
    const int day = static_cast<int>(gameTimeGetTime() / GAME_TIME_TICKS_PER_DAY) + 1;
    assist::saveName(out, size, place, day);
}

} // namespace fallout
