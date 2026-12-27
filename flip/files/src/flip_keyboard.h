#pragma once

// The on-screen keyboard: which key is selected and what a button press types.
// The pad and the overlay (flip_hud.h) share the same selection.
//
// D-pad selects, A types, B deletes, X is a space, L1 flips the case of the
// next letter, Y finishes and Start cancels.

#include "flip_assist.h"
#include "flip_controls.h"

#include <SDL.h>

namespace fallout::keyboard {

enum class Field {
    Name, // the engine's text boxes: characters and saves
    FileName, // the same for exported characters
    Question, // Fallout 1's "Tell me about", a mod script reading key presses
};

constexpr int kRows = 4;
constexpr int kColumns = 10;
constexpr char kLetters[kRows][kColumns + 1] = {
    "1234567890",
    "qwertyuiop",
    "asdfghjkl'",
    "zxcvbnm,.-",
};

enum class Action { None, Type, Delete, Done, Cancel };

struct Event {
    Action action = Action::None;
    char letter = 0; // for Type
};

struct Keyboard {
    Field field = Field::Name;
    int row = 2; // G, the middle of the board
    int column = 4;
    bool wordStart = false; // names start each word with a capital
    bool shift = false; // L1: the other case for one letter
    bool fresh = true;
    thumb::Keys blocked = 0; // held since before it opened
    assist::Repeater moving;
    assist::Repeater deleting;

    bool capitals() const
    {
        if (field == Field::Question) return false; // the script ignores case
        return (field == Field::Name && wordStart) != shift;
    }

    // Keys the game wouldn't accept there. The question script doesn't know the
    // apostrophe.
    bool allows(char letter) const
    {
        switch (field) {
        case Field::FileName: return letter != ' ' && letter != ',' && letter != '.';
        case Field::Question: return letter != '\'';
        default: return true;
        }
    }

    // 0 for a key left out of this field's board.
    char letterAt(int r, int c) const
    {
        const char letter = kLetters[r][c];
        if (!allows(letter)) return 0;
        return capitals() && letter >= 'a' && letter <= 'z' ? letter - 'a' + 'A' : letter;
    }

    void move(int dx, int dy)
    {
        do {
            column = (column + dx + kColumns) % kColumns;
            row = (row + dy + kRows) % kRows;
        } while (!letterAt(row, column));
    }

    // `pressed` holds this poll's new presses.
    Event update(const thumb::Input& now, thumb::Keys pressed)
    {
        using namespace thumb;
        if (fresh) {
            fresh = false;
            blocked = now.keys;
            moving = deleting = {};
        }
        blocked &= now.keys;
        pressed &= ~blocked;
        const Keys held = now.keys & ~blocked;

        // Rolling over a diagonal mustn't add a step.
        const Keys dirs = held & directions;
        const bool straight = dirs == Up || dirs == Down || dirs == Left || dirs == Right;
        if (moving.fire(straight ? dirs : 0, now.time)) {
            const SDL_Point step = DpadMotion::vector(dirs);
            move(step.x, step.y);
        }
        const bool erase = deleting.fire(held & B, now.time);

        if (pressed & Start) return { Action::Cancel };
        if (pressed & Y) return { Action::Done };
        if (erase) return { Action::Delete };
        if ((pressed & L1) && field != Field::Question) shift = !shift;
        const char letter = (pressed & A) ? letterAt(row, column) : (pressed & X) && allows(' ') ? ' ' : 0;
        if (!letter) return {};
        shift = false;
        return { Action::Type, letter };
    }
};

// The physical key for a letter of the question, as the script expects it.
constexpr SDL_Scancode scancode(char letter)
{
    if (letter >= 'a' && letter <= 'z') return static_cast<SDL_Scancode>(SDL_SCANCODE_A + letter - 'a');
    if (letter >= '1' && letter <= '9') return static_cast<SDL_Scancode>(SDL_SCANCODE_1 + letter - '1');
    switch (letter) {
    case '0': return SDL_SCANCODE_0;
    case ' ': return SDL_SCANCODE_SPACE;
    case ',': return SDL_SCANCODE_COMMA;
    case '.': return SDL_SCANCODE_PERIOD;
    case '-': return SDL_SCANCODE_MINUS;
    default: return SDL_SCANCODE_UNKNOWN;
    }
}

// The screen: enlarged game text at the top, the board and its hints below.
constexpr int kBoardTop = 194;
constexpr SDL_Rect kTextArea { 8, 4, 624, kBoardTop - 12 };

// The largest `text` can get within `area`, centred. More than 2x only blurs.
inline SDL_Rect enlarged(const SDL_Rect& text, const SDL_Rect& area)
{
    if (text.w <= 0 || text.h <= 0) return {};
    const float scale = std::min({ 2.0f, float(area.w) / text.w, float(area.h) / text.h });
    const int w = static_cast<int>(text.w * scale), h = static_cast<int>(text.h * scale);
    return { area.x + (area.w - w) / 2, area.y + (area.h - h) / 2, w, h };
}

} // namespace fallout::keyboard
