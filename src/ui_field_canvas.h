#pragma once

#include <filesystem>
#include <memory>
#include <string_view>
#include <SDL3/SDL.h>

enum class EquipmentSlotKind;

// Owns the field page's document. Game commands and item content stay with App.
// Destroy this object before destroying the SDL renderer.
class UiFieldCanvas {
public:
    [[nodiscard]] static std::unique_ptr<UiFieldCanvas> create(
        SDL_Renderer* renderer, const std::filesystem::path& assetsRoot);
    ~UiFieldCanvas();
    UiFieldCanvas(const UiFieldCanvas&) = delete;
    UiFieldCanvas& operator=(const UiFieldCanvas&) = delete;

    [[nodiscard]] bool draw(bool chinese, bool weapon = false);
    [[nodiscard]] bool hasWeaponPage() const;
    void drawSlotGuide(EquipmentSlotKind slot, SDL_FRect area, SDL_Color tint) const;
    [[nodiscard]] SDL_FRect bounds(std::string_view id) const;

private:
    struct State;
    explicit UiFieldCanvas(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};
