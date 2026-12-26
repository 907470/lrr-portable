// SPDX-License-Identifier: LGPL-3.0-or-later
/* The launcher: see launcher.h. Drawn with SDL's own debug font so it needs no
 * game file. */
#include "launcher.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

struct Button {
    SDL_FRect rect;
    std::string label;
    std::string mod; /* "" is the original game */
    bool last;
};

void Text(SDL_Renderer* r, float x, float y, float scale, const char* text)
{
    SDL_SetRenderScale(r, scale, scale);
    SDL_RenderDebugText(r, x / scale, y / scale, text);
    SDL_SetRenderScale(r, 1.0f, 1.0f);
}

float TextWidth(float scale, const std::string& s)
{
    return (float)s.size() * (float)SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE * scale;
}

void Centered(SDL_Renderer* r, const SDL_FRect& box, float scale, const std::string& s)
{
    const float h = (float)SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE * scale;
    Text(r, box.x + (box.w - TextWidth(scale, s)) / 2, box.y + (box.h - h) / 2, scale, s.c_str());
}

/* The buttons, in a column that fits any screen: the screen's height sets how
 * many fit before they shrink. */
std::vector<Button> Layout(float w, float h, const std::vector<std::string>& mods, const std::string& last)
{
    std::vector<Button> buttons;
    const size_t count = mods.size() + 1;
    const float top = h * 0.30f;
    const float room = h - top - h * 0.06f;
    const float gap = h * 0.025f;
    float bh = std::min(h * 0.16f, (room - gap * (float)(count - 1)) / (float)count);
    const float bw = std::min(w * 0.7f, bh * 7.0f);
    for (size_t i = 0; i < count; i++) {
        Button b;
        b.rect = SDL_FRect{ (w - bw) / 2, top + (float)i * (bh + gap), bw, bh };
        b.mod = i == 0 ? "" : mods[i - 1];
        b.label = i == 0 ? "Original game" : mods[i - 1];
        b.last = b.mod == last;
        buttons.push_back(b);
    }
    return buttons;
}

int Hit(const std::vector<Button>& buttons, float x, float y)
{
    for (size_t i = 0; i < buttons.size(); i++) {
        const SDL_FRect& r = buttons[i].rect;
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return (int)i;
    }
    return -1;
}

} // namespace

bool IOS_RunLauncher(const std::vector<std::string>& mods, const std::string& last, std::string* chosen)
{
    /* Closing this window is not quitting: the game opens its own next. */
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");

    SDL_Window* window = NULL;
    SDL_Renderer* renderer = NULL;
    if (!SDL_CreateWindowAndRenderer("LRR Portable", 0, 0, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY,
                                     &window, &renderer)) {
        /* No launcher is better than no game: start the original. */
        SDL_Log("Launcher: could not open a window (%s); starting the original game", SDL_GetError());
        chosen->clear();
        return true;
    }
    SDL_Log("Launcher: %d mod(s) found", (int)mods.size());

    bool result = false;
    int pressed = -1;
    bool done = false;
    while (!done) {
        int pw = 0, ph = 0;
        SDL_GetCurrentRenderOutputSize(renderer, &pw, &ph);
        const float w = (float)pw, h = (float)ph;
        const std::vector<Button> buttons = Layout(w, h, mods, last);

        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, 100)) {
            do {
                if (e.type == SDL_EVENT_QUIT) {
                    done = true;
                } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
                    float rx = 0, ry = 0;
                    SDL_RenderCoordinatesFromWindow(renderer, e.button.x, e.button.y, &rx, &ry);
                    const int hit = Hit(buttons, rx, ry);
                    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                        pressed = hit;
                    } else {
                        if (hit >= 0 && hit == pressed) {
                            *chosen = buttons[(size_t)hit].mod;
                            result = true;
                            done = true;
                        }
                        pressed = -1;
                    }
                }
            } while (!done && SDL_PollEvent(&e));
        }

        SDL_SetRenderDrawColor(renderer, 18, 14, 10, 255);
        SDL_RenderClear(renderer);
        /* Sizes follow the screen: 1 is right for a 1179-pixel-high one. */
        const float unit = std::max(0.5f, std::min(h / 1179.0f, w / 2556.0f));
        SDL_SetRenderDrawColor(renderer, 255, 170, 40, 255);
        Centered(renderer, SDL_FRect{ 0, h * 0.08f, w, h * 0.10f }, std::max(1.0f, std::floor(8.0f * unit)), "LEGO ROCK RAIDERS");
        SDL_SetRenderDrawColor(renderer, 190, 190, 180, 255);
        Centered(renderer, SDL_FRect{ 0, h * 0.19f, w, h * 0.06f }, std::max(1.0f, std::floor(4.0f * unit)), "Choose a version");
        for (size_t i = 0; i < buttons.size(); i++) {
            const Button& b = buttons[i];
            const bool down = (int)i == pressed;
            SDL_SetRenderDrawColor(renderer, down ? 120 : 52, down ? 78 : 40, down ? 20 : 26, 255);
            SDL_RenderFillRect(renderer, &b.rect);
            SDL_SetRenderDrawColor(renderer, b.last ? 255 : 150, b.last ? 170 : 110, b.last ? 40 : 50, 255);
            SDL_RenderRect(renderer, &b.rect);
            SDL_FRect inner{ b.rect.x + 3, b.rect.y + 3, b.rect.w - 6, b.rect.h - 6 };
            if (b.last) SDL_RenderRect(renderer, &inner);
            SDL_SetRenderDrawColor(renderer, 235, 225, 205, 255);
            float scale = std::max(1.0f, std::floor(6.0f * unit));
            while (scale > 1.0f && TextWidth(scale, b.label) > b.rect.w - 20) scale -= 1.0f;
            Centered(renderer, b.rect, scale, b.label);
        }
        SDL_RenderPresent(renderer);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    /* A quit queued by the window going away is not the player's. */
    SDL_FlushEvents(SDL_EVENT_QUIT, SDL_EVENT_QUIT);
    return result;
}
