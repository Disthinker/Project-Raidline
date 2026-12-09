#include "app.h"
#include "alpha_content_ids.h"
#include <fmt/format.h>
#include <algorithm>
#include <cmath>
#include <numbers>

void App::renderProfileMeleeDetails(const AssetRecord &asset, const ItemDefinition &definition)
{
    const auto model = projectUiItemDetails(gameSession_.profile(), publishedContentRegistry(), asset.instanceId, uiTextRenderer_.language());
    if (!model) return;
    if (itemDetailsInteraction_.synchronize({asset.instanceId, 0, gameSession_.profile().revision, 0,
        uiTextRenderer_.language(), gameSession_.alphaRaidActive()})) deviceBatteryDrag_.reset();
    uiFinalPanel(renderer_, uiItemDetailsPanel());
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 96, model->title, 600, 22);
    renderFoundationButton(21000, uiItemDetailsBack(), "BACK TO INVENTORY", true, false, false, {}, 14);
    uiFinalTextAt(renderer_, uiTextRenderer_, 70, 148, model->name, 1120, 20);
    uiFinalPanel(renderer_, {70, 184, 540, 258});
    renderBaseSupplyImage(definition.definitionId, uiItemDetailsImage(model->kind));
    for (std::size_t i = 0; i < model->metrics.size(); ++i) {
        const auto r = uiItemDetailsMetric(model->kind, i);
        uiFinalText(renderer_, uiTextRenderer_, {r.x, r.y, r.w, 23}, model->metrics[i].label, 12, 1, {157, 181, 174, 255});
        uiFinalText(renderer_, uiTextRenderer_, {r.x, r.y + 29, r.w, 31}, model->metrics[i].value, 20);
    }
    uiFinalText(renderer_, uiTextRenderer_, {70, 452, 1120, 31}, model->status, 16, 1,
        model->warning ? SDL_Color{238, 205, 144, 255} : SDL_Color{113, 191, 179, 255});
    for (std::size_t i = 0; i < model->notes.size(); ++i)
        uiFinalText(renderer_, uiTextRenderer_, {70, 498 + static_cast<float>(i) * 42, 1120, 40}, model->notes[i], 14, 2);
    renderUiItemDetailsFeedback(renderer_, uiTextRenderer_, itemDetailsInteraction_, model->kind, uiMessage_);
}

void App::renderMeleeSwing(const WorldMeleeRuntime &melee)
{
    if (melee.swingSeconds()<=0.F) return;
    const auto origin=melee.swingOrigin(), direction=melee.swingDirection();
    const auto *asset=gameSession_.profile().assets.find(melee.swingAssetId());
    const bool sharp=asset && asset->definitionId==alpha_content::utilityKnife;
    const float progress=1.F-melee.swingSeconds()/WorldMeleeRuntime::kSwingSeconds;
    // The strike is already active on the first draw. Seed the visible ramp
    // with the opening part of the sweep so even that frame has a readable tip.
    const float age=std::lerp(.024F,WorldMeleeRuntime::kSwingSeconds,progress);
    const float heading=std::atan2(direction.y,direction.x);
    const float arc=melee.swingAngleDegrees() * (std::numbers::pi_v<float>/180.F);
    const float facing=direction.x<0.F ? -1.F : 1.F;
    const bool heavy=melee.heavySwing();
    const float reach=melee.swingRange();
    if (reach<=0.F || arc<=0.F) return;

    // The game currently provides the active sweep and reach, without authored
    // held-melee socket frames. Sample that existing sweep with a short trail.
    const float start=std::max(0.F,age-.075F);
    const float fade=std::min(1.F,melee.swingSeconds()/.067F);
    const float width=std::clamp(reach*.078F,4.5F,8.1F)*(sharp?.94F:1.08F)*(heavy?1.25F:1.F);
    constexpr std::size_t samples=9;
    const auto &walls=playerSmokeGeometry();
    std::array<SDL_Vertex,samples*2> vertices{};
    std::array<int,(samples-1)*6> indices{};
    std::array<bool,samples> visible{};
    std::size_t indexCount{};
    for (std::size_t n=0;n<samples;++n) {
        const float u=static_cast<float>(n)/(samples-1);
        const float t=std::lerp(start,age,u)/WorldMeleeRuntime::kSwingSeconds;
        const float theta=heading+facing*arc*(t-.5F);
        const Vec2 normal{std::cos(theta),std::sin(theta)};
        const Vec2 tip{origin.x+normal.x*reach,origin.y+normal.y*reach};
        const float radius=.5F*std::min(width,reach*arc*(age-start)*2.8F) *
            std::min({1.F,.12F+u*1.9F,.34F+(1.F-u)*3.5F});
        const SDL_FColor color=sharp ? SDL_FColor{.87F,.86F,.76F,.87F*fade}
                                    : SDL_FColor{.79F,.72F,.58F,.82F*fade};
        const Vec2 inside{tip.x-normal.x*radius,tip.y-normal.y*radius};
        const Vec2 outside{tip.x+normal.x*radius,tip.y+normal.y*radius};
        visible[n]=walls.hasLineOfSight(origin,inside) && walls.hasLineOfSight(origin,outside);
        vertices[n*2]={{inside.x,inside.y},color,{}};
        vertices[n*2+1]={{outside.x,outside.y},color,{}};
        if (!n || !visible[n-1] || !visible[n]) continue;
        const int i=static_cast<int>(n*2);
        for (const int v : {i-2,i-1,i,i,i-1,i+1}) indices[indexCount++]=v;
    }
    if (!indexCount) return;
    SDL_BlendMode previous{};
    SDL_GetRenderDrawBlendMode(renderer_,&previous);
    SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(renderer_,nullptr,vertices.data(),static_cast<int>(vertices.size()),
                       indices.data(),static_cast<int>(indexCount));
    SDL_SetRenderDrawBlendMode(renderer_,previous);
}

std::string App::meleeStatusLabel() const
{
    const auto id=equippedAsset(gameSession_.profile(),EquipmentSlotKind::QuickMelee);
    const auto *a=id?gameSession_.profile().assets.find(*id):nullptr;
    const bool zh=uiTextRenderer_.language()==UiLanguage::SimplifiedChinese;
    const auto &melee = gameFlow_.state() == GameFlowState::Base
        ? gameFlow_.baseWorld().melee() : gameSession_.world().melee();
    if (melee.heavyChargeProgress() > 0.0F)
        return zh ? "重击蓄力" : "HEAVY WINDUP";
    std::string label;
    if(a)label=a->currentDurability?fmt::format("V {} {:.1f}",zh?"近战":"MELEE",a->currentDurability/100.0F):(zh?"近战损坏 · 回营维修":"MELEE BROKEN · BASE REPAIR");
    else if(gameSession_.persistenceMessage()=="EQUIP A UTILITY KNIFE")label="EQUIP A UTILITY KNIFE";
    return label;
}

void App::renderMeleeStatus()
{
    if(inventoryOverlayState_.isOpen() || tacticalMapOpen_ || medicalWheelOpen_ || throwableWheelOpen_ || magazineWheelOpen_ || developerWeaponPanelOpen_ || developerRangePanelOpen_)return;
    const auto label=meleeStatusLabel();
    const auto bounds = gameFlow_.state()==GameFlowState::Base
        ? baseBottomHudLayout().melee
        : layoutUiGameplayBottomHud(renderer_,uiTextRenderer_,{}).melee;
    if(!label.empty())uiFinalText(renderer_,uiTextRenderer_,bounds,label,12,1);
    const auto &melee = gameFlow_.state() == GameFlowState::Base
        ? gameFlow_.baseWorld().melee() : gameSession_.world().melee();
    const float progress = melee.heavyChargeProgress();
    if (progress > 0.0F)
    {
        SDL_FRect bar{bounds.x, bounds.y + bounds.h - 2.0F, std::min(bounds.w, 80.0F), 2.0F};
        SDL_SetRenderDrawColor(renderer_, 78, 82, 76, 255);
        SDL_RenderFillRect(renderer_, &bar);
        bar.w *= progress;
        SDL_SetRenderDrawColor(renderer_, 248, 172, 91, 255);
        SDL_RenderFillRect(renderer_, &bar);
    }
}
