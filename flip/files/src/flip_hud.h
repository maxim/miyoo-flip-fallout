#pragma once

// Miyoo Flip handheld HUD: the message toast, low-battery badge, smart
// target marker, combat hit readout, on-screen keyboard and the hint strips
// of the modal helpers. Plain filled rectangles with the guide's bitmap font, drawn in
// output (renderer logical) coordinates after the scene. Every function
// restores the renderer's draw state (see flip_guide_detail::submit).

#include "flip_assist.h"
#include "flip_guide.h"
#include "flip_keyboard.h"
#include "flip_pad.h"

namespace fallout {
namespace flip_hud {

using namespace flip_guide_detail;

constexpr Color kToastText { 245, 242, 235, 255 };
constexpr Color kGood { 140, 216, 146, 255 };
constexpr Color kFair { 245, 186, 72, 255 };
constexpr Color kPoor { 240, 96, 80, 255 };

inline Color fade(Color c, int alpha)
{
    c.a = static_cast<Uint8>(c.a * std::clamp(alpha, 0, 255) / 255);
    return c;
}

inline int advance(char ch, int scale)
{
    const char* bits = glyphBits(ch);
    return bits != nullptr ? (glyphWidth(bits) + 1) * scale : 0;
}

// Text for the bitmap font: unknown characters (accents, CE's knob) are
// skipped by text(); this only needs to measure the same way.
inline int runWidth(const char* s, int length, int scale)
{
    int width = 0;
    for (int i = 0; i < length; i++) width += advance(s[i], scale);
    return width > 0 ? width - scale : 0;
}

inline int textRun(Cache& c, Color color, int x, int y, const char* s, int length, int scale)
{
    char buffer[assist::kToastChars + 4];
    length = std::clamp(length, 0, static_cast<int>(sizeof(buffer)) - 1);
    std::memcpy(buffer, s, length);
    buffer[length] = '\0';
    return text(c, color, x, y, buffer, scale);
}

struct Line {
    const char* start;
    int length;
    bool ellipsis;
};

// Greedy word wrap. A word wider than the line is broken. When text is
// left over after maxLines, the last line gets "..." instead.
inline int wrap(const char* s, int maxWidth, int scale, Line* lines, int maxLines)
{
    int count = 0;
    const char* p = s;
    while (*p != '\0' && count < maxLines) {
        while (*p == ' ') p++;
        if (*p == '\0') break;
        const char* lineStart = p;
        const char* lastBreak = nullptr;
        int width = 0;
        const char* q = p;
        while (*q != '\0') {
            const int a = advance(*q, scale);
            if (width + a - scale > maxWidth && q > lineStart) break;
            if (*q == ' ') lastBreak = q;
            width += a;
            q++;
        }
        const char* end = q;
        if (*q != '\0' && lastBreak != nullptr && lastBreak > lineStart) end = lastBreak;
        lines[count++] = { lineStart, static_cast<int>(end - lineStart), false };
        p = end;
    }
    while (*p == ' ') p++;
    if (*p != '\0' && count > 0) {
        Line& last = lines[count - 1];
        last.ellipsis = true;
        const int dots = runWidth("...", 3, scale) + scale;
        while (last.length > 0 && runWidth(last.start, last.length, scale) + dots > maxWidth) last.length--;
        while (last.length > 0 && last.start[last.length - 1] == ' ') last.length--;
    }
    return count;
}

constexpr int kToastScale = 2;
constexpr int kToastLineH = 22; // cap 14 + descender 4 + 4
constexpr int kToastMaxLines = 3;

// Newest messages at the top of the screen, within [left, right). Returns
// the box, empty when there is nothing to show.
inline SDL_Rect buildToast(Cache& c, const assist::Toast& toast, Uint32 now, int left, int right, int top)
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    const assist::Toast::Entry* live[2];
    int n = toast.live(now, live, 2);
    if (n == 0) return {};
    const int maxWidth = right - left - 24;
    if (maxWidth < 80) return {};
    Line lines[2][kToastMaxLines];
    int counts[2] {};
    for (int i = 0; i < n; i++) counts[i] = wrap(live[i]->text, maxWidth, kToastScale, lines[i], kToastMaxLines);
    // Keep the newest whole: drop the older message if both don't fit.
    int first = 0;
    if (n == 2 && counts[0] + counts[1] > kToastMaxLines) first = 1;
    int total = 0, widest = 0, alpha = 0;
    for (int i = first; i < n; i++) {
        total += counts[i];
        alpha = std::max(alpha, assist::Toast::alpha(now - live[i]->at));
        for (int k = 0; k < counts[i]; k++) {
            const Line& l = lines[i][k];
            widest = std::max(widest, runWidth(l.start, l.length, kToastScale) + (l.ellipsis ? runWidth("...", 3, kToastScale) + kToastScale : 0));
        }
    }
    if (total == 0 || alpha == 0) return {};
    const int w = widest + 24;
    const int h = total * kToastLineH + 10;
    const int x = left + (right - left - w) / 2;
    roundRect(c, fade(kBackdrop, alpha), x, top, w, h);
    fill(c, fade(kAmber, alpha), x, top + 6, 3, h - 12);
    int y = top + 6;
    for (int i = first; i < n; i++) {
        const int a = assist::Toast::alpha(now - live[i]->at);
        // The older message is a little dimmer than the newest.
        const Color color = fade(i == n - 1 ? kToastText : kMuted, a);
        for (int k = 0; k < counts[i]; k++) {
            const Line& l = lines[i][k];
            int pen = x + 12 + textRun(c, color, x + 12, y, l.start, l.length, kToastScale);
            if (l.ellipsis) text(c, color, pen + kToastScale, y, "...", kToastScale);
            y += kToastLineH;
        }
    }
    return { x, top, w, h };
}

inline Cache& toastCache()
{
    static Cache instance {};
    return instance;
}

inline SDL_Rect drawToast(SDL_Renderer* renderer, const assist::Toast& toast, Uint32 now, int left, int right, int top)
{
    if (renderer == nullptr) return {};
    Cache& c = toastCache();
    const SDL_Rect box = buildToast(c, toast, now, left, right, top);
    if (c.rectCount) submit(renderer, c);
    return box;
}

// "ZOOM 1.5x" at the top centre, below a toast. Returns the pill, empty once
// it has faded.
inline SDL_Rect buildZoomBadge(Cache& c, const assist::ZoomBadge& badge, int step, Uint32 now, int width, int top)
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    const int alpha = badge.alpha(now);
    if (alpha == 0) return {};
    const char* label = zoomLabel(step);
    const int w = textWidth(label, kScale) + 24;
    const SDL_Rect pill { (width - w) / 2, top, w, 26 };
    roundRect(c, fade(kBackdrop, alpha), pill.x, pill.y, pill.w, pill.h);
    text(c, fade(step > 0 ? kOn : kText, alpha), pill.x + 12, pill.y + 6, label, kScale);
    return pill;
}

inline void drawZoomBadge(SDL_Renderer* renderer, const assist::ZoomBadge& badge, int step, Uint32 now, int width, int top)
{
    static Cache instance {};
    if (renderer == nullptr) return;
    buildZoomBadge(instance, badge, step, now, width, top);
    if (instance.rectCount) submit(renderer, instance);
}

// Low battery: "BAT 14%" at the top right. Returns its left edge.
inline int buildBattery(Cache& c, int percent, int width)
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    char label[16];
    std::snprintf(label, sizeof(label), "BAT %d%%", std::clamp(percent, 0, 100));
    const int textW = textWidth(label, kScale);
    const int w = textW + 32;
    const int x = width - w - 6;
    const int y = 6;
    const Color tone = percent <= 5 ? kPoor : kFair;
    roundRect(c, kBackdrop, x, y, w, 26);
    batteryGlyph(c, tone, x + 8, y + 8, percent);
    text(c, tone, x + 26, y + 6, label, kScale);
    return x;
}

inline int drawBattery(SDL_Renderer* renderer, int percent, int width)
{
    static Cache instance {};
    if (renderer == nullptr) return width;
    const int x = buildBattery(instance, percent, width);
    submit(renderer, instance);
    return x;
}

// Smart interact: an amber chevron under the chosen object's feet and a
// prompt docked at the bottom of the map, "[A] Talk: Seth  [L1] 1/2".
// Fallout's floating text sits above heads (text_object.cc), so neither
// covers it. `object` and `indicators` (the docked status strip, or empty)
// are in output pixels; `floor` is the top of the HUD.
struct TargetLayout {
    SDL_Rect pill {};
    SDL_Rect chevron {}; // empty when it doesn't fit beside the prompt
};

constexpr int kTargetH = 31;
constexpr int kTargetMaxW = 460;
constexpr int kChevronHalf = 9; // ink rim half-width
constexpr int kChevronH = 10; // ink rim height below the tip

// The label as the bitmap font can draw it: "<Verb>: <Name>", the name
// limited to glyphs the font has and ellipsized to `maxWidth`, or just the
// verb when not even one character of the name fits.
inline void targetLabel(char* out, size_t size, const char* verb, const char* name, int maxWidth)
{
    std::snprintf(out, size, "%s", verb);
    if (name == nullptr || textWidth(verb, kScale) > maxWidth) return;
    char clean[64];
    int n = 0;
    for (const char* p = name; *p != '\0' && n < static_cast<int>(sizeof(clean)) - 1; ++p) {
        char ch = *p == '\t' || *p == '\n' ? ' ' : *p;
        if (ch < ' ' || glyphBits(ch) == nullptr) continue;
        if (ch == ' ' && (n == 0 || clean[n - 1] == ' ')) continue;
        clean[n++] = ch;
    }
    while (n > 0 && clean[n - 1] == ' ') n--;
    clean[n] = '\0';
    if (n == 0) return;
    char full[96];
    std::snprintf(full, sizeof(full), "%s: %s", verb, clean);
    if (textWidth(full, kScale) <= maxWidth) {
        std::snprintf(out, size, "%s", full);
        return;
    }
    while (n > 0) {
        n--;
        while (n > 0 && clean[n - 1] == ' ') n--;
        clean[n] = '\0';
        std::snprintf(full, sizeof(full), "%s: %s...", verb, clean);
        if (n > 0 && textWidth(full, kScale) <= maxWidth) {
            std::snprintf(out, size, "%s", full);
            return;
        }
    }
}

// Where the prompt goes: centered just above the HUD; beside the status
// strip when it reaches the middle (one or two statuses), lifted onto the
// shelf above it when it spans the bottom (three or more).
inline SDL_Point targetDock(int w, int h, int width, int floor, SDL_Rect indicators)
{
    const int maxX = std::max(6, width - w - 6);
    const int maxY = std::max(4, floor - h - 4);
    int x = std::clamp((width - w) / 2, 6, maxX);
    int y = maxY;
    if (indicators.w > 0 && indicators.h > 0) {
        const SDL_Rect keepOut { indicators.x - 4, indicators.y - 4, indicators.w + 8, indicators.h + 8 };
        const SDL_Rect centered { x, y, w, h };
        if (SDL_HasIntersection(&centered, &keepOut)) {
            const int rightX = indicators.x + indicators.w + 8;
            const SDL_Rect beside { rightX, y, w, h };
            if (rightX + w <= width - 6 && !SDL_HasIntersection(&beside, &keepOut)) {
                x = rightX;
            } else {
                y = std::max(4, indicators.y - h - 4);
            }
        }
    }
    return { std::clamp(x, 6, maxX), std::clamp(y, 4, maxY) };
}

inline TargetLayout buildTarget(Cache& c, SDL_Rect object, int verb, const char* name, int index, int count, int width, int floor, SDL_Rect indicators = {})
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    TargetLayout layout;
    char extra[16] = "";
    if (count > 1) std::snprintf(extra, sizeof(extra), "%d/%d", index + 1, count);
    const int extraW = count > 1 ? textWidth("L1", kScale) + 12 + 6 + textWidth(extra, kScale) + 10 : 0;
    const int maxW = std::min(width - 12, kTargetMaxW);
    char label[64];
    targetLabel(label, sizeof(label), assist::verbLabel(verb), name, maxW - (6 + 24 + 6 + 10) - extraW);
    const int labelW = textWidth(label, kScale);
    const int w = 6 + 24 + 6 + labelW + extraW + 10;
    const int h = kTargetH;
    const SDL_Point at = targetDock(w, h, width, floor, indicators);
    layout.pill = { at.x, at.y, w, h };

    // Chevron under the feet, pointing up at them, inside the map margins
    // and never touching the prompt or the status strip.
    const int cx = std::clamp(object.x + object.w / 2, 6 + kChevronHalf, std::max(6 + kChevronHalf, width - 7 - kChevronHalf));
    int tip = std::clamp(object.y + object.h + 2, 6, std::max(6, floor - 4 - kChevronH));
    SDL_Rect chevron { cx - kChevronHalf, tip, 2 * kChevronHalf + 1, kChevronH };
    const SDL_Rect keepOut[] = {
        { layout.pill.x - 2, layout.pill.y - 2, layout.pill.w + 4, layout.pill.h + 4 },
        indicators.w > 0 && indicators.h > 0 ? SDL_Rect { indicators.x - 2, indicators.y - 2, indicators.w + 4, indicators.h + 4 } : SDL_Rect {},
    };
    for (int pass = 0; pass < 2; pass++) {
        for (const SDL_Rect& r : keepOut) {
            if (r.w > 0 && SDL_HasIntersection(&chevron, &r)) chevron.y = r.y - kChevronH;
        }
    }
    bool clear = chevron.y >= 6;
    for (const SDL_Rect& r : keepOut) clear = clear && !(r.w > 0 && SDL_HasIntersection(&chevron, &r));
    if (clear) {
        layout.chevron = chevron;
        tip = chevron.y;
        // Rows widen downward from the tip, with a dark 1px rim.
        for (int i = 0; i < 8; i++) {
            const int y = tip + 1 + i;
            fill(c, kInk, cx - i - 2, y - 1, 2 * i + 5, 3);
        }
        for (int i = 0; i < 8; i++) {
            const int y = tip + 1 + i;
            fill(c, kAmber, cx - i, y, 2 * i + 1, 1);
        }
    }

    const int x = layout.pill.x, y = layout.pill.y;
    roundRect(c, kBackdrop, x, y, w, h);
    int pen = x + 6;
    pen += keycap(c, kAmber, kAmberLip, pen, y + 3, "A") + 6;
    pen += text(c, kText, pen, y + 7, label, kScale);
    if (count > 1) {
        pen += 12;
        pen += keycap(c, kCapBasic, kCapBasicLip, pen, y + 3, "L1") + 6;
        text(c, kMuted, pen, y + 7, extra, kScale);
    }
    return layout;
}

inline void drawTarget(SDL_Renderer* renderer, SDL_Rect object, int verb, const char* name, int index, int count, int width, int floor, SDL_Rect indicators)
{
    static Cache instance {};
    if (renderer == nullptr) return;
    buildTarget(instance, object, verb, name, index, count, width, floor, indicators);
    submit(renderer, instance);
}

// Combat, your turn: a compact strip docked like the smart prompt. Where
// only the shorter labels fit beside the status strip, they stay flush.
inline SDL_Rect buildCombatStrip(Cache& c, int width, int floor, SDL_Rect indicators = {})
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    static const Hint full[] = { { "L1", "Target", false }, { "Y", "End turn", false }, { "SEL+Y", "End combat", false } };
    static const Hint brief[] = { { "L1", "Target", false }, { "Y", "End turn", false }, { "SEL+Y", "Exit", false } };
    constexpr int gap = 10;
    constexpr int pad = 7;
    const Hint* list = full;
    int w = hintWidth(list, 3, gap) + 2 * pad;
    SDL_Point at = targetDock(w, kTargetH, width, floor, indicators);
    if (at.y + kTargetH + 4 < floor) {
        const int shorter = hintWidth(brief, 3, gap) + 2 * pad;
        const SDL_Point flush = targetDock(shorter, kTargetH, width, floor, indicators);
        if (flush.y > at.y) {
            list = brief;
            w = shorter;
            at = flush;
        }
    }
    roundRect(c, kBackdrop, at.x, at.y, w, kTargetH);
    hints(c, list, 3, at.x + w / 2, at.y + 3, w - 2 * pad + 1, gap);
    return { at.x, at.y, w, kTargetH };
}

inline SDL_Rect drawCombatStrip(SDL_Renderer* renderer, int width, int floor, SDL_Rect indicators)
{
    static Cache instance {};
    if (renderer == nullptr) return { 0, floor, 0, 0 };
    const SDL_Rect strip = buildCombatStrip(instance, width, floor, indicators);
    submit(renderer, instance);
    return strip;
}

// Combat: big hit chance beside the crosshair, then target name and AP.
// walkAp is what walking up to a melee target costs first, or -1.
inline void buildReadout(Cache& c, SDL_Point cursor, const char* name, int chance, const char* problem, int ap, int walkAp, int width, int floor)
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    char big[16];
    Color tone;
    if (problem != nullptr) {
        std::snprintf(big, sizeof(big), "%s", problem);
        tone = kPoor;
    } else {
        std::snprintf(big, sizeof(big), "%d%%", std::clamp(chance, 0, 999));
        tone = chance >= 70 ? kGood : chance >= 40 ? kFair : kPoor;
    }
    const int bigScale = problem != nullptr ? 2 : 3;
    char detail[64];
    if (walkAp >= 0) std::snprintf(detail, sizeof(detail), "%.24s  AP %d (walk %d)", name != nullptr ? name : "", walkAp + ap, walkAp);
    else if (ap > 0) std::snprintf(detail, sizeof(detail), "%.24s  AP %d", name != nullptr ? name : "", ap);
    else std::snprintf(detail, sizeof(detail), "%.24s", name != nullptr ? name : "");
    const int bigW = textWidth(big, bigScale);
    const int detailW = textWidth(detail, kScale);
    const int w = std::max(bigW, detailW) + 20;
    const int h = 7 * bigScale + 14 + 18 + 4;
    int x = cursor.x + 24;
    if (x + w > width - 4) x = cursor.x - 24 - w;
    int y = cursor.y + 16;
    if (y + h > floor - 4) y = cursor.y - 16 - h;
    x = std::clamp(x, 4, std::max(4, width - w - 4));
    y = std::clamp(y, 4, std::max(4, floor - h - 4));
    roundRect(c, kBackdrop, x, y, w, h);
    fill(c, tone, x, y + 6, 3, h - 12);
    text(c, tone, x + 10, y + 7, big, bigScale);
    text(c, kText, x + 10, y + 7 + 7 * bigScale + 8, detail, kScale);
}

inline void drawReadout(SDL_Renderer* renderer, SDL_Point cursor, const char* name, int chance, const char* problem, int ap, int walkAp, int width, int floor)
{
    static Cache instance {};
    if (renderer == nullptr) return;
    buildReadout(instance, cursor, name, chance, problem, ap, walkAp, width, floor);
    submit(renderer, instance);
}

// Picker: outline the selected entry, hint strip at the top and, for an
// Aimed Shot, the selected part and its chance enlarged at the bottom.
inline void buildPicker(Cache& c, FlipPickerKind kind, bool active, SDL_Rect entry, const char* name, int value, int width, int height)
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    const int left = (width > 640 ? (width - 640) / 2 : 0) + 12;
    const int stripW = 616;
    roundRect(c, kBackdrop, left, 4, stripW, 38);
    static const char kUpDown[] = { kArrowUp, kArrowDown, '\0' };
    static const char kAll[] = { kArrowUp, kArrowDown, kArrowLeft, kArrowRight, '\0' };
    const bool aimed = kind == FlipPickerKind::AimedShot;
    const Hint aimedHints[] = {
        { kAll, "Choose", false },
        { "A", "Shoot", true },
        { "B", "Cancel", false },
    };
    const Hint skillHints[] = {
        { kUpDown, "Choose", false },
        { "A", kind == FlipPickerKind::Skilldex ? "Use skill" : "Pick", true },
        { "B", kind == FlipPickerKind::MainMenu ? "Pointer" : "Cancel", false },
    };
    hints(c, aimed ? aimedHints : skillHints, 3, left + stripW / 2, 11, stripW - 24);
    if (!active) return;
    const int x0 = entry.x - 4, y0 = entry.y - 3, x1 = entry.x + entry.w + 4, y1 = entry.y + entry.h + 3;
    fill(c, kInk, x0 - 1, y0 - 1, x1 - x0 + 2, 5);
    fill(c, kInk, x0 - 1, y1 - 4, x1 - x0 + 2, 5);
    fill(c, kInk, x0 - 1, y0 - 1, 5, y1 - y0 + 2);
    fill(c, kInk, x1 - 4, y0 - 1, 5, y1 - y0 + 2);
    fill(c, kAmber, x0, y0, x1 - x0, 3);
    fill(c, kAmber, x0, y1 - 3, x1 - x0, 3);
    fill(c, kAmber, x0, y0, 3, y1 - y0);
    fill(c, kAmber, x1 - 3, y0, 3, y1 - y0);
    if (aimed && name != nullptr && name[0] != '\0') {
        char part[32];
        assist::displayName(part, sizeof(part), name);
        char big[48];
        if (value >= 0) std::snprintf(big, sizeof(big), "%.24s  %d%%", part, value);
        else std::snprintf(big, sizeof(big), "%.24s", part);
        const int w = textWidth(big, 3) + 28;
        const int x = (width - w) / 2;
        const int y = height - 40;
        roundRect(c, kBackdrop, x, y, w, 36);
        const Color tone = value >= 70 ? kGood : value >= 40 || value < 0 ? kFair : kPoor;
        text(c, tone, x + 14, y + 8, big, 3);
    }
}

inline void drawPicker(SDL_Renderer* renderer, FlipPickerKind kind, bool active, SDL_Rect entry, const char* name, int value, int width, int height)
{
    static Cache instance {};
    if (renderer == nullptr) return;
    buildPicker(instance, kind, active, entry, name, value, width, height);
    submit(renderer, instance);
}

// Item names come from game data (including single-byte localized text).
// Substitute unsupported characters and ellipsize before touching the cache.
inline void fitted(Cache& c, Color color, int x, int y, const char* label, int width)
{
    char line[96];
    std::snprintf(line, sizeof(line), "%s", label);
    for (char* p = line; *p; ++p) {
        if (!glyphBits(*p)) *p = '?';
    }
    if (width < textWidth("...", kScale)) return;
    int n = static_cast<int>(std::strlen(line));
    if (textWidth(line, kScale) > width) {
        const int dots = textWidth("...", kScale) + kScale;
        int used = textWidth(line, kScale);
        while (n && used + dots > width) used -= advance(line[--n], kScale);
        const int pen = textRun(c, color, x, y, line, n, kScale);
        text(c, color, x + pen + kScale, y, "...", kScale);
    } else {
        text(c, color, x, y, line, kScale);
    }
}

constexpr char kVertical[] = { kArrowUp, kArrowDown, 0 };
constexpr char kHorizontal[] = { kArrowLeft, kArrowRight, 0 };

// A titled list on dark glass with its hints: item actions, quick panels.
constexpr int kCardRow = 29;

inline int cardWidth(const Hint (&choices)[3], int width)
{
    return std::min(width - 12, std::max(336, hintWidth(choices, 3) + 28));
}

inline int cardHeight(int count)
{
    return 76 + count * kCardRow;
}

inline void card(Cache& c, const FlipPicker& picker, bool active, int slot, const Hint (&choices)[3], const SDL_Rect& box, const assist::Battery& battery = {})
{
    const int x = box.x, y = box.y, w = box.w, h = box.h;
    roundRect(c, kBackdrop, x, y, w, h);
    int right = x + w - 14;
    if (const int used = charge(c, right, y + 9, battery)) right -= used + 16;
    const int note = textWidth(picker.note, kScale);
    fitted(c, kAmber, x + 14, y + 9, picker.title[0] ? picker.title : "Actions", right - note - x - 14);
    if (note) text(c, kText, right - note, y + 9, picker.note, kScale);
    fill(c, kRule, x + 10, y + 30, w - 20, 1);
    for (int i = 0; i < std::clamp(picker.count, 0, kFlipPickerCapacity); i++) {
        const int top = y + 34 + i * kCardRow;
        const bool selected = active && i == slot;
        if (selected) roundRect(c, kAmber, x + 7, top, w - 14, kCardRow - 2);
        const Color ink = selected ? kInk : kText;
        const int detail = textWidth(picker.detail[i], kScale);
        fitted(c, ink, x + 16, top + 5, picker.name[i], w - 32 - detail);
        if (detail) text(c, ink, x + w - 16 - detail, top + 5, picker.detail[i], kScale);
    }
    if (hintWidth(choices, 3) <= w - 12) hints(c, choices, 3, x + w / 2, y + h - 33, w - 12);
}

inline void buildItemActionsPopup(Cache& c, const FlipPicker& picker, bool active, int slot, int width, int height)
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    static const Hint choices[] = {
        { kVertical, "Choose", false }, { "A", "OK", true }, { "B", "Cancel", false },
    };
    const int count = std::clamp(picker.count, 0, kFlipPickerCapacity);
    const int w = cardWidth(choices, width);
    const int h = cardHeight(count);
    if (!count || w < 80 || height < h + 12) return;
    const SDL_Rect& at = picker.window;
    int x = at.x + at.w + 8;
    if (x + w > width - 6) x = at.x - w - 8;
    x = std::clamp(x, 6, width - w - 6);
    const int y = std::clamp(at.y + at.h / 2 - h / 2, 6, height - h - 6);
    card(c, picker, active, slot, choices, { x, y, w, h });
}

// Quick panels: centered above the HUD, lifted over the status strip when it
// reaches that far. The battery's charge is at the top right. Returns the card,
// empty when it doesn't fit.
inline SDL_Rect buildPanels(Cache& c, const FlipPicker& picker, bool active, int slot, int width, int floor, SDL_Rect indicators = {}, const assist::Battery& battery = {})
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    // Healing leaves the list open, so there B closes it.
    const bool heal = slot >= assist::kPanelCount;
    const Hint choices[] = {
        { kVertical, "Choose", false }, { "A", heal ? "Use" : "Open", true }, { "B", heal ? "Close" : "Cancel", false },
    };
    constexpr int gap = 10;
    const int w = cardWidth(choices, width);
    const int h = cardHeight(std::clamp(picker.count, 0, kFlipPickerCapacity));
    if (picker.count <= 0 || w < 80) return {};
    SDL_Rect box { (width - w) / 2, floor - h - gap, w, h };
    const SDL_Rect around { indicators.x - gap, indicators.y - gap, indicators.w + 2 * gap, indicators.h + 2 * gap };
    if (indicators.w > 0 && indicators.h > 0 && SDL_HasIntersection(&box, &around)) box.y = indicators.y - h - gap;
    if (box.y < 6) return {};
    card(c, picker, active, slot, choices, box, battery);
    return box;
}

inline void drawPanels(SDL_Renderer* renderer, const FlipPicker& picker, bool active, int slot, int width, int floor, SDL_Rect indicators, const assist::Battery& battery)
{
    static Cache c {};
    if (!renderer) return;
    buildPanels(c, picker, active, slot, width, floor, indicators, battery);
    if (c.rectCount) submit(renderer, c);
}

inline void drawItemActionsPopup(SDL_Renderer* renderer, const FlipPicker& picker, bool active, int slot, int width, int height)
{
    static Cache c {};
    if (!renderer) return;
    buildItemActionsPopup(c, picker, active, slot, width, height);
    if (c.rectCount) submit(renderer, c);
}

inline void outline(Cache& c, SDL_Rect r, Color color, int thickness, int width, int height)
{
    // Clip individual strokes, not the focus rectangle: no phantom edge
    // along the side of the screen when magnified.
    auto stroke = [&](int x, int y, int w, int h) {
        int left = std::max(0, x), top = std::max(0, y);
        int right = std::min(width, x + w), bottom = std::min(height, y + h);
        if (left < right && top < bottom) fill(c, color, left, top, right - left, bottom - top);
    };
    stroke(r.x, r.y, r.w, thickness);
    stroke(r.x, r.y + r.h - thickness, r.w, thickness);
    stroke(r.x, r.y, thickness, r.h);
    stroke(r.x + r.w - thickness, r.y, thickness, r.h);
}

// Two short rows leave 2x labels readable even with all seven bindings.
// Divide excess width between long labels, not the keycaps.
inline void navHints(Cache& c, const Hint* list, int count, int left, int y, int width)
{
    if (!count) return;
    int available = width;
    int widths[8];
    int used = 0;
    for (int i = 0; i < count; i++) {
        available -= keycapWidth(list[i].cap) + 16;
        widths[i] = textWidth(list[i].label, kScale);
        used += widths[i];
    }
    int limit = width;
    if (used > available) {
        std::sort(widths, widths + count);
        for (int i = 0; i < count; i++) {
            limit = available / (count - i);
            if (widths[i] >= limit) break;
            available -= widths[i];
        }
        used = width;
    } else {
        used += width - available;
    }
    int x = left + (width - used) / 2 + 6;
    for (int i = 0; i < count; i++) {
        const Hint& hint = list[i];
        int w = keycapWidth(hint.cap);
        roundRect(c, hint.confirm ? kOn : kCapBasic, x, y, w, 21);
        const int baseline = y + 3;
        text(c, kInk, x + (w - textWidth(hint.cap, kScale)) / 2, baseline, hint.cap, kScale);
        x += w + 5;
        fitted(c, kText, x, baseline, hint.label, limit);
        x += std::min(limit, textWidth(hint.label, kScale)) + 11;
    }
}

inline bool navOneRow(const Hint* list, int count, int stripWidth)
{
    int used = 0;
    for (int i = 0; i < count; i++) {
        used += keycapWidth(list[i].cap) + textWidth(list[i].label, kScale) + 16;
    }
    return used <= stripWidth - 24;
}

inline void buildNav(Cache& c, const FlipNavState& state, int width, int height, int rightLimit)
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    if (!state.active) return;
    const bool pip = state.kind == FlipNavKind::PipBoy;
    const bool focus = state.focusRect.w > 0 && state.focusRect.h > 0;
    const SDL_Rect& r = focus ? state.focusRect : state.paneRect;
    if (r.w > 0 && r.h > 0) {
        if (!pip) outline(c, r, kInk, 4, width, height);
        outline(c, r, focus ? kAmber : fade(kAmber, 175), pip ? 2 : focus ? 3 : 2, width, height);
    }

    Hint list[8];
    int count = 0;
    auto add = [&](const char* key, const char* label, bool confirm = false) {
        if (*label) list[count++] = { key, label, confirm };
    };
    add("A", state.aLabel, true);
    add("X", state.xLabel);
    add("Y", state.yLabel);
    add("L1", state.l1Label);
    add("B", state.bLabel);
    add(kHorizontal, state.lrLabel);
    if (state.showTabs) add("L1/R1", "Tab");
    if (state.showPages) add("L2/R2", "Page");

    if (pip) {
        // Only one full-height row fits above the CRT. Keep any additional
        // hints below it, right-aligned and clear of the native footer.
        const int left = (width - 640) / 2 + 250;
        const int right = left + 384;
        const int w = std::min(right, rightLimit) - left;
        if (w < 250) return;
        const bool compact = count <= 3 && w < 300; // make room for the battery badge
        const int gap = compact ? 4 : 10;
        const int available = w - (compact ? 4 : 12);
        const int split = hintWidth(list, count, gap) <= available ? count : (count + 1) / 2;
        roundRect(c, kBackdrop, left, 4, w, 36);
        hints(c, list, split, left + w / 2, 9, available, gap);
        if (split < count) {
            const int bottomWidth = hintWidth(list + split, count - split, gap) + 24;
            constexpr int y = assist::kPipBottomBezel;
            constexpr int h = 32;
            roundRect(c, kBackdrop, right - bottomWidth, y, bottomWidth, h);
            hints(c, list + split, count - split, right - bottomWidth / 2,
                y + (h - kCapH - kCapLip) / 2, bottomWidth, gap);
        }
        return;
    }

    // The pack windows end at 377. In barter the reply starts at 225
    // and the trade panes are below it. Flip edges for a zoomed slot.
    bool top = state.kind == FlipNavKind::Barter;
    auto stripWidth = [&]() { return top ? std::min(width - 12, rightLimit - 6) : width - 12; };
    constexpr int shortStrip = 70, tallStrip = 94;
    const int preferredH = navOneRow(list, count, stripWidth()) ? shortStrip : tallStrip;
    if (focus && (top ? r.y < preferredH + 6 : r.y + r.h > height - preferredH - 4)) top = !top;
    const int w = stripWidth();
    const bool single = navOneRow(list, count, w);
    const int h = single ? shortStrip : tallStrip;
    const int y = top ? 6 : height - h - 4;
    const int right = w + 6;
    if (w < 320) return;
    roundRect(c, kBackdrop, 6, y, w, h);
    const Color tone = state.warnTone ? kPoor : kAmber;
    fill(c, tone, 6, y + 5, 3, h - 10);
    const int detail = std::min(w * 2 / 3, textWidth(state.subText, kScale));
    fitted(c, tone, 18, y + 4, state.title, w - 32 - detail);
    fitted(c, state.warnTone ? tone : kText, right - 12 - detail, y + 4, state.subText, detail);
    fitted(c, kText, 18, y + 24, state.itemText, w - 24);

    const int split = single ? count : (count + 1) / 2;
    navHints(c, list, split, 12, y + 45, w - 12);
    navHints(c, list + split, count - split, 12, y + 69, w - 12);
}

// World map: the selected place and its row in the town list, with a strip
// inside the map's frame. The date and the car next to it stay in view.
inline SDL_Rect buildWorldMap(Cache& c, const FlipNavState& state, int width, int height)
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    if (!state.active || width < 640 || height < 480) return {};
    const SDL_Rect& place = state.focusRect;
    if (place.w > 0 && place.h > 0) {
        outline(c, place, kInk, 4, width, height);
        outline(c, place, kAmber, 3, width, height);
    }
    if (state.paneRect.w > 0 && state.paneRect.h > 0) outline(c, state.paneRect, kAmber, 2, width, height);

    constexpr int w = 432, h = 56;
    const int left = (width - 640) / 2 + 31, top = (height - 480) / 2 + 30;
    SDL_Rect box { left, top + 428 - h, w, h };
    if (SDL_HasIntersection(&box, &place)) box.y = top;
    roundRect(c, kBackdrop, box.x, box.y, w, h);
    const Color tone = state.warnTone ? kPoor : kAmber;
    fill(c, tone, box.x, box.y + 5, 3, h - 10);
    const int detail = std::min(w / 2, textWidth(state.subText, kScale));
    fitted(c, tone, box.x + 14, box.y + 7, state.title, w - 36 - detail);
    fitted(c, state.warnTone ? tone : kText, box.x + w - 12 - detail, box.y + 7, state.subText, detail);

    Hint list[4];
    int count = 0;
    if (state.showTabs) list[count++] = { kVertical, "Town", false };
    if (state.aLabel[0]) list[count++] = { "A", state.aLabel, true };
    if (state.yLabel[0]) list[count++] = { "Y", state.yLabel, false };
    if (state.bLabel[0]) list[count++] = { "B", state.bLabel, false };
    navHints(c, list, count, box.x + 6, box.y + 29, w - 12);
    return box;
}

inline void drawWorldMap(SDL_Renderer* renderer, const FlipNavState& state, int width, int height)
{
    static Cache c {};
    if (!renderer) return;
    buildWorldMap(c, state, width, height);
    if (c.rectCount) submit(renderer, c);
}

inline void drawNav(SDL_Renderer* renderer, const FlipNavState& state, int width, int height, int rightLimit)
{
    static Cache c {};
    if (!renderer) return;
    buildNav(c, state, width, height, rightLimit);
    if (c.rectCount) submit(renderer, c);
}

inline void buildKeyStrip(Cache& c, FlipKeyKind kind, int width, int height)
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    Hint list[6];
    int n = 0;
    switch (kind) {
    case FlipKeyKind::None:
        return;
    case FlipKeyKind::ConfirmYesNo:
        list[n++] = { "A", "Yes", true };
        list[n++] = { "B", "No", false };
        break;
    case FlipKeyKind::ConfirmOk:
        list[n++] = { "A", "OK", true };
        break;
    case FlipKeyKind::Automap:
        list[n++] = { "A", "Detail", true };
        list[n++] = { "Y", "Scanner", false };
        list[n++] = { "B", "Close", false };
        break;
    case FlipKeyKind::RestInterrupt:
        return; // Keep the Pip-Boy unobstructed while the clock advances.
    case FlipKeyKind::CharacterPicker:
        return; // Its hints sit on the buttons, see buildCharacterPicker.
    case FlipKeyKind::CharacterSheet:
    case FlipKeyKind::CharacterCreation:
        list[n++] = { kVertical, "Select", false };
        list[n++] = { kHorizontal, "Adjust", false };
        list[n++] = { "L1", "Section", false };
        if (kind == FlipKeyKind::CharacterCreation) list[n++] = { "X", "Name", false };
        list[n++] = { "Y", "Done", true };
        list[n++] = { "B", "Cancel", false };
        break;
    case FlipKeyKind::PerkDialog:
        list[n++] = { kVertical, "Choose", false };
        list[n++] = { "A", "Pick", true };
        list[n++] = { "B", "Cancel", false };
        break;
    case FlipKeyKind::SaveLoad:
        list[n++] = { kVertical, "Slot", false };
        list[n++] = { kHorizontal, "Page", false };
        list[n++] = { "A", "OK", true };
        list[n++] = { "B", "Cancel", false };
        break;
    case FlipKeyKind::DialogReview:
        list[n++] = { kVertical, "Scroll", false };
        list[n++] = { "B", "Back", false };
        break;
    }
    const int gap = n > 5 ? 9 : kHintGap;
    int w = std::min(width - 12, hintWidth(list, n, gap) + 24);
    roundRect(c, kBackdrop, (width - w) / 2, height - 42, w, 38);
    hints(c, list, n, width / 2, height - 35, w - 12, gap);
}

inline void drawKeyStrip(SDL_Renderer* renderer, FlipKeyKind kind, int width, int height)
{
    static Cache c {};
    if (!renderer) return;
    buildKeyStrip(c, kind, width, height);
    if (c.rectCount) submit(renderer, c);
}

// The character picker already names its buttons, so each one just gets the
// keycap that presses it, in its place. `button` is in output pixels, indexed
// by FlipCharacterButton. Caps that a zoomed picture pushes off are left out.
inline void buildCharacterPicker(Cache& c, const SDL_Rect (&button)[kCharacterButtons], int width, int height)
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    static const char* const caps[] = { "A", "X", "Y", "B", kHorizontal };
    static_assert(std::size(caps) == kCharacterButtons);
    for (int i = 0; i < kCharacterButtons; i++) {
        const int w = keycapWidth(caps[i]);
        const int x = button[i].x + (button[i].w - w) / 2;
        const int y = button[i].y + (button[i].h - kCapH - kCapLip) / 2;
        if (x < 0 || y < 0 || x + w > width || y + kCapH + kCapLip > height) continue;
        const bool take = i == kCharacterTake;
        keycap(c, take ? kOn : kCapBasic, take ? kTealLip : kCapBasicLip, x, y, caps[i]);
    }
}

inline void drawCharacterPicker(SDL_Renderer* renderer, const SDL_Rect (&button)[kCharacterButtons], int width, int height)
{
    static Cache c {};
    if (!renderer) return;
    buildCharacterPicker(c, button, width, height);
    if (c.rectCount) submit(renderer, c);
}

// The on-screen keyboard. The enlarged text box above it is the game's own
// picture (flipKeyboardView), so nothing is drawn there.
inline void buildKeyboard(Cache& c, const keyboard::Keyboard& board, int width, int height)
{
    using namespace keyboard;
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    constexpr int pitchX = 60, pitchY = 50, keyW = 54, keyH = 44;
    constexpr int labelScale = 3, labelH = 7 * labelScale;
    const int left = (width - kColumns * pitchX) / 2 + (pitchX - keyW) / 2;

    fill(c, kBackdrop, 0, kBoardTop - 4, width, height - kBoardTop + 4);

    // Every key first and then every letter: one color change instead of forty.
    for (int row = 0; row < kRows; ++row) {
        for (int column = 0; column < kColumns; ++column) {
            if (!board.letterAt(row, column)) continue;
            if (row == board.row && column == board.column) continue;
            roundRect(c, kOff, left + column * pitchX, kBoardTop + row * pitchY, keyW, keyH);
        }
    }
    roundRect(c, kAmber, left + board.column * pitchX, kBoardTop + board.row * pitchY, keyW, keyH);
    for (int row = 0; row < kRows; ++row) {
        for (int column = 0; column < kColumns; ++column) {
            const char label[] = { board.letterAt(row, column), '\0' };
            if (!label[0]) continue;
            const bool selected = row == board.row && column == board.column;
            const int x = left + column * pitchX + (keyW - textWidth(label, labelScale)) / 2;
            const int y = kBoardTop + row * pitchY + (keyH - labelH) / 2;
            text(c, selected ? kInk : kText, x, y, label, labelScale);
        }
    }

    const bool asking = board.field == Field::Question;
    Hint typing[4];
    int n = 0;
    typing[n++] = { "A", "Type", false };
    typing[n++] = { "B", "Delete", false };
    if (board.allows(' ')) typing[n++] = { "X", "Space", false };
    if (!asking) typing[n++] = { "L1", "Shift", false };
    const Hint finish[] = {
        { "Y", asking ? "Ask" : "Done", true },
        { "START", asking ? "Close" : "Cancel", false },
    };
    const int hintTop = kBoardTop + kRows * pitchY + 6;
    hints(c, typing, n, width / 2, hintTop, width - 24);
    hints(c, finish, 2, width / 2, hintTop + 34, width - 24);
}

inline void drawKeyboard(SDL_Renderer* renderer, const keyboard::Keyboard& board, int width, int height)
{
    static Cache c {};
    if (!renderer) return;
    buildKeyboard(c, board, width, height);
    submit(renderer, c);
}

// One-line hint strips for the quantity picker and the loot screen.
enum class Strip { Counter, Loot, LootPointer }; // LootPointer: B is a right-click

inline void buildStrip(Cache& c, Strip kind, int width, int height)
{
    c.rectCount = c.batchCount = c.overflow = c.missing = 0;
    static const char kUpDown[] = { kArrowUp, kArrowDown, '\0' };
    static const char kSides[] = { kArrowLeft, kArrowRight, '\0' };
    if (kind == Strip::Counter) {
        const int left = (width > 640 ? (width - 640) / 2 : 0) + 12;
        const int stripW = 616;
        const int top = height - 38 - 4;
        roundRect(c, kBackdrop, left, top, stripW, 38);
        static const Hint counter[] = {
            { kUpDown, "+/-1 (hold: 10)", false },
            { kSides, "+/-10", false },
            { "A", "OK", true },
            { "B", "Cancel", false },
        };
        hints(c, counter, 4, left + stripW / 2, top + 7, stripW - 24);
    } else {
        static const Hint loot[] = { { "Y", "Take all", true }, { "B", "Close", false } };
        const int count = kind == Strip::Loot ? 2 : 1;
        const int w = hintWidth(loot, count) + 24;
        const int x = width - w - 6;
        const int top = height - 38 - 4;
        roundRect(c, kBackdrop, x, top, w, 38);
        hints(c, loot, count, x + w / 2, top + 7, w - 12);
    }
}

inline void drawStrip(SDL_Renderer* renderer, Strip kind, int width, int height)
{
    static Cache caches[3] {};
    if (renderer == nullptr) return;
    Cache& c = caches[static_cast<int>(kind)];
    if (!c.valid || c.width != width || c.height != height) {
        buildStrip(c, kind, width, height);
        c.valid = true;
        c.width = width;
        c.height = height;
    }
    submit(renderer, c);
}

} // namespace flip_hud
} // namespace fallout
