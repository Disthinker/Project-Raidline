#pragma once
#include "developer_runtime_panel.h"
#include <array>

enum class RangePanelAction { WeaponPrevious, WeaponNext, AmmoPrevious, AmmoNext,
    ArmorPrevious, ArmorNext, SupplyPrevious, SupplyNext, EnemyPrevious, EnemyNext,
    PadPrevious, PadNext, CountPrevious, CountNext, GrantKit, GrantSupply, Spawn, Clear, Exit, Close };
inline constexpr DeveloperPanelRect rangePanelButton(RangePanelAction action)
{
    const auto index = static_cast<int>(action);
    if (index < 14) return {index % 2 ? 1060.0F : 995.0F,
        118.0F + static_cast<float>(index / 2) * 53, 55, 34};
    switch (action) {
    case RangePanelAction::GrantKit: return {130, 510, 300, 40};
    case RangePanelAction::GrantSupply: return {445, 510, 245, 40};
    case RangePanelAction::Spawn: return {705, 510, 180, 40};
    case RangePanelAction::Clear: return {900, 510, 220, 40};
    case RangePanelAction::Exit: return {130, 620, 350, 40};
    default: return {900, 620, 220, 40};
    }
}
inline std::optional<RangePanelAction> rangePanelActionAt(DeveloperPanelPoint point)
{
    for (int i = 0; i < 20; ++i) {
        auto action = static_cast<RangePanelAction>(i);
        if (developerPanelContains(rangePanelButton(action), point)) return action;
    }
    return std::nullopt;
}

enum class LightingConsoleAction {
    Day, Night, DarkRoom, Impact, ImpactLarge, SmokeWind, Reset, Dim, Brighten, Observation, Blockers, Door,
    MuzzleCross, PreviousGun, NextGun, TipSmoke, ExhaleSmoke, SmokeRing, FourEffects, SmokeScreen,
    ExplosionSmoke, HybridFireMelee, FireLoad, IgnitionMenu, LightMenu, Exit, Close,
    IgnitionGrenade, IgnitionBarrel, BottleOpen, BottleCorner, BottleDoor, BottleOverlap, IgnitionBack,
    LightGrenade, LightBarrel, LightBottle, LightFlare, LightBack
};

inline constexpr DeveloperPanelRect lightingConsoleMenuButton{352, 584, 576, 44};
inline constexpr DeveloperPanelRect lightingConsoleBounds{344, 92, 592, 536};

inline constexpr DeveloperPanelRect lightingConsoleButton(LightingConsoleAction action)
{
    using A = LightingConsoleAction;
    switch (action) {
    case A::LightMenu:   return {736, 114, 168, 40};
    case A::Day:         return {376, 205, 168, 44};
    case A::Night:       return {556, 205, 168, 44};
    case A::DarkRoom:    return {736, 205, 168, 44};
    case A::Impact:      return {376, 254, 168, 32};
    case A::ImpactLarge: return {556, 254, 168, 32};
    case A::SmokeWind:   return {736, 254, 168, 32};
    case A::Dim:         return {664, 292, 112, 42};
    case A::Brighten:    return {788, 292, 116, 42};
    case A::FourEffects: return {376, 342, 168, 32};
    case A::SmokeScreen: return {556, 342, 168, 32};
    case A::ExplosionSmoke: return {736, 342, 168, 32};
    case A::Observation: return {376, 383, 168, 44};
    case A::Blockers:    return {556, 383, 168, 44};
    case A::Door:        return {736, 383, 168, 44};
    case A::MuzzleCross: return {376, 434, 168, 37};
    case A::PreviousGun: return {556, 434, 168, 37};
    case A::NextGun:     return {736, 434, 168, 37};
    case A::TipSmoke:    return {376, 478, 168, 32};
    case A::ExhaleSmoke: return {556, 478, 168, 32};
    case A::SmokeRing:   return {736, 478, 168, 32};
    case A::HybridFireMelee: return {376, 516, 168, 32};
    case A::FireLoad:          return {556, 516, 168, 32};
    case A::IgnitionMenu:      return {736, 516, 168, 32};
    case A::Exit:        return {376, 554, 168, 44};
    case A::Reset:       return {556, 554, 168, 44};
    case A::Close:       return {736, 554, 168, 44};
    case A::LightGrenade:
    case A::IgnitionGrenade: return {376, 205, 256, 44};
    case A::LightBarrel:
    case A::IgnitionBarrel:  return {648, 205, 256, 44};
    case A::BottleOpen:      return {376, 320, 256, 44};
    case A::BottleCorner:    return {648, 320, 256, 44};
    case A::BottleDoor:      return {376, 376, 256, 44};
    case A::BottleOverlap:   return {648, 376, 256, 44};
    case A::LightBottle:     return {376, 261, 256, 44};
    case A::LightFlare:      return {648, 261, 256, 44};
    case A::LightBack:
    case A::IgnitionBack:    return {376, 478, 528, 40};
    }
    return {};
}

inline std::optional<LightingConsoleAction> lightingConsoleActionAt(DeveloperPanelPoint point,
                                                                   bool ignitionMenu = false,
                                                                   bool lightMenu = false)
{
    using A = LightingConsoleAction;
    if (lightMenu) {
        for (auto action : {A::LightGrenade, A::LightBarrel, A::LightBottle, A::LightFlare,
                            A::Door, A::LightBack, A::Exit, A::Reset, A::Close}) {
            if (developerPanelContains(lightingConsoleButton(action), point)) return action;
        }
        return std::nullopt;
    }
    if (ignitionMenu) {
        for (auto action : {A::IgnitionGrenade, A::IgnitionBarrel, A::BottleOpen, A::BottleCorner,
                            A::BottleDoor, A::BottleOverlap, A::IgnitionBack, A::Exit, A::Reset, A::Close}) {
            if (developerPanelContains(lightingConsoleButton(action), point)) return action;
        }
        return std::nullopt;
    }
    for (int i = 0; i <= static_cast<int>(A::Close); ++i) {
        const auto action = static_cast<LightingConsoleAction>(i);
        if (developerPanelContains(lightingConsoleButton(action), point)) return action;
    }
    return std::nullopt;
}
