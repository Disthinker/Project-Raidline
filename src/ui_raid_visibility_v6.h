#pragma once

#include "raid_smoke_sight.h"
#include "raid_space_spatial_index.h"
#include "texture.h"
#include "vision_reference.h"
#include "ui_visibility_field.h"
#include <SDL3/SDL.h>
#include <functional>
#include <string>
#include <string_view>
#include <optional>
#include <map>
#include <memory>

// All visibility here is presentation. The current simulation still decides
// what an interaction can target and which actors are observable.
struct HomeTownRoom;
class RaidIlluminatedObservation;
class UiRaidVisibilityV6
{
public:
    using ItemPainter = std::function<void(const SDL_FRect &)>;

    void prepare(const UiVisibilityField &, const RaidSpaceBlockerIndex &, RaidSmokeSight,
                 float brightness, Rect visible, std::uint64_t revision, std::string_view space,
                 const HomeTownRoom *townRoom = nullptr,
                 std::shared_ptr<const RaidIlluminatedObservation> illumination = {});
    // Supply front-to-back ownership in painting order, once per prepare().
    void receiver(std::size_t wall,std::span<const SDL_Rect> runs);
    void drawVeil(SDL_Renderer *);
    [[nodiscard]] UiItemExposure groundExposure(Vec2) const noexcept;
    [[nodiscard]] bool surfaceVisible(Vec2 p) const noexcept { return groundExposure(p).coverage>0; }
    [[nodiscard]] float coveredHeight(Vec2 p) const noexcept;
    [[nodiscard]] bool actorSampleVisible(Vec2 p,float height) const noexcept;
    bool drawRemains(SDL_Renderer *,std::string id,Rect,const ItemPainter &);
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
    [[nodiscard]] UiItemExposure lightExposure(Vec2 point) const noexcept;
    void rebuildOutline();

    // Hard occluders stay in the ray index. Each exposed far edge of a
    // freestanding prop has two sight lines meeting at a finite tip.
    struct Face { std::size_t wall; std::span<const SDL_Rect> runs; };
    std::vector<Face> faces_;
    std::vector<std::size_t> shadowIds_;
    std::vector<vision::Box> surfaces_, solids_;
    std::vector<float> weights_;
    std::vector<SDL_Color> colors_;
    Texture townVeil_;
    bool drawTownVeil(SDL_Renderer *);
    std::map<std::pair<std::string,std::string>,Rect> remains_;
    bool groundPass_{};
    std::optional<RaidSpaceBlockerIndex> shell_;

    void projectFurniture();
    const HomeTownRoom *townRoom_{};
    UiVisibilityField field_{};
    const RaidSpaceBlockerIndex *blockers_{};
    RaidSmokeSight smoke_{};
    std::shared_ptr<const RaidIlluminatedObservation> illumination_;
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
    Texture item_, blurred_, veil_;
};
