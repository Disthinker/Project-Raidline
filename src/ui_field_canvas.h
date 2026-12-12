#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string_view>
#include <SDL3/SDL.h>

enum class EquipmentSlotKind;
enum class FieldLootKind { Storage, Freight, PersonalEffects };

[[nodiscard]] float fieldKitFoldProgress(float current, bool opening, float dt) noexcept;

// Owns the field page's document. Game commands and item content stay with App.
// Destroy this object before destroying the SDL renderer.
class UiFieldCanvas {
public:
    [[nodiscard]] static std::unique_ptr<UiFieldCanvas> create(
        SDL_Renderer* renderer, const std::filesystem::path& assetsRoot);
    ~UiFieldCanvas();
    UiFieldCanvas(const UiFieldCanvas&) = delete;
    UiFieldCanvas& operator=(const UiFieldCanvas&) = delete;

    [[nodiscard]] bool draw(bool chinese, bool weapon = false, bool warehouse = true, bool raid = false);
    [[nodiscard]] bool drawSheet(bool chinese, bool warehouse, float progress,
                                 const std::function<void()> &paintContents, bool raid = false);
    void drawLoot(FieldLootKind kind);
    // Extra display samples reuse this tick's world, page and upper HUD only.
    [[nodiscard]] bool beginFoldFrame();
    [[nodiscard]] bool endFoldFrame(float progress);
    [[nodiscard]] bool replayFold(float progress);
    [[nodiscard]] bool hasWeaponPage() const;
    void drawSlotGuide(EquipmentSlotKind slot, SDL_FRect area, SDL_Color tint) const;
    [[nodiscard]] SDL_FRect bounds(std::string_view id) const;

private:
    struct State;
    explicit UiFieldCanvas(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};
