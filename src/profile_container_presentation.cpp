#include "profile_container_presentation.h"

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <cmath>

InventoryScreenRect profileEquipmentBounds(EquipmentSlotKind slot) noexcept {
    switch (slot) {
    case EquipmentSlotKind::PrimaryWeapon:return {32,370,232,64};
    case EquipmentSlotKind::SecondaryWeapon:return {32,444,232,64};
    case EquipmentSlotKind::Sidearm:return {32,520,100,58};
    case EquipmentSlotKind::QuickMelee:return {142,520,122,58};
    case EquipmentSlotKind::Helmet:return {32,140,58,58};
    case EquipmentSlotKind::BodyArmor:return {206,170,58,96};
    case EquipmentSlotKind::ChestRig:return {32,278,58,58};
    case EquipmentSlotKind::Backpack:return {206,278,58,58};
    }
    return {};
}
namespace {
std::vector<ProfileCarriedGrid> carriedGrids(const ProfileState &profile,const ContentRegistry &content,
                                             const ProfileCarriedMetrics &metrics) {
    std::vector<ProfileCarriedGrid> result;
    float y=metrics.startY;
    for (auto slot:{EquipmentSlotKind::ChestRig,EquipmentSlotKind::Backpack}) {
        const auto id=equippedAsset(profile,slot);if(!id)continue;
        const auto *owner=profile.assets.find(*id);if(!owner)continue;
        const auto &d=content.item(owner->definitionId);
        for (std::uint32_t index=0;index<d.containerCompartments.size();++index) {
            const auto &p=d.containerCompartments[index];
            if (!result.empty()) y += index == 0 ? metrics.groupGap : metrics.pocketGap;
            const float cell = slot == EquipmentSlotKind::ChestRig ? metrics.rigCell : metrics.bagCell;
            result.push_back({ProfileContainerId::compartment(*id,index),
                {metrics.startX,y,p.width*cell,p.height*cell},
                slot==EquipmentSlotKind::ChestRig?"CHEST RIG":"BACKPACK", cell});
            y+=p.height*cell;
        }
    }
    return result;
}
int carriedScrollLimit(const std::vector<ProfileCarriedGrid> &grids,
                       const InventoryScreenRect &clip) {
    if (grids.empty()) return 0;
    const auto &last=grids.back().bounds;
    return static_cast<int>(std::ceil(std::max(0.0F,last.y+last.height-clip.y-clip.height)));
}
}
int maximumProfileCarriedScroll(const ProfileState &profile,const ContentRegistry &content,
                               ProfileCarriedMetrics metrics) {
    return carriedScrollLimit(carriedGrids(profile,content,metrics),metrics.clip);
}
std::vector<ProfileCarriedGrid> layoutProfileCarriedGrids(
    const ProfileState &profile,const ContentRegistry &content,int scroll,ProfileCarriedMetrics metrics) {
    auto grids=carriedGrids(profile,content,metrics);
    const int offset=std::clamp(scroll,0,carriedScrollLimit(grids,metrics.clip));
    for(auto &g:grids)g.bounds.y-=offset;
    return grids;
}

ProfileCompartmentLayout
layoutProfileCompartments(const ItemDefinition &definition, float startX,
                          float startY, float maximumX, float cellSize,
                          bool useSingleBackpackLabel)
{
    if (maximumX <= startX || cellSize <= 0.0F)
    {
        throw std::invalid_argument{"profile compartment layout is invalid"};
    }

    ProfileCompartmentLayout result;
    result.bottom = startY;
    float x = startX;
    float y = startY;
    float rowHeight{};
    std::size_t magazineIndex{};
    std::size_t generalIndex{};
    for (std::size_t index = 0; index < definition.containerCompartments.size();
         ++index)
    {
        const ContainerCompartmentDefinition &compartment =
            definition.containerCompartments[index];
        const float width = compartment.width * cellSize;
        const float height = compartment.height * cellSize;
        if (x > startX && x + width > maximumX)
        {
            x = startX;
            y += rowHeight + 24.0F;
            rowHeight = 0.0F;
        }

        std::string label;
        if (useSingleBackpackLabel &&
            definition.containerCompartments.size() == 1U)
        {
            label = "BACKPACK";
        }
        else if (definition.containerCompartments.size()==1 &&
                 itemCanEquipInSlot(definition,EquipmentSlotKind::ChestRig))
            label="CHEST RIG";
        else if (compartment.pocketKind == ContainerPocketKind::MagazineOnly)
        {
            label = "MAG " + std::to_string(++magazineIndex);
        }
        else
        {
            label = "UTIL " + std::to_string(++generalIndex);
        }

        result.placements.push_back(ProfileCompartmentPlacement{
            index, x, y, cellSize, std::move(label)});
        x += width + 8.0F;
        rowHeight = std::max(rowHeight, height);
        result.bottom = std::max(result.bottom, y + height);
    }
    return result;
}

InventoryGridSize wholeItemWindow(const ProfileState &profile,
    const ContentRegistry &content, ProfileContainerId container)
{
    const auto size=profileContainerSize(profile,content,container);
    if ((size.width<=8 && size.height<=8) ||
        (container.kind==ProfileContainerKind::Stash && profile.stashLayoutVersion==1))
        return {8,8};

    // Project the saved grid as-is. No repacking, no new asset instances and
    // no need to consult the identification state of concealed loot.
    const auto items=assetsInContainer(profile,container);
    const auto axis=[&](int length,bool horizontal) {
        if (length<=8) return 8;
        const auto fits=[&](int stride) {
            for (const auto *a:items) {
                const auto p=std::get<StoredAssetLocation>(a->location).origin;
                const auto f=inventoryFootprint(content.item(a->definitionId),a->orientation);
                const int start=horizontal?p.x:p.y;
                const int span=horizontal?f.width:f.height;
                if (start%stride+span>stride) return false;
            }
            return true;
        };
        for (int n=8;n>=4;--n) if (fits(n)) return n;
        // Staggered footprints can rule out every regular-width cut.
        for (int n=9;n<length;++n) if (fits(n)) return n;
        return length;
    };
    return {axis(size.width,true),axis(size.height,false)};
}

int ProfileInventoryViewport::pageCount() const noexcept
{
    return ((size.width + window.width - 1) / window.width) *
           ((size.height + window.height - 1) / window.height);
}
int ProfileInventoryViewport::page() const noexcept
{
    return origin.y / window.height *
               ((size.width + window.width - 1) / window.width) +
           origin.x / window.width;
}
InventoryScreenRect ProfileInventoryViewport::clip() const noexcept
{
    return {
        x, y, static_cast<float>(std::min(size.width, window.width)) * cellSize,
        static_cast<float>(std::min(size.height, window.height)) * cellSize};
}
InventoryScreenRect
ProfileInventoryViewport::bounds(GridPosition cell,
                                 InventoryFootprint footprint) const noexcept
{
    return {x + (cell.x - origin.x) * cellSize,
            y + (cell.y - origin.y) * cellSize, footprint.width * cellSize,
            footprint.height * cellSize};
}
std::optional<GridPosition>
ProfileInventoryViewport::cellAt(MousePosition point) const noexcept
{
    if (!clip().contains(point))
        return std::nullopt;
    const GridPosition cell{
        origin.x + static_cast<int>(std::floor((point.x - x) / cellSize)),
        origin.y + static_cast<int>(std::floor((point.y - y) / cellSize))};
    if (cell.x < 0 || cell.y < 0 || cell.x >= size.width ||
        cell.y >= size.height)
        return std::nullopt;
    return cell;
}
void ProfileInventoryViewport::clamp() noexcept
{
    // Partial last pages retain their regular origin; cells outside size stay
    // disabled.
    origin.x =
        std::clamp(origin.x, 0,
                   std::max(0, (size.width - 1) / window.width * window.width));
    origin.y = std::clamp(
        origin.y, 0,
        std::max(0, (size.height - 1) / window.height * window.height));
    if (isolatedPages)
        selectPage(page());
}
void ProfileInventoryViewport::selectPage(int index) noexcept
{
    index = std::clamp(index, 0, std::max(0, pageCount() - 1));
    const int columns = (size.width + window.width - 1) / window.width;
    origin = {index % columns * window.width, index / columns * window.height};
}
void ProfileInventoryViewport::pan(int columns, int rows) noexcept
{
    if (isolatedPages)
        return;
    origin.x += columns;
    origin.y += rows;
    clamp();
}
void ProfileInventoryViewport::reveal(GridPosition cell,
                                      InventoryFootprint footprint) noexcept
{
    if (isolatedPages)
    {
        const int columns = (size.width + window.width - 1) / window.width;
        selectPage(cell.y / window.height * columns + cell.x / window.width);
        return;
    }
    origin.x =
        std::clamp(origin.x, cell.x + footprint.width - window.width, cell.x);
    origin.y =
        std::clamp(origin.y, cell.y + footprint.height - window.height, cell.y);
    origin.x = std::clamp(origin.x, 0, std::max(0, size.width - window.width));
    origin.y =
        std::clamp(origin.y, 0, std::max(0, size.height - window.height));
}
GridPosition ProfileInventoryPresentation::originFor(
    ProfileContainerId container) const noexcept
{
    for (const auto &p : positions)
        if (p.container == container)
            return p.origin;
    return {};
}
void ProfileInventoryPresentation::remember(ProfileContainerId container,
                                            GridPosition origin)
{
    for (auto &p : positions)
        if (p.container == container)
        {
            p.origin = origin;
            return;
        }
    positions.push_back({container, origin});
}
InventoryScreenRect fitInventoryTexture(float width, float height,
                                        InventoryScreenRect b,
                                        ItemOrientation orientation,
                                        float padding) noexcept
{
    if (width <= 0 || height <= 0 || b.width <= 0 || b.height <= 0)
        return {b.x, b.y, 0, 0};
    const bool sideways = orientation == ItemOrientation::Degrees90 ||
                          orientation == ItemOrientation::Degrees270;
    const float scale =
        std::max(0.0F, std::min(std::max(0.0F, b.width - 2 * padding) /
                                    (sideways ? height : width),
                                std::max(0.0F, b.height - 2 * padding) /
                                    (sideways ? width : height)));
    return {b.x + (b.width - width * scale) * 0.5F,
            b.y + (b.height - height * scale) * 0.5F, width * scale,
            height * scale};
}
