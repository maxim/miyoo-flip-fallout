#pragma once

// Miyoo Flip view geometry: the player's world zoom (L3/R3) and the temporary
// 2x reading zoom of menus. Pure state and arithmetic in game (renderer
// logical) coordinates: no engine calls, no allocation, so it can be tested
// in isolation. svga.cc feeds it facts each frame and copies the texture
// rects it returns. The scene and its software cursor are always magnified
// together, so hit tests stay in game coordinates (no click offset).

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace fallout {
namespace flip_view {

// The world zoom magnifies only the map above the interface bar. Integer
// source sizes at 640x380 are 427x253 (1.5x) and 320x190 (2x). Only the
// player changes the level; everything below moves the crop, never its size.
constexpr int kReadingZoom = 2; // menus: the whole screen
// Zoom steps ease with this time constant (about 0.3 s to settle).
constexpr float kZoomTau = 0.06f;
// The camera catches up with the player or the pointer a little softer.
constexpr float kFollowTau = 0.12f;
constexpr float kPushTau = 0.06f;
// The normal gait advances once per ~100–117 ms. Interpolate each new
// sample immediately, rather than easing to a stop between footfalls.
constexpr float kStrideFrame = 0.108f;
// The pointer moves the view only when it enters this edge margin.
constexpr float kReadingMargin = 0.2f;
// Whatever happens, an active pointer stays this far inside the crop.
constexpr float kPointerInset = 4.0f;
// A larger move of the player between two frames is a new map or elevator,
// not a stride (up to 32 px) or a pan (32x24 px per scroll). Across a menu
// any visible change counts: a closed menu restores the exact same view.
constexpr SDL_Point kJump { 128, 96 };
constexpr SDL_Point kResumeJump { 32, 24 };

struct Facts {
    int width = 640; // whole texture
    int height = 480;
    int barHeight = 0; // interface bar kept at 1:1 at the bottom (0: none)
    bool active = false; // program active, no movie
    bool walkLayout = false; // flipWalkEnabled()
    bool magnified = false; // flipMagnified(): reading zoom of a menu
    bool world = false; // flipWorldShown(): the plain map, combat included
    float worldZoom = 1.0f; // flipWorldZoom(): the level chosen by the player
    bool walking = false; // flipWalking()
    float strideFrame = kStrideFrame; // shorter for the run gait
    bool cursorActive = false; // flipPointerActive(): used since the last walk
    bool panning = false; // flipPanning(): manual map scrolling
    bool combat = false;
    bool hasFocus = false; // player position known on this map
    SDL_Point focus {}; // player centre in game coordinates
    SDL_Point cursor {}; // pointer hot spot in game coordinates
    Uint32 ticks = 0;
};

struct Plan {
    int copies = 1; // 1: single copy; 2: world + bar
    SDL_Rect src[2] {};
    SDL_Rect dst[2] {};
    bool fullFrame = true; // single 1:1 copy (src[0]/dst[0] unused)
    bool marker = false; // cursor lies outside the magnified map
    SDL_Point markerAt {}; // marker position in output coordinates
};

enum class Camera {
    Hold, // the crop stays where it is while the map scrolls beneath it
    Follow, // on the player, with any initial distance easing away
    Pointer, // pushed by the pointer at the edges
};

struct State {
    bool resumeSnap = true; // the next world frame appears without easing
    bool recenter = false; // request: ease back to the player
    float zoom = 1.0f;
    bool hasCamera = false;
    Camera camera = Camera::Follow;
    float cx = 0.0f; // centre of the crop
    float cy = 0.0f;
    // Follow: the player's interpolated travel line plus a decaying offset.
    float lineX = 0.0f;
    float lineY = 0.0f;
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    SDL_Point target {};
    float remaining = 0.0f;
    // The previous world frame.
    bool hasSeen = false;
    SDL_Point seen {}; // focus
    bool hasCursor = false;
    SDL_Point cursor {};
    SDL_Rect crop {};
    bool hasReading = false;
    SDL_Rect reading {};
    Uint32 lastTicks = 0;

    // CE moved the map under a walking player: keep the scenery still.
    void scrolled(int dx, int dy)
    {
        seen.x -= dx;
        seen.y -= dy;
        if (!hasCamera) return;
        // Rebase BOTH ends of the interpolation, not just the current view.
        cx -= dx;
        cy -= dy;
        lineX -= dx;
        lineY -= dy;
        target.x -= dx;
        target.y -= dy;
    }
};

inline float approach(float value, float target, float dt, float tau)
{
    const float k = 1.0f - std::exp(-dt / tau);
    value += (target - value) * k;
    return value;
}

// Distance from the map's edge at which walking scrolls CE's own buffer.
// Unzoomed, only near the edges. Magnified, stay close to the centre: spare
// map pixels are needed on every side of the crop (106x63 at 1.5x), even
// across a fast reversal.
inline SDL_Point walkMargin(bool zoomed, int width, int height)
{
    if (!zoomed) return { 120, 80 };
    return { width / 2 - 52, height / 2 - 32 };
}

// Clamp a crop centre so the whole integer crop lies on the map and can
// reach its first and last pixel.
inline float insideMap(float centre, int view, int map)
{
    const int low = view / 2;
    return std::clamp(centre, static_cast<float>(low), static_cast<float>(map - view + low));
}

// Follow from wherever the camera is now, easing the distance away.
inline void follow(State& s, SDL_Point focus)
{
    s.camera = Camera::Follow;
    s.lineX = static_cast<float>(focus.x);
    s.lineY = static_cast<float>(focus.y);
    s.offsetX = s.cx - s.lineX;
    s.offsetY = s.cy - s.lineY;
    s.target = focus;
    s.remaining = 0.0f;
}

inline bool gliding(const State& s)
{
    return s.offsetX != 0.0f || s.offsetY != 0.0f;
}

inline void jumpTo(State& s, SDL_Point focus)
{
    s.cx = static_cast<float>(focus.x);
    s.cy = static_cast<float>(focus.y);
    follow(s, focus);
}

inline void trackPlayer(State& s, const Facts& f, float dt, bool jumped)
{
    if (f.focus.x != s.target.x || f.focus.y != s.target.y) {
        s.target = f.focus;
        s.remaining = f.strideFrame;
        if (jumped) {
            // Recentring scrolled the map itself. Keep showing the old
            // scenery and glide from there.
            s.lineX = static_cast<float>(f.focus.x);
            s.lineY = static_cast<float>(f.focus.y);
            s.remaining = 0.0f;
        }
    }
    if (s.remaining > 0) {
        const float step = std::min(dt, s.remaining);
        const float blend = step / s.remaining;
        s.lineX += (f.focus.x - s.lineX) * blend;
        s.lineY += (f.focus.y - s.lineY) * blend;
        s.remaining -= step;
    }
    s.offsetX = approach(s.offsetX, 0.0f, dt, kFollowTau);
    s.offsetY = approach(s.offsetY, 0.0f, dt, kFollowTau);
    if (std::fabs(s.offsetX) < 0.25f && std::fabs(s.offsetY) < 0.25f) s.offsetX = s.offsetY = 0.0f;
    s.cx = s.lineX + s.offsetX;
    s.cy = s.lineY + s.offsetY;
}

// One axis of the pointer push: ease the crop until the pointer is outside
// the comfort margin, but never let it touch the edge meanwhile.
inline float pushAxis(float centre, int view, int map, int pointer, float dt, bool ease)
{
    centre = insideMap(centre, view, map);
    if (ease) {
        const float reach = view * (0.5f - kReadingMargin);
        const float wanted = insideMap(std::clamp(centre, pointer - reach, pointer + reach), view, map);
        centre = approach(centre, wanted, dt, kPushTau);
        if (std::fabs(centre - wanted) < 0.25f) centre = wanted;
    }
    const float limit = view / 2.0f - kPointerInset;
    return insideMap(std::clamp(centre, pointer - limit, pointer + limit), view, map);
}

inline Plan readingPlan(State& s, const Facts& f)
{
    Plan p;
    SDL_Rect& r = s.reading;
    r.w = f.width / kReadingZoom;
    r.h = f.height / kReadingZoom;
    if (!f.walkLayout || !s.hasReading) {
        // Classic layout: the original cursor-centred zoom.
        r.x = f.cursor.x - r.w / 2;
        r.y = f.cursor.y - r.h / 2;
    } else {
        // Walk layout: hold still while the pointer moves inside the
        // middle of the view; push only at the edges.
        const int mx = static_cast<int>(r.w * kReadingMargin);
        const int my = static_cast<int>(r.h * kReadingMargin);
        if (f.cursor.x < r.x + mx) r.x = f.cursor.x - mx;
        if (f.cursor.x > r.x + r.w - mx) r.x = f.cursor.x - (r.w - mx);
        if (f.cursor.y < r.y + my) r.y = f.cursor.y - my;
        if (f.cursor.y > r.y + r.h - my) r.y = f.cursor.y - (r.h - my);
    }
    r.x = std::clamp(r.x, 0, f.width - r.w);
    r.y = std::clamp(r.y, 0, f.height - r.h);
    s.hasReading = true;
    p.fullFrame = false;
    p.src[0] = r;
    p.dst[0] = { 0, 0, f.width, f.height };
    return p;
}

inline Plan plan(State& s, const Facts& f)
{
    Plan p;
    const float dt = s.lastTicks == 0 || f.ticks < s.lastTicks
        ? 0.0f
        : std::min((f.ticks - s.lastTicks) / 1000.0f, 0.1f);
    s.lastTicks = f.ticks;

    const bool usable = f.active && f.width > 0 && f.height > 0;
    if (!usable || !f.magnified) s.hasReading = false;
    const int worldH = f.height - std::clamp(f.barHeight, 0, f.height / 2);
    if (!usable || f.magnified || !f.world) {
        // Menus, dialogue, movies, a sleeping program: exactly 1:1, or the
        // reading zoom. The camera waits and comes back without animation.
        s.resumeSnap = true;
        return usable && f.magnified ? readingPlan(s, f) : p;
    }

    const bool resumed = s.resumeSnap;
    const SDL_Point limit = resumed ? kResumeJump : kJump;
    const bool jumped = f.hasFocus && s.hasSeen
        && (std::abs(f.focus.x - s.seen.x) > limit.x || std::abs(f.focus.y - s.seen.y) > limit.y);
    // Menus have their own pointer travel. It isn't a push of the map.
    const bool moved = !resumed && s.hasCursor && (f.cursor.x != s.cursor.x || f.cursor.y != s.cursor.y);
    const bool recenter = s.recenter && f.hasFocus;
    s.resumeSnap = s.recenter = false;
    const SDL_Point before = s.hasSeen ? s.seen : f.focus;
    if (f.hasFocus) {
        s.hasSeen = true;
        s.seen = f.focus;
    }
    s.hasCursor = true;
    s.cursor = f.cursor;

    const float target = std::max(1.0f, f.worldZoom);
    const float zoomed = s.zoom;
    s.zoom = resumed ? target : approach(s.zoom, target, dt, kZoomTau);
    if (std::fabs(s.zoom - target) < 0.004f) s.zoom = target;
    const SDL_Rect map { 0, 0, f.width, worldH };
    if (s.zoom <= 1.0f) {
        s.hasCamera = false; // the next zoom starts on the player
        s.crop = map;
        return p;
    }

    const int viewW = std::clamp(static_cast<int>(std::lround(f.width / s.zoom)), 1, f.width);
    const int viewH = std::clamp(static_cast<int>(std::lround(worldH / s.zoom)), 1, worldH);
    const bool pointing = f.cursorActive || f.combat;
    const bool onBar = f.cursor.y >= worldH;
    if (!s.hasCamera) {
        s.hasCamera = true;
        if (f.hasFocus && SDL_PointInRect(&f.focus, &map)) {
            jumpTo(s, f.focus);
            if (pointing) s.camera = Camera::Hold;
        } else {
            // Panned away from the player: zoom into what's on screen.
            s.cx = f.width / 2.0f;
            s.cy = worldH / 2.0f;
            s.camera = Camera::Hold;
        }
    }

    auto clampCentre = [&] {
        s.cx = insideMap(s.cx, viewW, f.width);
        s.cy = insideMap(s.cy, viewH, worldH);
    };
    if (recenter) {
        // HOME scrolls the map itself. Glide from the scenery that was on
        // screen, as far as the buffer still holds it.
        clampCentre();
        s.cx += f.focus.x - before.x;
        s.cy += f.focus.y - before.y;
        clampCentre();
        follow(s, f.focus);
    } else if (f.panning) {
        s.camera = Camera::Hold;
    } else if (f.walking && !pointing && f.hasFocus) {
        if (s.camera != Camera::Follow) {
            clampCentre();
            follow(s, f.focus);
        }
    } else if (moved && pointing) {
        s.camera = onBar ? Camera::Hold : Camera::Pointer;
    } else if (pointing && s.camera == Camera::Follow && s.remaining <= 0 && !gliding(s)) {
        s.camera = Camera::Hold;
    }
    if (jumped && !recenter && (resumed || s.camera != Camera::Follow || !gliding(s))) {
        jumpTo(s, f.focus); // another map or floor
    } else if (s.camera == Camera::Follow && f.hasFocus) {
        trackPlayer(s, f, dt, jumped);
    } else if (pointing && !onBar
        && (s.camera == Camera::Pointer || (s.zoom != zoomed && SDL_PointInRect(&f.cursor, &s.crop)))) {
        // Zooming in keeps a visible pointer in view. One left behind by
        // walking doesn't drag the view to it.
        const bool ease = s.camera == Camera::Pointer;
        s.cx = pushAxis(s.cx, viewW, f.width, f.cursor.x, dt, ease);
        s.cy = pushAxis(s.cy, viewH, worldH, f.cursor.y, dt, ease);
    }

    // Clamp only the visible rectangle. Map limits or the initial zoom
    // can temporarily prevent centring without altering the travel line.
    SDL_Rect world { 0, 0, viewW, viewH };
    // Round the anchor before subtracting the integer centre. With an odd
    // crop size, approaching from opposite sides must give the same pixel.
    world.x = std::clamp(static_cast<int>(std::lround(s.cx)) - world.w / 2, 0, f.width - world.w);
    world.y = std::clamp(static_cast<int>(std::lround(s.cy)) - world.h / 2, 0, worldH - world.h);
    s.crop = world;

    p.fullFrame = false;
    p.copies = worldH < f.height ? 2 : 1;
    p.src[0] = world;
    p.dst[0] = map;
    p.src[1] = { 0, worldH, f.width, f.height - worldH };
    p.dst[1] = p.src[1];

    // The pointer is above the bar but outside the magnified map: show where.
    if (!onBar && !SDL_PointInRect(&f.cursor, &world)) {
        const int ox = (f.cursor.x - world.x) * f.width / world.w;
        const int oy = (f.cursor.y - world.y) * worldH / world.h;
        p.marker = true;
        p.markerAt = { std::clamp(ox, 6, f.width - 7), std::clamp(oy, 6, worldH - 7) };
    }
    return p;
}

// Small amber diamond with a dark rim at a clamped edge position.
inline void drawMarker(SDL_Renderer* renderer, SDL_Point at)
{
    Uint8 r = 0, g = 0, b = 0, a = 0;
    SDL_BlendMode blend = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
    SDL_GetRenderDrawBlendMode(renderer, &blend);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    const SDL_Rect rim[] = {
        { at.x - 1, at.y - 6, 3, 13 }, { at.x - 3, at.y - 4, 7, 9 }, { at.x - 5, at.y - 2, 11, 5 },
        { at.x - 6, at.y - 1, 13, 3 },
    };
    const SDL_Rect ink[] = {
        { at.x, at.y - 4, 1, 9 }, { at.x - 2, at.y - 2, 5, 5 }, { at.x - 4, at.y, 9, 1 },
        { at.x - 3, at.y - 1, 7, 3 }, { at.x - 1, at.y - 3, 3, 7 },
    };
    SDL_SetRenderDrawColor(renderer, 18, 21, 29, 255);
    SDL_RenderFillRects(renderer, rim, 4);
    SDL_SetRenderDrawColor(renderer, 245, 186, 72, 255);
    SDL_RenderFillRects(renderer, ink, 5);
    SDL_SetRenderDrawBlendMode(renderer, blend);
    SDL_SetRenderDrawColor(renderer, r, g, b, a);
}

} // namespace flip_view
} // namespace fallout
