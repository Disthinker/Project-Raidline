#pragma once

#include "ui_raid_search.h"
#include <optional>
#include <string>

class UiTextRenderer;
struct AssetRecord;
struct ItemDefinition;

// One call per whole, rotated item footprint, never one call per occupied square.
// Coordinates are in the field canvas' current logical space.
namespace ui_field_item_info {
struct Reveal {
    bool known{};  // fail closed; carried items also get an explicit decision
    bool active{};
    float elapsed{};
    bool reducedMotion{};
};

struct Known {
    std::optional<unsigned> count;       // charges (including 0/1) OR stack > 1
    std::optional<float> durability;      // fraction, missing = no rail
    std::optional<unsigned> shortfall;    // current positive deficit only, never inferred
};
// Invoke only in the known resolver. Preserve zero uses and zero condition.
[[nodiscard]] Known project(const AssetRecord&,const ItemDefinition&,
                            std::optional<unsigned> actualShortfall = {});

struct Layout {
    SDL_FRect art{}, badge{}, counter{}, rail{};
    bool fits{};                         // false: count does not fit
};
enum class Result { Hidden, Unknown, Drawn, ReviewLabel };

bool retiredInventoryArt(const ItemDefinition&);
// Use the same texel pitch across a grid, preserving transparent padding on all sides.
inline constexpr int inventoryCellPixels=10;
bool drawGridIcon(SDL_Renderer*, SDL_Texture*, const ItemDefinition&, SDL_FRect, int quarterTurns);

// Measure while using the field kit's pixel font.
[[nodiscard]] Layout layout(UiTextRenderer&,SDL_FRect full,const Known&);
namespace detail {
void overlay(SDL_Renderer*,UiTextRenderer&,const Known&,const Layout&,SDL_FRect visible,SDL_FRect full);
}

// Call inside the existing grid Clip. Resolve returns optional<Known>.
// Art receives the reserved area and should call renderFieldKitItem(..., false, false).
template<class Resolve,class Art>
Result draw(SDL_Renderer* r,UiTextRenderer& text,SDL_FRect full,SDL_FRect page,
            Reveal reveal,Resolve&& resolve,Art&& art) {
    SDL_FRect visible{};
    if(!r || !SDL_GetRectIntersectionFloat(&full,&page,&visible) ||
       visible.w<=0 || visible.h<=0) return Result::Hidden;
    if(!reveal.known) {
        ui_raid_search::drawUnknown(r,full,page,reveal.active,reveal.elapsed,reveal.reducedMotion);
        return Result::Unknown;
    }
    const std::optional<Known> item=resolve();
    if(!item) return Result::Hidden;
    const Layout cell=layout(text,full,*item);
    art(cell.art);
    detail::overlay(r,text,*item,cell,visible,full);
    return cell.fits ? Result::Drawn : Result::ReviewLabel;
}
} // namespace ui_field_item_info
