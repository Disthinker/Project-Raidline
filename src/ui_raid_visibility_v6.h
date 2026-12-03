#pragma once

#include "raid_smoke_sight.h"
#include "raid_space_spatial_index.h"
#include "texture.h"
#include "ui_visibility_field.h"
#include <SDL3/SDL.h>
#include <functional>
#include <string>
#include <string_view>

// All visibility here is presentation. The current simulation still decides
// what an interaction can target and which actors are observable.
class UiRaidVisibilityV6
{
public:
    using ItemPainter = std::function<void(const SDL_FRect &)>;

    void prepare(const UiVisibilityField &, const RaidSpaceBlockerIndex &, RaidSmokeSight,
                 float brightness, Rect visible, std::uint64_t revision, std::string_view space);
    void drawVeil(SDL_Renderer *);
    void drawDiagnostics(SDL_Renderer *);
    [[nodiscard]] UiItemExposure exposure(Vec2) const noexcept;
    [[nodiscard]] bool visiblePoint(Vec2) const noexcept;
    [[nodiscard]] bool visibleLandmarkFace(Rect) const noexcept;
    [[nodiscard]] float radius() const noexcept { return field_.radius; }
    [[nodiscard]] float forwardRadius() const noexcept { return field_.radius + field_.beamExtension; }
    [[nodiscard]] bool drawItem(SDL_Renderer *, Rect, const ItemPainter &);

    void reset() noexcept;

private:
    [[nodiscard]] bool rayClear(Vec2 from, Vec2 to) const noexcept;
    void rebuildOutline();

    UiVisibilityField field_{};
    const RaidSpaceBlockerIndex *blockers_{};
    RaidSmokeSight smoke_{};
    Rect visible_{};
    float shade_{};
    std::uint64_t revision_{};
    std::string space_;
    bool outlineDirty_{true};
    struct Edge { Vec2 direction; float distance, radius, wall; };
    std::vector<Edge> outline_;
    std::vector<std::size_t> candidates_;
    std::vector<std::size_t> itemCandidates_;
    std::vector<SDL_Vertex> vertices_;
    std::vector<int> indices_;
    Texture item_, blurred_;
};
