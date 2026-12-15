#pragma once

#include <SDL3/SDL.h>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

class UiTextRenderer;

// All coordinates are in the caller's current logical drawing space.
// The host filters by visibility, space and access before projecting a frame.
namespace ui_raid_search {
enum class Action { Search, Unlock, Pick };
// Only for unlocked search rows. A locked row already carries its exact
// action (Unlock or Pick) and must never expose a contents hint.
enum class SearchState { Unsearched, Incomplete, Remaining, Empty };
struct Choice {
    std::uint64_t target{};
    Action action{};
    bool operator==(const Choice&) const = default;
};
struct Row {
    Choice choice;
    SDL_FRect bounds;             // visible object, not the interaction radius
    std::string_view name;        // localized, borrowed for this frame
    bool searched{};
    bool missingTool{};           // key for Unlock, tool for Pick
    std::optional<SearchState> state{}; // absent on legacy rows without a projection
    bool emptiedByTransfer{}; // Confirmed withdrawal of the last item, reset by a deposit.
};

enum class Phase { Idle, Holding, Failed };
struct Feedback {
    Phase phase{};
    float fraction{};            // actual access progress, never item progress
    float seconds{};             // age of the hold or failure
    bool reducedMotion{};
};

// Reconcile each frame against the current ordered rows. Empty input clears
// focus. Positive steps advance. Dispatch must revalidate the returned intent.
[[nodiscard]] std::optional<Choice> select(std::span<const Row> rows,
    std::optional<Choice> current = {}, int steps = 0);

struct Menu {
    SDL_FRect bounds{};
    int first{}, count{};
    float keyWidth{}, actionWidth{};
    bool showNames{};
    float noteWidth{};
    bool compact{};
};
[[nodiscard]] Menu layout(UiTextRenderer& text, std::span<const Row> rows,
    Choice selected, SDL_FRect viewport, SDL_FRect avatar = {});

void drawWorld(SDL_Renderer* renderer, UiTextRenderer& text, std::span<const Row> rows,
    Choice selected, SDL_FRect viewport, SDL_FRect avatar = {}, Feedback feedback = {});

// Draw once per visible physical target, not once per action. Anchor is the
// center of the mark on the walkable side of the threshold or container.
void drawGroundMark(SDL_Renderer* renderer, SDL_FPoint anchor);

// The caller skips normal art, quantity, caption, detail and hit actions for
// unidentified items. Bounds describe the whole item even at a page boundary.
void drawUnknown(SDL_Renderer* renderer, SDL_FRect bounds, SDL_FRect clip,
                 bool active, float elapsedSeconds, bool reducedMotion);

namespace detail {
void drawCorners(SDL_Renderer* renderer, SDL_FRect bounds, bool failed);
void drawLock(SDL_Renderer* renderer, SDL_FPoint center, Action action, Feedback feedback);
}
} // namespace ui_raid_search
