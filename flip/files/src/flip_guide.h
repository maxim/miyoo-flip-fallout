#pragma once

// Miyoo Flip controls cheat sheet, drawn while Select is held alone.
//
// Context controls shown on screen when they apply (flip_hud.h):
//   World zoom: R3 in, L3 out: 1.0x to 2.0x. Only these change it. The
//     HUD and status strip stay 1:1; a badge names the new level.
//   Menus:      R3 toggles a temporary 2x reading zoom, L3 clears it
//   Replies:    R3 in, L3 out: full screen, reader with hints, 2x; B full
//   Map, exploring or on your turn:
//     R1       tap: Skilldex; hold: fine aim, also in menus (slow pointer,
//              1 px taps where the D-pad moves it)
//     Select   tap: quick panels (Skilldex, Pip-Boy, Character, Local Map,
//              and the healing you carry): D-pad up/down choose, A or Y
//              open or use, B or the pointer cancel; hold: this guide.
//              Both show the battery's charge
//   After D-pad walking (any zoom, movement hex, pointer untouched):
//     A        talk / open / take / loot / use the marked object (never attacks)
//     L1       next marked object when several are close (else: recenter)
//     right stick, B or the arrow cursor return A to an ordinary click
//   Combat, your turn:
//     L1       cycle nearby targets outside your party and team, nearest first
//              (else: recenter); A attacks as usual. Hit chance enlarged.
//     Y        end turn; Select + Y ends combat (and starts it outside)
//              A strip above the HUD repeats these three.
//   Aimed Shot: D-pad choose part (window enlarged), A or Y shoot, B cancel
//   Skilldex:   D-pad up/down choose, A or Y use, B cancel
//   Quantity:   up/down +/-1 (hold: tens), left/right +/-10, A OK, B cancel
//   Dialogue:   L2 barter, R2 review, X party tactics, Y ask about a topic
//              (Fallout 1); also in reader
//   Lists:      D-pad focus, A choose, B back, pointer stick resumes clicks
//              (then B is a right-click until the D-pad or Take all)
//   Inventory:  A actions, Y default, L1 inspect; loot Y take all
//   Trade:      A move, X stack / exact cash, Y offer, B talk
//   Pip-Boy:    L1/R1 tabs, L2/R2 pages, left/right column or detail page
//   Character:  arrows select/adjust, L1/R1 section, Y done, B cancel;
//              a new one: X name
//   New game:   left/right premade character, A take, X modify, Y create a
//              new one, B back; after the stick, A clicks until the D-pad
//   World map:  up/down town, left/right page, A go / go on / enter, Y
//              explore here, B stop, then pointer (the D-pad takes over
//              again), L1 center on the party
//   Automap:    A detail, Y scanner, B close; save/load A slot, B back
//   Select + X  Sneak on/off outside conversations (reply 1 in them)
//   Text boxes: the keyboard (flip_keyboard.h) opens by itself
//   New save:   name prefilled (place, day); Y, Y saves; B first clears it
//
// Call fallout::drawFlipGuide() once per frame after the scene (and movie)
// and before SDL_RenderPresent. Everything is plain filled rectangles from a
// built-in bitmap font: no textures, fonts, files or heap allocations. The
// rectangle list is built once per state (rpu / zoom level / UI
// zoom / logical size / walk layout) into a fixed static buffer, then each frame issues one
// SDL_RenderFillRects call per color run. The renderer's draw color, blend
// mode and clip rect are restored before returning.

#include <SDL.h>
#include <algorithm>
#include <iterator>

#include "flip_assist.h"
#include "flip_controls.h"
#include "flip_pad.h"

namespace fallout {
namespace flip_guide_detail {

// Proportional bitmap font. Rows are separated by '/', '#' is ink. Rows 0-6
// are cap height, rows 7-8 hold descenders. Width is the first row's length.
struct Glyph {
    char ch;
    const char* bits;
};

enum : char {
    kArrowUp = '\x01',
    kArrowDown = '\x02',
    kArrowLeft = '\x03',
    kArrowRight = '\x04',
};

static const Glyph kGlyphs[] = {
    { ' ', ".../.../..." },
    { '-', "..../..../..../####" },
    { '/', "....#/...#./...#./..#../.#.../.#.../#...." },
    { '+', "...../..#../..#../#####/..#../..#../....." },
    { ':', "./././#/././#" },
    { '.', "././././././#" },
    { '*', "../../../##/##" },
    { ',', "../../../../../.#/.#/#." },
    { '\'', "#/#/#" },
    { '"', "#.#/#.#/#.#" },
    { '!', "#/#/#/#/#/./#" },
    { '?', ".###./#...#/....#/...#./..#../...../..#.." },
    { '(', "..#/.#./#../#../#../.#./..#" },
    { ')', "#../.#./..#/..#/..#/.#./#.." },
    { '%', "##..#/##.#./...#./..#../.#.../.#.##/#..##" },
    { '|', "#/#/#/#/#/#/#" },
    { ';', "../../../.#/../../.#/#." },
    { '&', ".##../#..#./#.#../.#.../#.#.#/#..#./.##.#" },
    { '#', ".#.#./.#.#./#####/.#.#./#####/.#.#./.#.#." },
    { '=', "...../...../#####/...../#####" },
    { '<', "...#/..#./.#../#.../.#../..#./...#" },
    { '>', "#.../.#../..#./...#/..#./.#../#..." },
    { '[', "##/#./#./#./#./#./##" },
    { ']', "##/.#/.#/.#/.#/.#/##" },
    { '_', "...../...../...../...../...../...../#####" },
    { '$', "..#../.####/#.#../.###./..#.#/####./..#.." },
    { kArrowUp, "..#../.###./#.#.#/..#../..#../..#../..#.." },
    { kArrowDown, "..#../..#../..#../..#../#.#.#/.###./..#.." },
    { kArrowLeft, "...../..#../.#.../#####/.#.../..#../....." },
    { kArrowRight, "...../..#../...#./#####/...#./..#../....." },
    { '0', ".###./#...#/#..##/#.#.#/##..#/#...#/.###." },
    { '1', ".#./##./.#./.#./.#./.#./###" },
    { '2', ".###./#...#/....#/...#./..#../.#.../#####" },
    { '3', "####./....#/....#/.###./....#/....#/####." },
    { '4', "...#./..##./.#.#./#..#./#####/...#./...#." },
    { '5', "#####/#..../####./....#/....#/#...#/.###." },
    { '6', ".###./#..../#..../####./#...#/#...#/.###." },
    { '7', "#####/....#/...#./..#../.#.../.#.../.#..." },
    { '8', ".###./#...#/#...#/.###./#...#/#...#/.###." },
    { '9', ".###./#...#/#...#/.####/....#/....#/.###." },
    { 'A', ".###./#...#/#...#/#####/#...#/#...#/#...#" },
    { 'B', "####./#...#/#...#/####./#...#/#...#/####." },
    { 'C', ".###./#...#/#..../#..../#..../#...#/.###." },
    { 'D', "####./#...#/#...#/#...#/#...#/#...#/####." },
    { 'E', "#####/#..../#..../####./#..../#..../#####" },
    { 'F', "#####/#..../#..../####./#..../#..../#...." },
    { 'G', ".###./#...#/#..../#.###/#...#/#...#/.####" },
    { 'H', "#...#/#...#/#...#/#####/#...#/#...#/#...#" },
    { 'I', "###/.#./.#./.#./.#./.#./###" },
    { 'J', "..###/...#./...#./...#./#..#./#..#./.##.." },
    { 'K', "#...#/#..#./#.#../##.../#.#../#..#./#...#" },
    { 'L', "#..../#..../#..../#..../#..../#..../#####" },
    { 'M', "#...#/##.##/#.#.#/#.#.#/#...#/#...#/#...#" },
    { 'N', "#...#/##..#/#.#.#/#..##/#...#/#...#/#...#" },
    { 'O', ".###./#...#/#...#/#...#/#...#/#...#/.###." },
    { 'P', "####./#...#/#...#/####./#..../#..../#...." },
    { 'Q', ".###./#...#/#...#/#...#/#.#.#/#..#./.##.#" },
    { 'R', "####./#...#/#...#/####./#.#../#..#./#...#" },
    { 'S', ".####/#..../#..../.###./....#/....#/####." },
    { 'T', "#####/..#../..#../..#../..#../..#../..#.." },
    { 'U', "#...#/#...#/#...#/#...#/#...#/#...#/.###." },
    { 'V', "#...#/#...#/#...#/#...#/#...#/.#.#./..#.." },
    { 'W', "#...#/#...#/#...#/#.#.#/#.#.#/##.##/#...#" },
    { 'X', "#...#/#...#/.#.#./..#../.#.#./#...#/#...#" },
    { 'Y', "#...#/#...#/.#.#./..#../..#../..#../..#.." },
    { 'Z', "#####/....#/...#./..#../.#.../#..../#####" },
    { 'a', "...../...../.###./....#/.####/#...#/.####" },
    { 'b', "#..../#..../####./#...#/#...#/#...#/####." },
    { 'c', "..../..../.###/#.../#.../#.../.###" },
    { 'd', "....#/....#/.####/#...#/#...#/#...#/.####" },
    { 'e', "...../...../.###./#...#/#####/#..../.###." },
    { 'f', "..##/.#../####/.#../.#../.#../.#.." },
    { 'g', "...../...../.####/#...#/#...#/#...#/.####/....#/.###." },
    { 'h', "#..../#..../####./#...#/#...#/#...#/#...#" },
    { 'i', "#/./#/#/#/#/#" },
    { 'j', "..#/.../..#/..#/..#/..#/..#/#.#/.#." },
    { 'k', "#.../#.../#..#/#.#./##../#.#./#..#" },
    { 'l', "#./#./#./#./#./#./.#" },
    { 'm', "...../...../##.#./#.#.#/#.#.#/#.#.#/#.#.#" },
    { 'n', "...../...../####./#...#/#...#/#...#/#...#" },
    { 'o', "...../...../.###./#...#/#...#/#...#/.###." },
    { 'p', "...../...../####./#...#/#...#/#...#/####./#..../#...." },
    { 'q', "...../...../.####/#...#/#...#/#...#/.####/....#/....#" },
    { 'r', "..../..../#.##/##../#.../#.../#..." },
    { 's', "...../...../.####/#..../.###./....#/####." },
    { 't', ".#../.#../####/.#../.#../.#../..##" },
    { 'u', "...../...../#...#/#...#/#...#/#...#/.####" },
    { 'v', "...../...../#...#/#...#/#...#/.#.#./..#.." },
    { 'w', "...../...../#...#/#...#/#.#.#/#.#.#/.#.#." },
    { 'x', "...../...../#...#/.#.#./..#../.#.#./#...#" },
    { 'y', "...../...../#...#/#...#/#...#/#...#/.####/....#/.###." },
    { 'z', "...../...../#####/...#./..#../.#.../#####" },
};

struct Color {
    Uint8 r, g, b, a;
};

inline bool sameColor(const Color& x, const Color& y)
{
    return x.r == y.r && x.g == y.g && x.b == y.b && x.a == y.a;
}

// Palette: calm dark glass, warm off-white basics, amber Select layer,
// teal RPU-only extras, green "on" state.
constexpr Color kBackdrop { 10, 12, 18, 222 };
constexpr Color kPanelBasics { 255, 255, 255, 12 };
constexpr Color kPanelSelect { 242, 184, 75, 24 };
constexpr Color kRule { 52, 58, 76, 255 };
constexpr Color kText { 245, 242, 235, 255 };
constexpr Color kMuted { 150, 158, 176, 255 };
constexpr Color kInk { 18, 21, 29, 255 };
constexpr Color kCapBasic { 234, 230, 219, 255 };
constexpr Color kCapBasicLip { 138, 134, 126, 255 };
constexpr Color kAmber { 245, 186, 72, 255 };
constexpr Color kAmberLip { 160, 112, 30, 255 };
constexpr Color kTeal { 88, 210, 190, 255 };
constexpr Color kTealLip { 36, 128, 114, 255 };
constexpr Color kPadDim { 66, 74, 92, 255 };
constexpr Color kOn { 140, 216, 146, 255 };
constexpr Color kOff { 40, 45, 58, 255 };
constexpr Color kOffText { 138, 146, 163, 255 };

struct Batch {
    Color color;
    int start;
    int count;
};

constexpr int kMaxRects = 4096;
constexpr int kMaxBatches = 160;
constexpr int kScale = 2; // font pixel size for body text
constexpr int kCapH = 22; // keycap face height
constexpr int kCapLip = 3; // keycap bottom lip

struct Cache {
    SDL_Rect rects[kMaxRects];
    Batch batches[kMaxBatches];
    int rectCount;
    int batchCount;
    int overflow; // dropped rects or text wider than its slot
    int missing; // characters without a glyph
    bool valid;
    int key;
    int width;
    int height;
};

inline Cache& cache()
{
    static Cache instance {};
    return instance;
}

inline void fill(Cache& c, Color color, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    if (c.rectCount >= kMaxRects) {
        c.overflow++;
        return;
    }
    Batch* batch = c.batchCount > 0 ? &c.batches[c.batchCount - 1] : nullptr;
    if (batch == nullptr || !sameColor(batch->color, color)) {
        if (c.batchCount >= kMaxBatches) {
            c.overflow++;
            return;
        }
        batch = &c.batches[c.batchCount++];
        batch->color = color;
        batch->start = c.rectCount;
        batch->count = 0;
    }
    c.rects[c.rectCount++] = SDL_Rect { x, y, w, h };
    batch->count++;
}

// Rounded rectangle from non-overlapping strips, safe for translucent colors.
inline void roundRect(Cache& c, Color color, int x, int y, int w, int h)
{
    fill(c, color, x + 2, y, w - 4, 1);
    fill(c, color, x + 1, y + 1, w - 2, 1);
    fill(c, color, x, y + 2, w, h - 4);
    fill(c, color, x + 1, y + h - 2, w - 2, 1);
    fill(c, color, x + 2, y + h - 1, w - 4, 1);
}

inline const char* glyphBits(char ch)
{
    for (const Glyph& glyph : kGlyphs) {
        if (glyph.ch == ch) {
            return glyph.bits;
        }
    }
    return nullptr;
}

inline int glyphWidth(const char* bits)
{
    int width = 0;
    while (bits[width] != '\0' && bits[width] != '/') {
        width++;
    }
    return width;
}

inline int textWidth(const char* str, int scale)
{
    int width = 0;
    for (const char* p = str; *p != '\0'; ++p) {
        const char* bits = glyphBits(*p);
        if (bits != nullptr) {
            width += (glyphWidth(bits) + 1) * scale;
        }
    }
    return width > 0 ? width - scale : 0;
}

// Draws text with its cap top at y. Ink runs are merged horizontally within a
// row and vertically across rows, so stems become single rectangles.
inline int text(Cache& c, Color color, int x, int y, const char* str, int scale, int maxWidth = 0)
{
    int pen = x;
    for (const char* p = str; *p != '\0'; ++p) {
        const char* bits = glyphBits(*p);
        if (bits == nullptr) {
            c.missing++;
            continue;
        }

        SDL_Rect runs[48];
        int runCount = 0;
        int row = 0;
        int column = 0;
        int runStart = -1;
        for (const char* q = bits;; ++q) {
            const char ch = *q;
            if (ch == '#') {
                if (runStart < 0) {
                    runStart = column;
                }
                column++;
                continue;
            }
            if (runStart >= 0) {
                const int rx = pen + runStart * scale;
                const int ry = y + row * scale;
                const int rw = (column - runStart) * scale;
                bool merged = false;
                for (int i = 0; i < runCount; i++) {
                    if (runs[i].x == rx && runs[i].w == rw && runs[i].y + runs[i].h == ry) {
                        runs[i].h += scale;
                        merged = true;
                        break;
                    }
                }
                if (!merged && runCount < 48) {
                    runs[runCount++] = SDL_Rect { rx, ry, rw, scale };
                }
                runStart = -1;
            }
            if (ch == '.') {
                column++;
            } else if (ch == '/') {
                row++;
                column = 0;
            } else {
                break;
            }
        }
        for (int i = 0; i < runCount; i++) {
            fill(c, color, runs[i].x, runs[i].y, runs[i].w, runs[i].h);
        }
        pen += (glyphWidth(bits) + 1) * scale;
    }

    const int width = textWidth(str, scale);
    if (maxWidth > 0 && width > maxWidth) {
        c.overflow++;
    }
    return width;
}

// Keycap with a darker lip below the face. Returns its width.
inline int keycap(Cache& c, Color face, Color lip, int x, int y, const char* label)
{
    const int textW = textWidth(label, kScale);
    int w = textW + 12;
    if (w < 24) {
        w = 24;
    }
    roundRect(c, lip, x, y + kCapLip, w, kCapH);
    roundRect(c, face, x, y, w, kCapH);
    text(c, kInk, x + (w - textW) / 2, y + 4, label, kScale);
    return w;
}

// D-pad glyph, 22x22. lit: -1 = whole pad, 0..3 = up/down/left/right arm.
inline int dpad(Cache& c, Color base, Color lit, int x, int y, int arm)
{
    const Color body = arm < 0 ? lit : base;
    fill(c, body, x + 7, y, 8, 22);
    fill(c, body, x, y + 7, 7, 8);
    fill(c, body, x + 15, y + 7, 7, 8);
    switch (arm) {
    case 0:
        fill(c, lit, x + 7, y, 8, 8);
        break;
    case 1:
        fill(c, lit, x + 7, y + 14, 8, 8);
        break;
    case 2:
        fill(c, lit, x, y + 7, 8, 8);
        break;
    case 3:
        fill(c, lit, x + 14, y + 7, 8, 8);
        break;
    default:
        break;
    }
    fill(c, kInk, x + 9, y + 9, 4, 4);
    return 22;
}

inline int chip(Cache& c, int right, int y, const char* label, bool on)
{
    const int textW = textWidth(label, kScale);
    const int w = textW + 20;
    const int x = right - w;
    roundRect(c, on ? kOn : kOff, x, y, w, 26);
    text(c, on ? kInk : kOffText, x + 10, y + 6, label, kScale);
    return w;
}

// Body and nub, filled as far as the battery is charged: 12 x 10 pixels.
inline void batteryGlyph(Cache& c, Color tone, int x, int y, int percent)
{
    fill(c, tone, x, y, 10, 1);
    fill(c, tone, x, y + 9, 10, 1);
    fill(c, tone, x, y, 1, 10);
    fill(c, tone, x + 9, y, 1, 10);
    fill(c, tone, x + 10, y + 3, 2, 4);
    fill(c, tone, x + 2, y + 2, std::max(1, 6 * std::clamp(percent, 0, 100) / 100), 6);
}

// The battery's charge on a line of text, ending at `right`: "64%", amber when
// low, green while charging. Returns its width, 0 when the charge is unknown.
inline int charge(Cache& c, int right, int y, const assist::Battery& battery)
{
    if (battery.percent < 0) return 0;
    char label[8];
    std::snprintf(label, sizeof(label), "%d%%", std::clamp(battery.percent, 0, 100));
    const int w = 18 + textWidth(label, kScale);
    const Color tone = battery.charging ? kOn : battery.low() ? kAmber : kText;
    batteryGlyph(c, tone, right - w, y + 2, battery.percent);
    text(c, tone, right - w + 18, y, label, kScale);
    return w;
}

struct Row {
    const char* cap; // keycap label; nullptr for none
    int pad; // -2 = no d-pad, -1 = whole pad, 0..3 = arm
    const char* label;
};

constexpr int kRowH = 28;
constexpr int kLabelOffset = 82;

inline void rows(Cache& c, const Row* list, int count, int x, int y, int right, Color face, Color lip, int rowH = kRowH)
{
    for (int i = 0; i < count; i++) {
        const Row& row = list[i];
        const int top = y + i * rowH;
        int pen = x;
        if (row.pad >= -1) {
            pen += dpad(c, kPadDim, face, pen, top, row.pad) + 6;
        }
        if (row.cap != nullptr) {
            pen += keycap(c, face, lip, pen, top, row.cap) + 6;
        }
        int labelX = x + kLabelOffset;
        if (pen + 4 > labelX) {
            labelX = pen + 4;
        }
        text(c, kText, labelX, top + 4, row.label, kScale, right - labelX);
    }
}

// `step` indexes thumb::worldZoomScale.
inline const char* zoomLabel(int step)
{
    static const char* const labels[] = { "ZOOM 1.0x", "ZOOM 1.5x", "ZOOM 1.75x", "ZOOM 2.0x" };
    static_assert(std::size(labels) == thumb::worldZoomMax + 1);
    return labels[std::clamp(step, 0, thumb::worldZoomMax)];
}

inline void build(Cache& c, bool rpu, int zoomStep, bool uiZoom, bool walk, const assist::Battery& battery, int width, int height)
{
    c.rectCount = 0;
    c.batchCount = 0;
    c.overflow = 0;
    c.missing = 0;

    const int ox = width > 640 ? (width - 640) / 2 : 0;
    const int oy = height > 480 ? (height - 480) / 2 : 0;

    fill(c, kBackdrop, 0, 0, width, height);

    // Title, state chips and battery.
    text(c, kText, ox + 20, oy + 15, "CONTROLS", 3);
    int right = ox + 620;
    right -= chip(c, right, oy + 14, uiZoom ? "UI 2x" : zoomLabel(zoomStep), uiZoom || zoomStep > 0) + 8;
    right -= chip(c, right, oy + 14, walk ? "WALK" : "CLASSIC", walk) + 14;
    charge(c, right, oy + 20, battery);
    fill(c, kRule, ox + 16, oy + 50, 608, 2);

    // Column panels.
    const int panelTop = oy + 58;
    const int panelH = 410;
    const int leftX = ox + 16;
    const int rightX = ox + 324;
    roundRect(c, kPanelBasics, leftX, panelTop, 300, panelH);
    roundRect(c, kPanelSelect, rightX, panelTop, 300, panelH);

    text(c, kMuted, leftX + 12, panelTop + 10, "BASICS", kScale);
    text(c, kAmber, rightX + 12, panelTop + 10, "HOLD SELECT (TAP: PANELS)", kScale, 300 - 2 * 12);

    const int rowTop = panelTop + 36;
    // Both layouts use the same pitch so switching never reflows the
    // Select column under the reader's eye.
    constexpr int rowH = 26;

    static const Row classic[] = {
        { "LS", -1, "Cursor/nudge/reply" },
        { "A", -2, "Click / hold: drag" },
        { "B", -2, "Right click / cycle" },
        { "X", -2, "Inventory" },
        { "Y", -2, "End turn / confirm" },
        { "RS", -2, "Pan view" },
        { "L3", -2, "Zoom out (1x-2x)" },
        { "R3", -2, "Zoom in / UI 2x" },
        { "L1", -2, "Recenter / target" },
        { "R1", -2, "Skilldex / hold: fine" },
        { "L2", -2, "Swap hands" },
        { "R2", -2, "Item mode" },
        { "START", -2, "Back / options" },
    };
    // Walk: D-pad walks on the map outside combat and nudges the cursor
    // everywhere else; the sticks swap roles.
    static const Row walking[] = {
        { nullptr, -1, "Walk/nudge/reply" },
        { "RS", -2, "Cursor" },
        { "LS", -2, "Pan view" },
        { "A", -2, "Click / drag / use" },
        { "B", -2, "Right click / cycle" },
        { "X", -2, "Inventory" },
        { "Y", -2, "Hold run / end turn" },
        { "L3", -2, "Zoom out (1x-2x)" },
        { "R3", -2, "Zoom in / UI 2x" },
        { "L1", -2, "Recenter / target" },
        { "R1", -2, "Skilldex / hold: fine" },
        { "L2", -2, "Swap hands" },
        { "R2", -2, "Item mode" },
        { "START", -2, "Back / options" },
    };
    if (walk) {
        rows(c, walking, sizeof(walking) / sizeof(walking[0]), leftX + 12, rowTop, leftX + 296, kCapBasic, kCapBasicLip, rowH);
    } else {
        rows(c, classic, sizeof(classic) / sizeof(classic[0]), leftX + 12, rowTop, leftX + 296, kCapBasic, kCapBasicLip, rowH);
    }

    static const Row selectTop[] = {
        { "R2", -2, "SAVE menu" },
        { "L2", -2, "LOAD menu" },
        { "R1", -2, "Highlight loot" },
        { "L1", -2, "Map" },
    };
    const int sx = rightX + 12;
    const int sRight = rightX + 292;
    rows(c, selectTop, 4, sx, rowTop, sRight, kAmber, kAmberLip, rowH);

    // Dialogue replies: four caps in reply order.
    {
        const int top = rowTop + 4 * rowH;
        int pen = sx;
        static const char* const replyCaps[] = { "X", "A", "B", "Y" };
        for (const char* cap : replyCaps) {
            pen += keycap(c, kAmber, kAmberLip, pen, top, cap) + 4;
        }
        // Outside conversations X, A and B are the skill keys 1-3 (X toggles
        // Sneak) and Y starts or ends combat.
        text(c, kText, pen + 8, top + 4, "1-4/X Snk/Y Cbt", kScale, sRight - (pen + 8));
    }

    static const char kRsUp[] = { 'R', 'S', ' ', kArrowUp, '\0' };
    static const char kRsDown[] = { 'R', 'S', ' ', kArrowDown, '\0' };
    static const char kRsLeft[] = { 'R', 'S', ' ', kArrowLeft, '\0' };
    static const char kRsRight[] = { 'R', 'S', ' ', kArrowRight, '\0' };
    static const Row selectBottom[] = {
        { kRsUp, -2, "Character" },
        { kRsDown, -2, "Inventory" },
        { kRsLeft, -2, "Skills" },
        { kRsRight, -2, "Pip-Boy" },
        { "L3", -2, "Classic layout" },
    };
    static const Row selectBottomClassic[] = {
        { kRsUp, -2, "Character" },
        { kRsDown, -2, "Inventory" },
        { kRsLeft, -2, "Skills" },
        { kRsRight, -2, "Pip-Boy" },
        { "L3", -2, "Walk layout" },
    };
    rows(c, walk ? selectBottom : selectBottomClassic, 5, sx, rowTop + 5 * rowH, sRight, kAmber, kAmberLip, rowH);

    if (rpu) {
        const int top = rowTop + 10 * rowH + 2;
        fill(c, kTealLip, sx, top, 276, 2);
        text(c, kTeal, sx, top + 8, "RPU ONLY", kScale);
        static const Row rpuRows[] = {
            { nullptr, 0, "Regroup" },
            { nullptr, 1, "Loot" },
            { nullptr, 2, "Holster" },
            { nullptr, 3, "Heal" },
        };
        // 2x2 grid: up/down on the first line, left/right on the second.
        for (int i = 0; i < 4; i++) {
            const int cx = sx + (i % 2) * 140;
            const int cy = top + 28 + (i / 2) * rowH;
            dpad(c, kPadDim, kTeal, cx, cy, rpuRows[i].pad);
            text(c, kText, cx + 30, cy + 4, rpuRows[i].label, kScale, 140 - 34);
        }
        text(c, kMuted, sx + 112, top + 8, "with SELECT", kScale);
    }
}

inline int keycapWidth(const char* label)
{
    const int w = textWidth(label, kScale) + 12;
    return w < 24 ? 24 : w;
}

struct Hint {
    const char* cap; // nullptr: plain connecting word
    const char* label;
    bool confirm; // green keycap
};

constexpr int kHintGap = 18;

inline int hintWidth(const Hint* list, int count, int gap = kHintGap)
{
    int width = 0;
    for (int i = 0; i < count; i++) {
        if (i > 0) {
            width += list[i].cap != nullptr ? gap : 8;
        }
        if (list[i].cap != nullptr) {
            width += keycapWidth(list[i].cap) + 6;
        }
        width += textWidth(list[i].label, kScale);
    }
    return width;
}

inline void hints(Cache& c, const Hint* list, int count, int centerX, int top, int maxWidth, int gap = kHintGap)
{
    const int width = hintWidth(list, count, gap);
    if (width > maxWidth) {
        c.overflow++;
    }
    int pen = centerX - width / 2;
    for (int i = 0; i < count; i++) {
        const Hint& hint = list[i];
        if (i > 0) {
            pen += hint.cap != nullptr ? gap : 8;
        }
        if (hint.cap != nullptr) {
            pen += keycap(c, hint.confirm ? kOn : kCapBasic, hint.confirm ? kTealLip : kCapBasicLip, pen, top, hint.cap) + 6;
            pen += text(c, kText, pen, top + 4, hint.label, kScale);
        } else {
            pen += text(c, kMuted, pen, top + 4, hint.label, kScale);
        }
    }
}

// Reply reader strip, at the top of the magnified dialogue.
inline Cache& readerCache()
{
    static Cache instance {};
    return instance;
}

constexpr int kReaderStripH = 38;

inline void buildReader(Cache& c, int width, bool barter = false, bool review = false, bool tactics = false, bool ask = false)
{
    c.rectCount = 0;
    c.batchCount = 0;
    c.overflow = 0;
    c.missing = 0;
    const int ox = width > 640 ? (width - 640) / 2 : 0;
    const int left = ox + 12;
    const int stripW = 616;
    roundRect(c, kBackdrop, left, 4, stripW, kReaderStripH);
    static const char kUpDown[] = { kArrowUp, kArrowDown, '\0' };
    static const char kSides[] = { kArrowLeft, kArrowRight, '\0' };
    // Companions can't be asked about topics, so seven shortcuts is the most.
    const bool compact = barter && (tactics || ask);
    Hint reader[7];
    int n = 0;
    reader[n++] = { kUpDown, compact ? "Pick" : "Choose", false };
    reader[n++] = { "A", compact ? "Say" : "Answer", true };
    reader[n++] = { kSides, "Page", false };
    if (barter) reader[n++] = { "L2", compact ? "Trade" : "Barter", false };
    if (review) reader[n++] = { "R2", "Log", false };
    if (tactics) reader[n++] = { "X", "Tactics", false };
    else if (ask) reader[n++] = { "Y", "Ask", false };
    reader[n++] = { "B", "Ptr", false };
    hints(c, reader, n, left + stripW / 2, 11, stripW - 24, n == 7 ? 6 : n == 6 ? 9 : kHintGap);
}

inline void logicalSize(SDL_Renderer* renderer, int* width, int* height)
{
    SDL_RenderGetLogicalSize(renderer, width, height);
    if (*width <= 0 || *height <= 0) {
        if (SDL_GetRendererOutputSize(renderer, width, height) != 0 || *width <= 0 || *height <= 0) {
            *width = 640;
            *height = 480;
        }
    }
}

// While set, submit() adds to this cache instead of drawing, so that svga.cc can
// tell whether the overlay changed.
inline Cache* collecting = nullptr;

// Draws a built cache, restoring draw color, blend mode and clip rect.
inline void submit(SDL_Renderer* renderer, const Cache& c)
{
    if (collecting) {
        Cache& out = *collecting;
        if (out.rectCount + c.rectCount > kMaxRects || out.batchCount + c.batchCount > kMaxBatches) {
            out.overflow = 1;
            return;
        }
        for (int i = 0; i < c.batchCount; ++i) {
            Batch batch = c.batches[i];
            batch.start += out.rectCount;
            out.batches[out.batchCount++] = batch;
        }
        SDL_memcpy(out.rects + out.rectCount, c.rects, c.rectCount * sizeof(SDL_Rect));
        out.rectCount += c.rectCount;
        return;
    }

    Uint8 r = 0;
    Uint8 g = 0;
    Uint8 b = 0;
    Uint8 a = 0;
    SDL_BlendMode blend = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
    SDL_GetRenderDrawBlendMode(renderer, &blend);

#if SDL_VERSION_ATLEAST(2, 0, 4)
    const bool clipped = SDL_RenderIsClipEnabled(renderer) == SDL_TRUE;
#else
    const bool clipped = false;
#endif
    SDL_Rect clip { 0, 0, 0, 0 };
    if (clipped) {
        SDL_RenderGetClipRect(renderer, &clip);
        SDL_RenderSetClipRect(renderer, nullptr);
    }

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    for (int i = 0; i < c.batchCount; i++) {
        const Batch& batch = c.batches[i];
        SDL_SetRenderDrawColor(renderer, batch.color.r, batch.color.g, batch.color.b, batch.color.a);
        SDL_RenderFillRects(renderer, &c.rects[batch.start], batch.count);
    }

    if (clipped) {
        SDL_RenderSetClipRect(renderer, &clip);
    }
    SDL_SetRenderDrawBlendMode(renderer, blend);
    SDL_SetRenderDrawColor(renderer, r, g, b, a);
}

} // namespace flip_guide_detail

inline void drawFlipGuide(SDL_Renderer* renderer, bool rpu, int zoomStep, bool uiZoom, const assist::Battery& battery)
{
    namespace d = flip_guide_detail;
    if (renderer == nullptr) {
        return;
    }

    int width = 0;
    int height = 0;
    d::logicalSize(renderer, &width, &height);

    d::Cache& c = d::cache();
    // The layout comes from the pad; a Select+L3 swap rebuilds the cache.
    const bool walk = flipWalkEnabled();
    const int key = (rpu ? 1 : 0) | (uiZoom ? 2 : 0) | (walk ? 4 : 0) | (zoomStep << 3)
        | (battery.charging ? 32 : 0) | ((battery.percent + 1) << 6);
    if (!c.valid || c.key != key || c.width != width || c.height != height) {
        d::build(c, rpu, zoomStep, uiZoom, walk, battery, width, height);
        c.valid = true;
        c.key = key;
        c.width = width;
        c.height = height;
    }
    d::submit(renderer, c);
}

inline void drawFlipReader(SDL_Renderer* renderer, bool barter, bool review, bool tactics, bool ask)
{
    namespace d = flip_guide_detail;
    if (renderer == nullptr) {
        return;
    }
    int width = 0;
    int height = 0;
    d::logicalSize(renderer, &width, &height);
    d::Cache& c = d::readerCache();
    const int key = barter | (review << 1) | (tactics << 2) | (ask << 3);
    if (!c.valid || c.width != width || c.height != height || c.key != key) {
        d::buildReader(c, width, barter, review, tactics, ask);
        c.key = key;
        c.valid = true;
        c.width = width;
        c.height = height;
    }
    d::submit(renderer, c);
}

} // namespace fallout
