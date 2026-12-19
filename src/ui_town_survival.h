#pragma once

#include "ui_localization.h"
#include "definition_id.h"
#include "texture.h"
#include <map>
#include <SDL3/SDL.h>
#include <array>
#include <optional>
#include <string>
#include <string_view>

class UiTextRenderer;
struct PlayerSurvival;

namespace ui_town_survival {
// Load once into App's staged inventory map. This never loads a world sprite.
[[nodiscard]] bool loadInventoryIcons(SDL_Renderer*, const std::filesystem::path& assetRoot,
                                      std::map<ItemDefinitionId,Texture>& icons);
[[nodiscard]] bool isProvisionIcon(std::string_view id) noexcept;

// Display values only. No simulation or command decisions depend on this projection.
struct Reading {
    int value{};
    bool low{};
};
struct Status {
    Reading satiety, water, stamina;
    int recoverable{100};
};

[[nodiscard]] Status project(const PlayerSurvival&) noexcept;

enum class Meter { Satiety, Water, Stamina };
enum class Use { Eat, Drink };

struct Layout {
    SDL_FRect strip{}, tooltip{};
    std::array<SDL_FRect,3> cells{};
    bool inKit{};
};

// Use the game's 1280 x 720 UI coordinates. Pass the condition rect only if drawn.
[[nodiscard]] Layout hud(SDL_FRect vitals, SDL_FRect visibleCondition = {}) noexcept;
[[nodiscard]] Layout kit() noexcept;
[[nodiscard]] std::optional<Meter> hover(const Layout&, SDL_FPoint logical) noexcept;
[[nodiscard]] std::string statusText(const Status&, Meter, UiLanguage);
[[nodiscard]] std::string_view command(Use, UiLanguage) noexcept;

// The caller checks the live filing cabinet's identification state first.
void drawDutyMemo(SDL_Renderer*, UiTextRenderer&, SDL_FRect bounds);

// Omit the pointer during drag, menus, animations or lost focus. No input is consumed.
void draw(SDL_Renderer*, UiTextRenderer&, const Layout&, const Status&,
          std::optional<SDL_FPoint> logicalPointer = std::nullopt);
} // namespace ui_town_survival
